// M1c Android work copy of upstream shader_recompiler/ir/passes/flatten_extended_userdata_pass.cpp
// (upstream SRWOGMDRecomp stays read-only — AGENTS.md §1/§1.6).
//
// Why a work copy: upstream's whole pass body lives inside `#ifdef ARCH_X86_64` (line 27)
// because the SRT walker is Xbyak-emitted x86-64 machine code plus a Zydis self-patching
// fault handler. On arm64 upstream falls into `#else` whose stub is UNREACHABLE_MSG ->
// abort at the FIRST shader compile (marble 2026-12-14 01:41, logcat
// "FlattenExtendedUserdataPass unimplemented for target architecture").
//
// Deltas vs upstream (execution layer only, no game logic):
//   * The arm64 stubs are no-ops with a LOG_WARNING instead of UNREACHABLE.
//   * Equivalence argument (evidence: upstream body): when a shader does NOT use extended
//     userdata, `pass_info.srt_roots` is empty so GenerateSrtProgram returns at :644 before
//     emitting any code, and the later SetFlatbufOffset(readconst, GetFlatbufOffset(original))
//     only copies existing offsets — i.e. the pass is a no-op for those shaders and skipping
//     it is behaviour-identical. `flattened_bufsize_dw` keeps its srt.h:29 default of 16
//     (= NUM_USER_DATA_REGS, resource.h:16) so RefreshFlatBuf's memcpy stays in bounds.
//   * Shaders that DO use extended userdata (>16 dwords) get wrong constants until a
//     portable walker exists: the warning counts them (M1C_TRACE/PS4RT_GPU logcat).
// TODO(evidence): M2 — portable SRT walker (interpret the SRT program instead of Xbyak)
// and the flatbuf offset assignment without x86 codegen.

// SPDX-FileCopyrightText: Copyright 2024-2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>
#include <boost/container/flat_map.hpp>
#include <queue>
#include <xbyak/xbyak.h>
#include <xbyak/xbyak_util.h>
#include "common/arch.h"
#include "common/decoder.h"
#include "common/io_file.h"
#include "common/logging/log.h"
#include "common/path_util.h"
#include "common/signal_context.h"
#include "core/emulator_settings.h"
#include "core/memory.h"
#include "core/signals.h"
#include "shader_recompiler/info.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/opcodes.h"
#include "shader_recompiler/ir/passes/srt.h"
#include "shader_recompiler/ir/program.h"
#include "shader_recompiler/ir/reg.h"
#include "shader_recompiler/ir/srt_gvn_table.h"
#include "shader_recompiler/ir/value.h"

#ifdef ARCH_X86_64

using namespace Xbyak::util;

static Xbyak::CodeGenerator g_srt_codegen(32_MB);
static const u8* g_srt_codegen_start = nullptr;
// ps4rt: the shader compiler and the background cache warm-up append walkers from different
// threads.
static std::mutex g_srt_codegen_mutex;

namespace Shader {

PFN_SrtWalker RegisterWalkerCode(const u8* ptr, size_t size) {
    std::scoped_lock lock{g_srt_codegen_mutex};
    const auto func_addr = (PFN_SrtWalker)g_srt_codegen.getCurr();
    g_srt_codegen.db(ptr, size);
    g_srt_codegen.ready();
    return func_addr;
}

} // namespace Shader

namespace {

static void DumpSrtProgram(const Shader::Info& info, const u8* code, size_t codesize) {
    using namespace Common::FS;

    const auto dump_dir = GetUserPath(PathType::ShaderDir) / "dumps";
    if (!std::filesystem::exists(dump_dir)) {
        std::filesystem::create_directories(dump_dir);
    }
    const auto filename = fmt::format("{}_{:#018x}.srtprogram.txt", info.hw_stage, info.pgm_hash);
    const auto file = IOFile{dump_dir / filename, FileAccessMode::Create, FileType::TextFile};

    u64 address = reinterpret_cast<u64>(code);
    u64 code_end = address + codesize;
    ZydisDecodedInstruction instruction;
    ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
    ZyanStatus status = ZYAN_STATUS_SUCCESS;
    while (address < code_end && ZYAN_SUCCESS(Common::Decoder::Instance()->decodeInstruction(
                                     instruction, operands, reinterpret_cast<void*>(address)))) {
        std::string s =
            Common::Decoder::Instance()->disassembleInst(instruction, operands, address);
        s += "\n";
        file.WriteString(s);
        address += instruction.length;
    }
}

static bool SrtWalkerSignalHandler(void* context, void* fault_address) {
    // Only handle if the fault address is within the SRT code range
    const u8* code_start = g_srt_codegen_start;
    const u8* code_end = code_start + g_srt_codegen.getSize();
    const void* code = Common::GetRip(context);
    if (code < code_start || code >= code_end) {
        return false; // Not in SRT code range
    }

    // Patch instruction to zero register
    ZydisDecodedInstruction instruction;
    ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
    ZyanStatus status = Common::Decoder::Instance()->decodeInstruction(instruction, operands,
                                                                       const_cast<void*>(code), 15);

    ASSERT(ZYAN_SUCCESS(status) && instruction.mnemonic == ZYDIS_MNEMONIC_MOV &&
           operands[0].type == ZYDIS_OPERAND_TYPE_REGISTER &&
           operands[1].type == ZYDIS_OPERAND_TYPE_MEMORY);

    size_t len = instruction.length;
    const size_t patch_size = 3;
    u8* code_patch = const_cast<u8*>(reinterpret_cast<const u8*>(code));

    // We can only encounter rdi or r10d as the first operand in a
    // fault memory access for SRT walker.
    switch (operands[0].reg.value) {
    case ZYDIS_REGISTER_RDI:
        // mov rdi, [rdi + (off_dw << 2)] -> xor rdi, rdi
        code_patch[0] = 0x48;
        code_patch[1] = 0x31;
        code_patch[2] = 0xFF;
        break;
    case ZYDIS_REGISTER_R10D:
        // mov r10d, [rdi + (off_dw << 2)] -> xor r10d, r10d
        code_patch[0] = 0x45;
        code_patch[1] = 0x31;
        code_patch[2] = 0xD2;
        break;
    default:
        UNREACHABLE_MSG("Unsupported register for SRT walker patch");
        return false;
    }

    // Fill nops
    memset(code_patch + patch_size, 0x90, len - patch_size);

    LOG_WARNING(Render_Recompiler, "Patched SRT walker at {}, fault address {}", code,
                fault_address);

    return true;
}

using namespace Shader;

struct PassInfo {
    struct PointerListCompare {
        bool operator()(const IR::Value& a, const IR::Value& b) const {
            // Keep order with the following criteria:
            // 1. If immediate, sort by immediate value
            // 2. If not immediate, sort by instruction order
            // 3. Immediates come first, then instructions
            if (a.IsImmediate() && b.IsImmediate()) {
                return a.U32() < b.U32();
            } else if (!a.IsImmediate() && !b.IsImmediate()) {
                auto a_inst = a.Inst();
                auto b_inst = b.Inst();
                auto a_block = a_inst->GetParent();
                auto b_block = b_inst->GetParent();
                if (a_block != b_block) {
                    return a_block < b_block; // Sort by block address
                }

                auto it = a_block->Instructions().iterator_to(*a_inst);
                auto end = a_block->Instructions().end();
                for (; it != end; ++it) {
                    if (&*it == b_inst) {
                        return true;
                    }
                }
                return false;
            } else {
                return a.IsImmediate(); // Immediates come first
            }
        }
    };

    // map offset to inst
    using PtrUserList =
        boost::container::flat_map<IR::Value, Shader::IR::Inst*, PointerListCompare>;

    Optimization::SrtGvnTable gvn_table;
    // keys are GetUserData, ReadConst or ReadConstBuffer instructions that are used as pointers
    std::unordered_map<IR::Inst*, PtrUserList> pointer_uses;
    // GetUserData instructions corresponding to sgpr_base of SRT roots
    boost::container::small_flat_map<IR::ScalarReg, IR::Inst*, 1> srt_roots;

    // pick a single inst for a given value number
    std::unordered_map<u32, IR::Inst*> vn_to_inst;

    // Bumped during codegen to assign offsets to readconsts
    u16 dst_off_dw;

    PtrUserList* GetUsesAsPointer(IR::Inst* inst) {
        auto it = pointer_uses.find(inst);
        if (it != pointer_uses.end()) {
            return &it->second;
        }
        return nullptr;
    }

    // Return a single instruction that this instruction is identical to, according
    // to value number
    // The "original" is arbitrary. Here it's the first instruction found for a given value number
    IR::Inst* DeduplicateInstruction(IR::Inst* inst) {
        auto it = vn_to_inst.try_emplace(gvn_table.GetValueNumber(inst), inst);
        return it.first->second;
    }
};
} // namespace

namespace Shader::Optimization {

namespace {

static inline u16 GetFlatbufOffset(const IR::Inst* inst) {
    if (inst->GetOpcode() == IR::Opcode::ReadConstBuffer) {
        auto inst_info = inst->Flags<IR::BufferInstInfo>();
        return inst_info.flatbuf_off_dw;
    }
    if (inst->GetOpcode() == IR::Opcode::ReadConst) {
        return inst->Flags<u16>();
    }
    UNREACHABLE_MSG("Instruction not supported");
}

static inline void SetFlatbufOffset(IR::Inst* inst, u16 offset) {
    if (inst->GetOpcode() == IR::Opcode::ReadConstBuffer) {
        auto inst_info = inst->Flags<IR::BufferInstInfo>();
        inst_info.flatbuf_off_dw.Assign(offset);
        inst->SetFlags(inst_info);
        return;
    }
    if (inst->GetOpcode() == IR::Opcode::ReadConst) {
        inst->SetFlags(offset);
        return;
    }
    UNREACHABLE_MSG("Instruction not supported");
}

static bool ComputeOffset(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                          const IR::Value& off_dw);

#define ABORT_ON_FAILURE(expr)                                                                     \
    if (!(expr)) {                                                                                 \
        return false;                                                                              \
    }

#define POP_ABORT_ON_FAILURE(expr)                                                                 \
    if (!(expr)) {                                                                                 \
        c.add(rsp, 8);                                                                             \
        return false;                                                                              \
    }

static bool EmitComputeOffsetIAdd32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                                    IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.add(reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.add(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.add(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetISub32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                                    IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.neg(reg);
        c.add(reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.sub(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.neg(reg);
        c.add(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetIMul32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                                    IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.imul(reg, reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.imul(reg, reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.imul(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetShiftLeftLogical32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                                PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.shl(reg, inst->Arg(0).U32());
        c.mov(ecx, reg);
        c.mov(reg, inst->Arg(0).U32());
        c.shl(reg, cl);
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.shl(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.pop(rcx);
        c.shl(reg, cl);
    }
    return true;
}

static bool EmitComputeOffsetShiftRightLogical32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                                 PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.mov(ecx, reg);
        c.mov(reg, inst->Arg(0).U32());
        c.shr(reg, cl);
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.shr(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.pop(rcx);
        c.shr(reg, cl);
    }
    return true;
}

static bool EmitComputeOffsetBitwiseAnd32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                          PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.and_(reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.and_(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.and_(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetBitwiseOr32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                         PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.or_(reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.or_(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.or_(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetBitwiseXor32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                          PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.xor_(reg, inst->Arg(0).U32());
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.xor_(reg, inst->Arg(1).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.xor_(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetBitwiseNot32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                          PassInfo& pass_info, IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
    c.not_(reg);
    return true;
}

static bool EmitComputeOffsetUMin32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                                    IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.mov(ecx, inst->Arg(0).U32());
        c.cmp(reg, ecx);
        c.cmova(reg, ecx);
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.mov(ecx, inst->Arg(1).U32());
        c.cmp(reg, ecx);
        c.cmova(reg, ecx);
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.cmp(reg, dword[rsp]);
        c.cmova(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetUMax32(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                                    IR::Inst* inst) {
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.mov(ecx, inst->Arg(0).U32());
        c.cmp(reg, ecx);
        c.cmovb(reg, ecx);
    } else if (inst->Arg(1).IsImmediate()) {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.mov(ecx, inst->Arg(1).U32());
        c.cmp(reg, ecx);
        c.cmovb(reg, ecx);
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
        c.push(reg.cvt64());
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.cmp(reg, dword[rsp]);
        c.cmovb(reg, dword[rsp]);
        c.add(rsp, 8);
    }
    return true;
}

static bool EmitComputeOffsetBitFieldUExtract(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg,
                                              PassInfo& pass_info, IR::Inst* inst) {
    // We asume that the count is always less than 32, Is this correct?
    ASSERT(!inst->AreAllArgsImmediates());
    if (inst->Arg(0).IsImmediate()) {
        c.mov(reg, inst->Arg(0).U32());
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(0)));
    }
    bool in_stack = false;
    if (inst->Arg(1).IsImmediate()) {
        c.shr(reg, inst->Arg(1).U32());
    } else {
        c.push(reg.cvt64());
        in_stack = true;
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(1)));
        c.mov(ecx, reg);
        c.shr(dword[rsp], cl);
    }
    if (inst->Arg(2).IsImmediate()) {
        if (in_stack) {
            c.pop(reg.cvt64());
        }
        c.and_(reg, (1U << inst->Arg(2).U32()) - 1);
    } else {
        if (!in_stack) {
            c.push(reg.cvt64());
        }
        POP_ABORT_ON_FAILURE(ComputeOffset(c, reg, pass_info, inst->Arg(2)));
        c.mov(ecx, reg);
        c.mov(edx, 1);
        c.shl(edx, cl);
        c.dec(edx);
        c.and_(dword[rsp], edx);
        c.pop(reg.cvt64());
    }
    return true;
}

static bool IsAllowedOffsetInstruction(const IR::Inst* inst) {
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetUserData:
    case IR::Opcode::ReadConst:
    case IR::Opcode::ReadConstBuffer:
    case IR::Opcode::IAdd32:
    case IR::Opcode::ISub32:
    case IR::Opcode::IMul32:
    case IR::Opcode::ShiftLeftLogical32:
    case IR::Opcode::ShiftRightLogical32:
    case IR::Opcode::BitwiseAnd32:
    case IR::Opcode::BitwiseOr32:
    case IR::Opcode::BitwiseXor32:
    case IR::Opcode::BitwiseNot32:
    case IR::Opcode::UMin32:
    case IR::Opcode::UMax32:
    case IR::Opcode::BitFieldUExtract:
        return true;
    default:
        return false;
    }
}

static bool ComputeOffset(Xbyak::CodeGenerator& c, Xbyak::Reg32 reg, PassInfo& pass_info,
                          const IR::Value& off_dw) {
    ASSERT(reg != ecx && reg != edx);
    auto inst = off_dw.Inst();
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetUserData:
        c.mov(reg, ptr[rsi + (static_cast<u32>(inst->Arg(0).ScalarReg()) << 2)]);
        return true;
    case IR::Opcode::ReadConst:
    case IR::Opcode::ReadConstBuffer:
        if (u16 offset = GetFlatbufOffset(pass_info.DeduplicateInstruction(inst)); offset != 0) {
            c.mov(reg, ptr[rsi + (offset << 2)]);
            return true;
        }
        return false;
    case IR::Opcode::IAdd32:
        ABORT_ON_FAILURE(EmitComputeOffsetIAdd32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::ISub32:
        ABORT_ON_FAILURE(EmitComputeOffsetISub32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::IMul32:
        ABORT_ON_FAILURE(EmitComputeOffsetIMul32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::ShiftLeftLogical32:
        ABORT_ON_FAILURE(EmitComputeOffsetShiftLeftLogical32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::ShiftRightLogical32:
        ABORT_ON_FAILURE(EmitComputeOffsetShiftRightLogical32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::BitwiseAnd32:
        ABORT_ON_FAILURE(EmitComputeOffsetBitwiseAnd32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::BitwiseOr32:
        ABORT_ON_FAILURE(EmitComputeOffsetBitwiseOr32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::BitwiseXor32:
        ABORT_ON_FAILURE(EmitComputeOffsetBitwiseXor32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::BitwiseNot32:
        ABORT_ON_FAILURE(EmitComputeOffsetBitwiseNot32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::UMin32:
        ABORT_ON_FAILURE(EmitComputeOffsetUMin32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::UMax32:
        ABORT_ON_FAILURE(EmitComputeOffsetUMax32(c, reg, pass_info, inst));
        return true;
    case IR::Opcode::BitFieldUExtract:
        ABORT_ON_FAILURE(EmitComputeOffsetBitFieldUExtract(c, reg, pass_info, inst));
        return true;
    default:
        LOG_ERROR(Render_Recompiler, "Unexpected instruction for offset computation, {}",
                  magic_enum::enum_name(inst->GetOpcode()));
        return false;
    }
}

static inline bool PushPtr(Xbyak::CodeGenerator& c, PassInfo& pass_info, const IR::Value& off_dw) {
    c.push(rdi);
    if (off_dw.IsImmediate()) {
        c.mov(rdi, ptr[rdi + (off_dw.U32() << 2)]);
    } else {
        ABORT_ON_FAILURE(ComputeOffset(c, r10d, pass_info, off_dw));
        c.shl(r10d, 2);
        c.mov(r10d, r10d);
        c.mov(rdi, ptr[rdi + r10]);
    }
    c.mov(r10, 0xFFFFFFFFFFFFULL);
    c.and_(rdi, r10);
    return true;
}

static inline void PopPtr(Xbyak::CodeGenerator& c) {
    c.pop(rdi);
}

static void VisitPointer(const IR::Value& off_dw, IR::Inst* subtree, PassInfo& pass_info,
                         Xbyak::CodeGenerator& c) {
    if (subtree->GetOpcode() == IR::Opcode::ReadConst && subtree->Flags<u16>() == 0 ||
        subtree->GetOpcode() == IR::Opcode::ReadConstBuffer &&
            subtree->Flags<IR::BufferInstInfo>().flatbuf_off_dw == 0) {
        return;
    }

    if (!PushPtr(c, pass_info, off_dw)) {
        LOG_ERROR(Render_Recompiler, "Failed to compute offset for SRT walker");
        return;
    }
    PassInfo::PtrUserList* use_list = pass_info.GetUsesAsPointer(subtree);
    ASSERT(use_list);

    // First copy all the src data from this tree level
    // That way, all data that was contiguous in the guest SRT is also contiguous in the
    // flattened buffer.
    // TODO src and dst are contiguous. Optimize with wider loads/stores
    // TODO if this subtree is dynamically indexed, don't compact it (keep it sparse)
    for (auto [src_off_dw, use] : *use_list) {
        if (src_off_dw.IsImmediate()) {
            c.mov(r10d, ptr[rdi + (src_off_dw.U32() << 2)]);
        } else {
            if (!ComputeOffset(c, r10d, pass_info, src_off_dw)) {
                LOG_ERROR(Render_Recompiler, "Failed to compute offset for SRT walker");
                continue;
            }
            c.shl(r10d, 2);
            c.mov(r10d, r10d);
            c.mov(r10d, dword[rdi + r10]);
        }
        c.mov(ptr[rsi + (pass_info.dst_off_dw << 2)], r10d);

        SetFlatbufOffset(use, pass_info.dst_off_dw);
        pass_info.dst_off_dw++;
    }

    // Then visit any children used as pointers
    for (const auto [src_off_dw, use] : *use_list) {
        if (pass_info.GetUsesAsPointer(use)) {
            VisitPointer(src_off_dw, use, pass_info, c);
        }
    }

    PopPtr(c);
}

static void GenerateSrtProgram(Info& info, PassInfo& pass_info) {
    Xbyak::CodeGenerator& c = g_srt_codegen;

    if (pass_info.srt_roots.empty()) {
        return;
    }
    std::scoped_lock lock{g_srt_codegen_mutex};

    // Register the signal handler for SRT walker, if not already registered
    if (g_srt_codegen_start == nullptr) {
        g_srt_codegen_start = c.getCurr();
        auto* signals = Core::Signals::Instance();
        // Call after the memory invalidation handler
        constexpr u32 priority = 1;
        signals->RegisterAccessViolationHandler(SrtWalkerSignalHandler, priority);
    }

    info.srt_info.walker_func = c.getCurr<PFN_SrtWalker>();
    pass_info.dst_off_dw = NUM_USER_DATA_REGS;
    ASSERT(pass_info.dst_off_dw == info.srt_info.flattened_bufsize_dw);

    for (const auto& [sgpr_base, root] : pass_info.srt_roots) {
        VisitPointer(IR::Value(static_cast<u32>(sgpr_base)), root, pass_info, c);
    }

    c.ret();
    c.ready();

    info.srt_info.walker_func_size =
        c.getCurr() - reinterpret_cast<const u8*>(info.srt_info.walker_func);

    if (EmulatorSettings.IsDumpShaders()) {
        DumpSrtProgram(info, reinterpret_cast<const u8*>(info.srt_info.walker_func),
                       info.srt_info.walker_func_size);
    }

    info.srt_info.flattened_bufsize_dw = pass_info.dst_off_dw;
}

static bool IsReadConstSource(const IR::Value base) {
    auto* inst = base.TryInst();
    if (!inst) {
        return false;
    }
    return inst->GetOpcode() == IR::Opcode::GetUserData ||
           inst->GetOpcode() == IR::Opcode::ReadConst ||
           inst->GetOpcode() == IR::Opcode::ReadConstBuffer;
}

void SimplifyReadConstAddressAdd(IR::Inst& inst) {
    // This handles the following pattern by combining the addition with the offset
    // s_add_u32    s12, s2, <offset>
    // s_addc_u32   s13, s3, 0
    // s_load_dword s16, s[12:13], 0x0

    if (inst.GetOpcode() != IR::Opcode::ReadConst) {
        return;
    }
    IR::Inst* addr = inst.Arg(0).Inst();
    IR::Inst* hi = addr->Arg(1).TryInst();
    IR::Inst* lo = addr->Arg(0).TryInst();
    if (!hi || !lo) {
        return;
    }

    if (lo->GetOpcode() != IR::Opcode::IAdd32 || hi->GetOpcode() != IR::Opcode::IAdd32) {
        return;
    }

    IR::Value add_offset;
    IR::Value base;
    if (base = lo->Arg(0); IsReadConstSource(base)) {
        add_offset = lo->Arg(1);
    } else if (base = lo->Arg(1); IsReadConstSource(base)) {
        add_offset = lo->Arg(0);
    } else {
        return;
    }

    IR::Inst* sel = hi->Arg(1).TryInst();
    if (!sel || sel->GetOpcode() != IR::Opcode::SelectU32) {
        return;
    }

    IR::Value sel_true = sel->Arg(1);
    IR::Value sel_false = sel->Arg(2);
    if (!sel_true.IsImmediate() || !sel_false.IsImmediate() || sel_true.U32() != 1 ||
        sel_false.U32() != 0) {
        return;
    }

    addr->SetArg(0, base);
    addr->SetArg(1, hi->Arg(0));
    for (auto [user, operand] : addr->Uses()) {
        ASSERT(user->GetOpcode() == IR::Opcode::ReadConst && operand == 0);
        IR::IREmitter ir{*user->GetParent(), IR::Block::InstructionList::s_iterator_to(*user)};
        IR::U32 offset = IR::U32{user->Arg(1)};
        IR::U32 dw_add_offset =
            add_offset.IsImmediate()
                ? ir.Imm32(add_offset.U32() >> 2u)
                : IR::U32{ir.ShiftRightLogical(IR::U32{add_offset}, ir.Imm32(2u))};
        if (offset.IsImmediate() && dw_add_offset.IsImmediate()) {
            user->SetArg(1, ir.Imm32(offset.U32() + dw_add_offset.U32()));
        } else {
            user->SetArg(1, ir.IAdd(offset, dw_add_offset));
        }
    }
}

} // Anonymous namespace

void FlattenExtendedUserdataPass(IR::Program& program) {
    auto& post_order = program.post_order_blocks;
    PassInfo pass_info;

    // traverse at end and assign offsets to duplicate readconsts, using
    // vn_to_inst as the source
    boost::container::small_vector<IR::Inst*, 32> all_readconsts, visited;
    std::queue<IR::Inst*> queue;

    for (auto it = post_order.rbegin(); it != post_order.rend(); it++) {
        IR::Block* block{*it};
        for (IR::Inst& inst : *block) {
            if (inst.GetOpcode() != IR::Opcode::ReadConst &&
                inst.GetOpcode() != IR::Opcode::ReadConstBuffer) {
                continue;
            }

            if (inst.GetOpcode() == IR::Opcode::ReadConstBuffer) {
                // Only flatten ReadConstBuffer if it was marked as a sharp source in the
                // resource discovery pass
                auto inst_info = inst.Flags<IR::BufferInstInfo>();
                if (!inst_info.sharp_source) {
                    continue;
                }
            }

            SimplifyReadConstAddressAdd(inst);

            all_readconsts.push_back(&inst);

            auto offset = inst.Arg(1);
            if (offset.IsImmediate()) {
                continue;
            }

            queue.push(offset.Inst());
            while (!queue.empty()) {
                IR::Inst* inst{queue.front()};
                queue.pop();

                if (inst->GetOpcode() == IR::Opcode::ReadConstBuffer) {
                    auto buffer_inst_info = inst->Flags<IR::BufferInstInfo>();
                    if (!buffer_inst_info.sharp_source.Value()) {
                        all_readconsts.push_back(inst);
                        auto offset = inst->Arg(1);
                        if (!offset.IsImmediate()) {
                            auto arg_inst = offset.Inst();
                            if (std::ranges::find(visited, arg_inst) == visited.end()) {
                                visited.push_back(arg_inst);
                                queue.push(arg_inst);
                            }
                        }
                    }
                    continue;
                }
                if (inst->GetOpcode() == IR::Opcode::GetUserData ||
                    inst->GetOpcode() == IR::Opcode::ReadConst ||
                    !IsAllowedOffsetInstruction(inst)) {
                    continue;
                }
                for (size_t arg = inst->NumArgs(); arg--;) {
                    const IR::Value arg_value = inst->Arg(arg);
                    if (arg_value.IsImmediate()) {
                        continue;
                    }
                    IR::Inst* arg_inst = arg_value.Inst();
                    if (std::ranges::find(visited, arg_inst) == visited.end()) {
                        visited.push_back(arg_inst);
                        queue.push(arg_inst);
                    }
                }
            }
        }
    }

    for (auto inst : all_readconsts) {
        if (pass_info.DeduplicateInstruction(inst) != inst) {
            // This is a duplicate of a readconst we've already visited
            continue;
        }

        IR::Inst* base = inst->Arg(0).Inst();
        if (auto* inst = base->Arg(0).TryInst();
            inst && inst->GetOpcode() == IR::Opcode::ReadFirstLane) {
            continue;
        }
        ASSERT_MSG(IsReadConstSource(base->Arg(0)), "ReadConst base low not from constant memory");
        ASSERT_MSG(IsReadConstSource(base->Arg(1)), "ReadConst base high not from constant memory");

        IR::Inst* ptr_lo = base->Arg(0).Inst();
        ptr_lo = pass_info.DeduplicateInstruction(ptr_lo);

        auto ptr_uses_kv = pass_info.pointer_uses.try_emplace(ptr_lo, PassInfo::PtrUserList{});
        PassInfo::PtrUserList& user_list = ptr_uses_kv.first->second;

        user_list[inst->Arg(1)] = inst;

        if (ptr_lo->GetOpcode() == IR::Opcode::GetUserData) {
            IR::ScalarReg ud_reg = ptr_lo->Arg(0).ScalarReg();
            pass_info.srt_roots[ud_reg] = ptr_lo;
        }
    }

    GenerateSrtProgram(program.info, pass_info);

    // Assign offsets to duplicate readconsts
    for (IR::Inst* readconst : all_readconsts) {
        ASSERT(pass_info.vn_to_inst.contains(pass_info.gvn_table.GetValueNumber(readconst)));
        IR::Inst* original = pass_info.DeduplicateInstruction(readconst);
        SetFlatbufOffset(readconst, GetFlatbufOffset(original));
    }

    program.info.RefreshFlatBuf();
}

} // namespace Shader::Optimization

#else

// Portable ARM64 SRT (extended userdata) bytecode compiler & interpreter.
// Mirrors the upstream x86-64 FlattenExtendedUserdataPass IR analysis, GVN deduplication,
// flatbuf offset assignment, and pointer-tree flattening — replacing Xbyak machine code +
// Zydis fault-patching with bounds-checked guest->host (Core::MemoryManager::HostPtr) loads.

namespace {

using namespace Shader;

struct PortablePassInfo {
    struct PointerListCompare {
        bool operator()(const IR::Value& a, const IR::Value& b) const {
            if (a.IsImmediate() && b.IsImmediate()) {
                return a.U32() < b.U32();
            } else if (!a.IsImmediate() && !b.IsImmediate()) {
                auto a_inst = a.Inst();
                auto b_inst = b.Inst();
                auto a_block = a_inst->GetParent();
                auto b_block = b_inst->GetParent();
                if (a_block != b_block) {
                    return a_block < b_block;
                }
                auto it = a_block->Instructions().iterator_to(*a_inst);
                auto end = a_block->Instructions().end();
                for (; it != end; ++it) {
                    if (&*it == b_inst) {
                        return true;
                    }
                }
                return false;
            } else {
                return a.IsImmediate();
            }
        }
    };

    using PtrUserList =
        boost::container::flat_map<IR::Value, Shader::IR::Inst*, PointerListCompare>;

    Optimization::SrtGvnTable gvn_table;
    std::unordered_map<IR::Inst*, PtrUserList> pointer_uses;
    boost::container::small_flat_map<IR::ScalarReg, IR::Inst*, 1> srt_roots;
    std::unordered_map<u32, IR::Inst*> vn_to_inst;
    u16 dst_off_dw = 0;

    PtrUserList* GetUsesAsPointer(IR::Inst* inst) {
        auto it = pointer_uses.find(inst);
        return it != pointer_uses.end() ? &it->second : nullptr;
    }

    IR::Inst* DeduplicateInstruction(IR::Inst* inst) {
        auto it = vn_to_inst.try_emplace(gvn_table.GetValueNumber(inst), inst);
        return it.first->second;
    }
};

enum class ExprOpKind : u8 {
    Imm,
    LoadFlat,
    IAdd,
    ISub,
    IMul,
    Shl,
    Shr,
    And,
    Or,
    Xor,
    Not,
    UMin,
    UMax,
    Bfe,
};

struct ExprOp {
    ExprOpKind kind;
    u32 imm;
};

enum class WalkOpKind : u8 {
    PushRootImm,
    PushChildImm,
    PushChildExpr,
    CopyDwImm,
    CopyDwExpr,
    PopPtr,
};

struct WalkOp {
    WalkOpKind kind;
    u32 a;
    u32 b;
    u32 c;
};

struct PortableSrtProgram {
    std::vector<WalkOp> walk_ops;
    std::vector<ExprOp> expr_ops;
};

struct PortableSrtBlobHeader {
    u32 magic;
    u32 version;
    u32 walk_count;
    u32 expr_count;
};

constexpr u32 kPortableSrtMagic = 0x50535254u; // "PSRT"
constexpr u32 kPortableSrtVersion = 1u;

std::mutex g_portable_srt_mutex;
std::vector<std::unique_ptr<u8[]>> g_portable_srt_blobs;

static u32 EvalSrtExpr(const ExprOp* exprs, u32 expr_count, u32 begin, u32 len, const u32* flat_dst) {
    std::array<u32, 64> st{};
    size_t sp = 0;
    const auto push = [&](u32 v) {
        if (sp < st.size()) st[sp++] = v;
    };
    const auto pop = [&]() -> u32 { return sp > 0 ? st[--sp] : 0u; };

    for (u32 i = 0; i < len && begin + i < expr_count; ++i) {
        const auto& op = exprs[begin + i];
        switch (op.kind) {
        case ExprOpKind::Imm:
            push(op.imm);
            break;
        case ExprOpKind::LoadFlat:
            push(flat_dst[op.imm]);
            break;
        case ExprOpKind::IAdd: {
            const u32 b = pop(), a = pop();
            push(a + b);
            break;
        }
        case ExprOpKind::ISub: {
            const u32 b = pop(), a = pop();
            push(a - b);
            break;
        }
        case ExprOpKind::IMul: {
            const u32 b = pop(), a = pop();
            push(a * b);
            break;
        }
        case ExprOpKind::Shl: {
            const u32 b = pop(), a = pop();
            push(a << (b & 31u));
            break;
        }
        case ExprOpKind::Shr: {
            const u32 b = pop(), a = pop();
            push(a >> (b & 31u));
            break;
        }
        case ExprOpKind::And: {
            const u32 b = pop(), a = pop();
            push(a & b);
            break;
        }
        case ExprOpKind::Or: {
            const u32 b = pop(), a = pop();
            push(a | b);
            break;
        }
        case ExprOpKind::Xor: {
            const u32 b = pop(), a = pop();
            push(a ^ b);
            break;
        }
        case ExprOpKind::Not: {
            const u32 a = pop();
            push(~a);
            break;
        }
        case ExprOpKind::UMin: {
            const u32 b = pop(), a = pop();
            push(a < b ? a : b);
            break;
        }
        case ExprOpKind::UMax: {
            const u32 b = pop(), a = pop();
            push(a > b ? a : b);
            break;
        }
        case ExprOpKind::Bfe: {
            const u32 count = pop(), offset = pop(), base = pop();
            const u32 mask = count >= 32u ? 0xFFFFFFFFu : ((1u << count) - 1u);
            push((base >> (offset & 31u)) & mask);
            break;
        }
        }
    }
    return sp > 0 ? st[sp - 1] : 0u;
}

static void ExecutePortableSrtBlob(const u8* blob, size_t blob_size, const u32* user_data,
                                   u32* flat_dst) {
    if (!blob || blob_size < sizeof(PortableSrtBlobHeader)) return;
    PortableSrtBlobHeader hdr{};
    std::memcpy(&hdr, blob, sizeof(hdr));
    if (hdr.magic != kPortableSrtMagic || hdr.version != kPortableSrtVersion) return;
    const size_t walk_bytes = static_cast<size_t>(hdr.walk_count) * sizeof(WalkOp);
    const size_t expr_bytes = static_cast<size_t>(hdr.expr_count) * sizeof(ExprOp);
    if (sizeof(hdr) + walk_bytes + expr_bytes > blob_size) return;

    const auto* walk_ops = reinterpret_cast<const WalkOp*>(blob + sizeof(hdr));
    const auto* expr_ops = reinterpret_cast<const ExprOp*>(blob + sizeof(hdr) + walk_bytes);

    const u64 guest_base = Core::MemoryManager::GuestBase();
    const u64 guest_size = Core::MemoryManager::GuestSize();
    if (!guest_base || !guest_size) return;

    std::array<u64, 32> ptr_stack{};
    size_t ptr_sp = 0;
    u64 cur_guest = 0;

    const auto read_u32 = [&](u64 gaddr) -> u32 {
        if (gaddr == 0 || gaddr + 4 > guest_size) return 0u;
        u32 v = 0;
        std::memcpy(&v, reinterpret_cast<const void*>(guest_base + gaddr), 4);
        return v;
    };
    const auto read_ptr = [&](u64 gaddr) -> u64 {
        if (gaddr == 0 || gaddr + 8 > guest_size) return 0ULL;
        u64 raw = 0;
        std::memcpy(&raw, reinterpret_cast<const void*>(guest_base + gaddr), 8);
        const u64 masked = raw & 0xFFFFFFFFFFFFULL;
        return (masked != 0 && masked < guest_size) ? masked : 0ULL;
    };

    for (u32 i = 0; i < hdr.walk_count; ++i) {
        const auto& op = walk_ops[i];
        switch (op.kind) {
        case WalkOpKind::PushRootImm: {
            if (ptr_sp < ptr_stack.size()) ptr_stack[ptr_sp++] = cur_guest;
            u64 raw = 0;
            if (op.a + 1 < NUM_USER_DATA_REGS) {
                std::memcpy(&raw, user_data + op.a, 8);
            }
            const u64 masked = raw & 0xFFFFFFFFFFFFULL;
            cur_guest = (masked != 0 && masked < guest_size) ? masked : 0ULL;
            break;
        }
        case WalkOpKind::PushChildImm: {
            if (ptr_sp < ptr_stack.size()) ptr_stack[ptr_sp++] = cur_guest;
            cur_guest = cur_guest ? read_ptr(cur_guest + (static_cast<u64>(op.a) << 2)) : 0ULL;
            break;
        }
        case WalkOpKind::PushChildExpr: {
            if (ptr_sp < ptr_stack.size()) ptr_stack[ptr_sp++] = cur_guest;
            const u32 off_dw = EvalSrtExpr(expr_ops, hdr.expr_count, op.a, op.b, flat_dst);
            cur_guest = cur_guest ? read_ptr(cur_guest + (static_cast<u64>(off_dw) << 2)) : 0ULL;
            break;
        }
        case WalkOpKind::CopyDwImm: {
            flat_dst[op.b] = cur_guest ? read_u32(cur_guest + (static_cast<u64>(op.a) << 2)) : 0u;
            break;
        }
        case WalkOpKind::CopyDwExpr: {
            const u32 off_dw = EvalSrtExpr(expr_ops, hdr.expr_count, op.a, op.b, flat_dst);
            flat_dst[op.c] = cur_guest ? read_u32(cur_guest + (static_cast<u64>(off_dw) << 2)) : 0u;
            break;
        }
        case WalkOpKind::PopPtr: {
            cur_guest = ptr_sp > 0 ? ptr_stack[--ptr_sp] : 0ULL;
            break;
        }
        }
    }
}

static PFN_SrtWalker StorePortableSrtBlob(const u8* data, size_t size) {
    if (!data || size < sizeof(PortableSrtBlobHeader)) return nullptr;
    PortableSrtBlobHeader hdr{};
    std::memcpy(&hdr, data, sizeof(hdr));
    if (hdr.magic != kPortableSrtMagic || hdr.version != kPortableSrtVersion) return nullptr;
    const size_t expected = sizeof(hdr) +
                            static_cast<size_t>(hdr.walk_count) * sizeof(WalkOp) +
                            static_cast<size_t>(hdr.expr_count) * sizeof(ExprOp);
    if (expected != size) return nullptr;
    auto copy = std::make_unique<u8[]>(size);
    std::memcpy(copy.get(), data, size);
    u8* raw_ptr = copy.get();
    {
        std::scoped_lock lk{g_portable_srt_mutex};
        g_portable_srt_blobs.push_back(std::move(copy));
    }
    return reinterpret_cast<PFN_SrtWalker>(raw_ptr);
}

static inline u16 PortableGetFlatbufOffset(const IR::Inst* inst) {
    if (inst->GetOpcode() == IR::Opcode::ReadConstBuffer) {
        return inst->Flags<IR::BufferInstInfo>().flatbuf_off_dw;
    }
    if (inst->GetOpcode() == IR::Opcode::ReadConst) {
        return inst->Flags<u16>();
    }
    return 0;
}

static inline void PortableSetFlatbufOffset(IR::Inst* inst, u16 offset) {
    if (inst->GetOpcode() == IR::Opcode::ReadConstBuffer) {
        auto inst_info = inst->Flags<IR::BufferInstInfo>();
        inst_info.flatbuf_off_dw.Assign(offset);
        inst->SetFlags(inst_info);
        return;
    }
    if (inst->GetOpcode() == IR::Opcode::ReadConst) {
        inst->SetFlags(offset);
    }
}

static bool PortableIsReadConstSource(const IR::Value base) {
    auto* inst = base.TryInst();
    if (!inst) return false;
    return inst->GetOpcode() == IR::Opcode::GetUserData ||
           inst->GetOpcode() == IR::Opcode::ReadConst ||
           inst->GetOpcode() == IR::Opcode::ReadConstBuffer;
}

static bool PortableIsAllowedOffsetInstruction(const IR::Inst* inst) {
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetUserData:
    case IR::Opcode::ReadConst:
    case IR::Opcode::ReadConstBuffer:
    case IR::Opcode::IAdd32:
    case IR::Opcode::ISub32:
    case IR::Opcode::IMul32:
    case IR::Opcode::ShiftLeftLogical32:
    case IR::Opcode::ShiftRightLogical32:
    case IR::Opcode::BitwiseAnd32:
    case IR::Opcode::BitwiseOr32:
    case IR::Opcode::BitwiseXor32:
    case IR::Opcode::BitwiseNot32:
    case IR::Opcode::UMin32:
    case IR::Opcode::UMax32:
    case IR::Opcode::BitFieldUExtract:
        return true;
    default:
        return false;
    }
}

static void PortableSimplifyReadConstAddressAdd(IR::Inst& inst) {
    if (inst.GetOpcode() != IR::Opcode::ReadConst) return;
    IR::Inst* addr = inst.Arg(0).Inst();
    IR::Inst* hi = addr->Arg(1).TryInst();
    IR::Inst* lo = addr->Arg(0).TryInst();
    if (!hi || !lo) return;
    if (lo->GetOpcode() != IR::Opcode::IAdd32 || hi->GetOpcode() != IR::Opcode::IAdd32) return;

    IR::Value add_offset;
    IR::Value base;
    if (base = lo->Arg(0); PortableIsReadConstSource(base)) {
        add_offset = lo->Arg(1);
    } else if (base = lo->Arg(1); PortableIsReadConstSource(base)) {
        add_offset = lo->Arg(0);
    } else {
        return;
    }

    IR::Inst* sel = hi->Arg(1).TryInst();
    if (!sel || sel->GetOpcode() != IR::Opcode::SelectU32) return;
    IR::Value sel_true = sel->Arg(1);
    IR::Value sel_false = sel->Arg(2);
    if (!sel_true.IsImmediate() || !sel_false.IsImmediate() || sel_true.U32() != 1 ||
        sel_false.U32() != 0) {
        return;
    }

    addr->SetArg(0, base);
    addr->SetArg(1, hi->Arg(0));
    for (auto [user, operand] : addr->Uses()) {
        ASSERT(user->GetOpcode() == IR::Opcode::ReadConst && operand == 0);
        IR::IREmitter ir{*user->GetParent(), IR::Block::InstructionList::s_iterator_to(*user)};
        IR::U32 offset = IR::U32{user->Arg(1)};
        IR::U32 dw_add_offset =
            add_offset.IsImmediate()
                ? ir.Imm32(add_offset.U32() >> 2u)
                : IR::U32{ir.ShiftRightLogical(IR::U32{add_offset}, ir.Imm32(2u))};
        if (offset.IsImmediate() && dw_add_offset.IsImmediate()) {
            user->SetArg(1, ir.Imm32(offset.U32() + dw_add_offset.U32()));
        } else {
            user->SetArg(1, ir.IAdd(offset, dw_add_offset));
        }
    }
}

static bool CompileOffsetExpr(std::vector<ExprOp>& out, PortablePassInfo& pass_info,
                              const IR::Value& val) {
    if (val.IsImmediate()) {
        out.push_back({ExprOpKind::Imm, val.U32()});
        return true;
    }
    IR::Inst* inst = val.Inst();
    switch (inst->GetOpcode()) {
    case IR::Opcode::GetUserData:
        out.push_back({ExprOpKind::LoadFlat, static_cast<u32>(inst->Arg(0).ScalarReg())});
        return true;
    case IR::Opcode::ReadConst:
    case IR::Opcode::ReadConstBuffer: {
        const u16 off = PortableGetFlatbufOffset(pass_info.DeduplicateInstruction(inst));
        if (off == 0) return false;
        out.push_back({ExprOpKind::LoadFlat, off});
        return true;
    }
    case IR::Opcode::BitwiseNot32:
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(0))) return false;
        out.push_back({ExprOpKind::Not, 0});
        return true;
    case IR::Opcode::BitFieldUExtract:
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(0))) return false;
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(1))) return false;
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(2))) return false;
        out.push_back({ExprOpKind::Bfe, 0});
        return true;
    case IR::Opcode::IAdd32:
    case IR::Opcode::ISub32:
    case IR::Opcode::IMul32:
    case IR::Opcode::ShiftLeftLogical32:
    case IR::Opcode::ShiftRightLogical32:
    case IR::Opcode::BitwiseAnd32:
    case IR::Opcode::BitwiseOr32:
    case IR::Opcode::BitwiseXor32:
    case IR::Opcode::UMin32:
    case IR::Opcode::UMax32: {
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(0))) return false;
        if (!CompileOffsetExpr(out, pass_info, inst->Arg(1))) return false;
        ExprOpKind k = ExprOpKind::IAdd;
        switch (inst->GetOpcode()) {
        case IR::Opcode::IAdd32: k = ExprOpKind::IAdd; break;
        case IR::Opcode::ISub32: k = ExprOpKind::ISub; break;
        case IR::Opcode::IMul32: k = ExprOpKind::IMul; break;
        case IR::Opcode::ShiftLeftLogical32: k = ExprOpKind::Shl; break;
        case IR::Opcode::ShiftRightLogical32: k = ExprOpKind::Shr; break;
        case IR::Opcode::BitwiseAnd32: k = ExprOpKind::And; break;
        case IR::Opcode::BitwiseOr32: k = ExprOpKind::Or; break;
        case IR::Opcode::BitwiseXor32: k = ExprOpKind::Xor; break;
        case IR::Opcode::UMin32: k = ExprOpKind::UMin; break;
        case IR::Opcode::UMax32: k = ExprOpKind::UMax; break;
        default: break;
        }
        out.push_back({k, 0});
        return true;
    }
    default:
        return false;
    }
}

static void PortableVisitPointer(const IR::Value& off_dw, IR::Inst* subtree,
                                 PortablePassInfo& pass_info, PortableSrtProgram& prog,
                                 bool is_root) {
    if (!is_root) {
        if ((subtree->GetOpcode() == IR::Opcode::ReadConst && subtree->Flags<u16>() == 0) ||
            (subtree->GetOpcode() == IR::Opcode::ReadConstBuffer &&
             subtree->Flags<IR::BufferInstInfo>().flatbuf_off_dw == 0)) {
            return;
        }
    }

    if (is_root) {
        prog.walk_ops.push_back({WalkOpKind::PushRootImm, off_dw.U32(), 0, 0});
    } else if (off_dw.IsImmediate()) {
        prog.walk_ops.push_back({WalkOpKind::PushChildImm, off_dw.U32(), 0, 0});
    } else {
        const u32 begin = static_cast<u32>(prog.expr_ops.size());
        if (!CompileOffsetExpr(prog.expr_ops, pass_info, off_dw)) {
            prog.expr_ops.resize(begin);
            LOG_ERROR(Render_Recompiler, "Portable SRT: failed to compile pointer offset expr");
            return;
        }
        const u32 len = static_cast<u32>(prog.expr_ops.size()) - begin;
        prog.walk_ops.push_back({WalkOpKind::PushChildExpr, begin, len, 0});
    }

    auto* use_list = pass_info.GetUsesAsPointer(subtree);
    if (!use_list) {
        prog.walk_ops.push_back({WalkOpKind::PopPtr, 0, 0, 0});
        return;
    }

    for (auto [src_off_dw, use] : *use_list) {
        if (src_off_dw.IsImmediate()) {
            prog.walk_ops.push_back(
                {WalkOpKind::CopyDwImm, src_off_dw.U32(), pass_info.dst_off_dw, 0});
        } else {
            const u32 begin = static_cast<u32>(prog.expr_ops.size());
            if (!CompileOffsetExpr(prog.expr_ops, pass_info, src_off_dw)) {
                prog.expr_ops.resize(begin);
                LOG_ERROR(Render_Recompiler, "Portable SRT: failed to compile copy offset expr");
                continue;
            }
            const u32 len = static_cast<u32>(prog.expr_ops.size()) - begin;
            prog.walk_ops.push_back(
                {WalkOpKind::CopyDwExpr, begin, len, pass_info.dst_off_dw});
        }
        PortableSetFlatbufOffset(use, pass_info.dst_off_dw);
        pass_info.dst_off_dw++;
    }

    for (const auto [src_off_dw, use] : *use_list) {
        if (pass_info.GetUsesAsPointer(use)) {
            PortableVisitPointer(src_off_dw, use, pass_info, prog, false);
        }
    }

    prog.walk_ops.push_back({WalkOpKind::PopPtr, 0, 0, 0});
}

} // namespace

namespace Shader {

PFN_SrtWalker RegisterWalkerCode(const u8* ptr, size_t size) {
    return StorePortableSrtBlob(ptr, size);
}

void RunPortableSrtWalker(PFN_SrtWalker walker, size_t walker_size, const u32* user_data,
                          u32* flat_dst) {
    if (!walker || walker_size < sizeof(PortableSrtBlobHeader)) return;
    ExecutePortableSrtBlob(reinterpret_cast<const u8*>(walker), walker_size, user_data, flat_dst);
}

namespace Optimization {

void FlattenExtendedUserdataPass(IR::Program& program) {
    auto& post_order = program.post_order_blocks;
    PortablePassInfo pass_info;

    boost::container::small_vector<IR::Inst*, 32> all_readconsts, visited;
    std::queue<IR::Inst*> queue;

    for (auto it = post_order.rbegin(); it != post_order.rend(); ++it) {
        IR::Block* block{*it};
        for (IR::Inst& inst : *block) {
            if (inst.GetOpcode() != IR::Opcode::ReadConst &&
                inst.GetOpcode() != IR::Opcode::ReadConstBuffer) {
                continue;
            }
            if (inst.GetOpcode() == IR::Opcode::ReadConstBuffer) {
                auto inst_info = inst.Flags<IR::BufferInstInfo>();
                if (!inst_info.sharp_source) {
                    continue;
                }
            }

            PortableSimplifyReadConstAddressAdd(inst);
            all_readconsts.push_back(&inst);

            auto offset = inst.Arg(1);
            if (offset.IsImmediate()) continue;

            queue.push(offset.Inst());
            while (!queue.empty()) {
                IR::Inst* cur{queue.front()};
                queue.pop();
                if (cur->GetOpcode() == IR::Opcode::ReadConstBuffer) {
                    auto bi = cur->Flags<IR::BufferInstInfo>();
                    if (!bi.sharp_source.Value()) {
                        all_readconsts.push_back(cur);
                        auto sub_off = cur->Arg(1);
                        if (!sub_off.IsImmediate()) {
                            auto arg_inst = sub_off.Inst();
                            if (std::ranges::find(visited, arg_inst) == visited.end()) {
                                visited.push_back(arg_inst);
                                queue.push(arg_inst);
                            }
                        }
                    }
                    continue;
                }
                if (cur->GetOpcode() == IR::Opcode::GetUserData ||
                    cur->GetOpcode() == IR::Opcode::ReadConst ||
                    !PortableIsAllowedOffsetInstruction(cur)) {
                    continue;
                }
                for (size_t arg = cur->NumArgs(); arg--;) {
                    const IR::Value arg_value = cur->Arg(arg);
                    if (arg_value.IsImmediate()) continue;
                    IR::Inst* arg_inst = arg_value.Inst();
                    if (std::ranges::find(visited, arg_inst) == visited.end()) {
                        visited.push_back(arg_inst);
                        queue.push(arg_inst);
                    }
                }
            }
        }
    }

    for (auto* inst : all_readconsts) {
        if (pass_info.DeduplicateInstruction(inst) != inst) continue;
        IR::Inst* base = inst->Arg(0).Inst();
        if (auto* sub = base->Arg(0).TryInst();
            sub && sub->GetOpcode() == IR::Opcode::ReadFirstLane) {
            continue;
        }
        if (!PortableIsReadConstSource(base->Arg(0)) ||
            !PortableIsReadConstSource(base->Arg(1))) {
            continue;
        }
        IR::Inst* ptr_lo = pass_info.DeduplicateInstruction(base->Arg(0).Inst());
        auto& user_list = pass_info.pointer_uses[ptr_lo];
        user_list[inst->Arg(1)] = inst;
        if (ptr_lo->GetOpcode() == IR::Opcode::GetUserData) {
            IR::ScalarReg ud_reg = ptr_lo->Arg(0).ScalarReg();
            pass_info.srt_roots[ud_reg] = ptr_lo;
        }
    }

    if (!pass_info.srt_roots.empty()) {
        PortableSrtProgram prog;
        pass_info.dst_off_dw = NUM_USER_DATA_REGS;
        for (const auto& [sgpr_base, root] : pass_info.srt_roots) {
            PortableVisitPointer(IR::Value(static_cast<u32>(sgpr_base)), root, pass_info, prog,
                                 true);
        }
        PortableSrtBlobHeader hdr{
            .magic = kPortableSrtMagic,
            .version = kPortableSrtVersion,
            .walk_count = static_cast<u32>(prog.walk_ops.size()),
            .expr_count = static_cast<u32>(prog.expr_ops.size()),
        };
        const size_t walk_bytes = prog.walk_ops.size() * sizeof(WalkOp);
        const size_t expr_bytes = prog.expr_ops.size() * sizeof(ExprOp);
        const size_t total_bytes = sizeof(hdr) + walk_bytes + expr_bytes;
        std::vector<u8> packed(total_bytes);
        std::memcpy(packed.data(), &hdr, sizeof(hdr));
        if (walk_bytes) std::memcpy(packed.data() + sizeof(hdr), prog.walk_ops.data(), walk_bytes);
        if (expr_bytes) {
            std::memcpy(packed.data() + sizeof(hdr) + walk_bytes, prog.expr_ops.data(), expr_bytes);
        }
        PFN_SrtWalker blob_walker = StorePortableSrtBlob(packed.data(), packed.size());
        if (blob_walker) {
            program.info.srt_info.walker_func = blob_walker;
            program.info.srt_info.walker_func_size = total_bytes;
            program.info.srt_info.flattened_bufsize_dw = pass_info.dst_off_dw;
            static std::atomic<int> s_logged{0};
            if (s_logged.fetch_add(1) < 16) {
                LOG_INFO(Render,
                         "Portable ARM64 SRT blob pgm_hash={:#018x} sw_stage={} "
                         "roots={} ops={} bytes={} flatbuf_dw={}",
                         program.info.pgm_hash, static_cast<unsigned>(program.info.sw_stage),
                         pass_info.srt_roots.size(), prog.walk_ops.size(), total_bytes,
                         pass_info.dst_off_dw);
            }
        }
    }

    for (IR::Inst* readconst : all_readconsts) {
        auto* original = pass_info.DeduplicateInstruction(readconst);
        const u16 off = PortableGetFlatbufOffset(original);
        if (off != 0) {
            PortableSetFlatbufOffset(readconst, off);
        }
    }

    program.info.RefreshFlatBuf();
}

} // namespace Optimization

} // namespace Shader

#endif
