"""Build a separate baseline ARM64 runtime from the audited local legacy AOT build.

The original is unchanged. Requires numpy, pyelftools and the Android NDK.
This is strictly a build-time step. No executable code is fetched or rewritten
on an Android device. Reject any other input, including new link layouts.
"""
import hashlib
import struct
import subprocess
import tempfile
from pathlib import Path
import numpy as np
from elftools.elf.elffile import ELFFile

SOURCE = '89743a81b47cc72759d41726edb2a194865acd1c063ce6d4b93060f70a1bd4f0'
OPS = {
    'acquire': (0x3ffffc00, 0x38bfc000, 396571),
    'offset': (0x3f800c00, 0x19000000, 75),
    'axflag': (0xffffffff, 0xd500405f, 3971),
    'cfinv': (0xffffffff, 0xd500401f, 20009),
    'setf': (0xffffbc1f, 0x3a00080d, 820),
    'rmif': (0xffe07c10, 0xba000400, 14956),
}


def body(kind, word):
    if kind == 'offset':
        # Unscaled LDUR/STUR with full fences. Preserve base, width and displacement.
        mem = '.inst ' + hex(word ^ 0x21000000)
        return [mem, 'dmb ish'] if word & 0x400000 else ['dmb ish', mem]
    reg = (word >> 5) & 31
    if kind == 'cfinv':
        ops = ['eor x16,x16,#0x20000000']
    elif kind == 'axflag':
        # N=V=0, Z=old Z | old V, C=old C & !old V.
        ops = ['cset w17,vs', 'bic x16,x16,x17,lsl #29',
               'orr x16,x16,x17,lsl #30', 'and x16,x16,#0x60000000']
    elif kind == 'rmif':
        if reg in (16, 17):
            raise ValueError('Unexpected scratch register')
        src = 'xzr' if reg == 31 else 'x%d' % reg
        ops = ['ror x17,%s,#%d' % (src, (word >> 15) & 63)]
        for bit in range(4):
            if word & (1 << bit):
                ops += ['ubfx x17,x17,#%d,#1' % bit, 'bfi x16,x17,#%d,#1' % (28 + bit),
                        'ror x17,%s,#%d' % (src, (word >> 15) & 63)]
        ops.pop()
    elif kind == 'setf' and reg == 3:
        width = 16 if word & 0x4000 else 8
        ops = ['and x16,x16,#0x20000000', 'lsl w17,w3,#%d' % (32-width),
               'cbnz w17,1f', 'orr x16,x16,#0x40000000',
               '1: ubfx x17,x3,#%d,#1' % (width-1), 'bfi x16,x17,#31,#1',
               'eor x17,x17,x3,lsr #%d' % width, 'bfi x16,x17,#28,#1']
    else:
        raise ValueError(kind)
    return ['stp x16,x17,[sp,#-16]!', 'mrs x16,nzcv'] + ops + [
        'msr nzcv,x16', 'ldp x16,x17,[sp],#16']


def assemble(templates, tools):
    with tempfile.TemporaryDirectory() as td:
        out = Path(td) / 'ops.o'
        src = '.text\n' + ''.join('op_%x:\n%s\n' % (k, '\n'.join(v)) for k,v in templates.items())
        subprocess.run([tools/'aarch64-linux-android26-clang', '-x', 'assembler', '-c',
                        '-march=armv8-a', '-o', out, '-'], input=src.encode(), check=True)
        with out.open('rb') as file:
            elf = ELFFile(file)
            data = elf.get_section_by_name('.text').data()
            positions = sorted((s['st_value'], int(s.name[3:], 16))
                               for s in elf.get_section_by_name('.symtab').iter_symbols()
                               if s.name.startswith('op_'))
            return {word: data[start:end] for (start, word), end in
                    zip(positions, [p[0] for p in positions[1:]] + [len(data)])}


def branch(delta):
    if delta % 4 or not -(1<<27) <= delta < (1<<27):
        raise ValueError('Unreachable branch')
    return 0x14000000 | ((delta >> 2) & 0x3ffffff)


def link_renderer_checks(image, extra, base, tools):
    """Link only the audited ARM64 runtime's Vulkan startup adapters."""
    source = Path(__file__).resolve().parents[1] / 'native/vulkan_startup_guard.c'
    sites = {
        0x555d34: ('guard_renderer', ''),
        0x5573fc: ('guard_features', 'mov x2, x25'),
        0x558cac: ('guard_queues', 'mov x3, x8'),
        0x51c380: ('guard_requirements', 'mov x3, x9; mov x4, x19'),
        0x537254: ('guard_fault_pipeline', 'mov x6, x8'),
        0x51d65c: ('guard_arena', ''),
        0x51dfd4: ('guard_arena', ''),
        0x51dfec: ('guard_resident', ''),
        0x4f93a4: ('guard_dma', ''),
        0x51cac8: ('guard_release', 'mov x1, x19'),
        0x5598dc: ('guard_device', 'mov x4, x28'),
        0x5615ec: ('guard_resolve', 'mov x2, x8'),
        0x56182c: ('guard_resolve_create', 'mov x2, x8; mov x3, x19'),
        0x52ff98: ('guard_semaphore', 'mov x4, x25'),
    }
    # All addresses and dispatch offsets belong to the SHA-256 pinned input.
    imports = {'SDL_GetAndroidJNIEnv': 0x32d1ac0, 'SDL_GetAndroidActivity': 0x32d1af0,
               'memset': 0x32d0950, 'memcpy': 0x32d06f0, 'vsnprintf': 0x32d0730, '_exit': 0x32d0720}
    imports.update(renderer_create=0x557190, sparse_get=0x51e25c, sparse_resident=0x51ea68,
                   sparse_dma=0x51ff70, sync_range=0x51f948, semaphore_release=0x530724,
                   cache_alloc=0x32d1010, cache_free=0x32d0fd0, buffer_init=0x528aa4,
                   buffer_release=0x527950, stage_get=0x54744c, stage_flush=0x529614,
                   buffer_copy=0x53b720)
    direct = {0x555d34:'renderer_create',0x51d65c:'sparse_get',0x51dfd4:'sparse_get',
              0x51dfec:'sparse_resident',0x4f93a4:'sparse_dma',0x51cac8:'semaphore_release'}
    # Exhausted sparse-family search. w10 is the valid graphics family. Request
    # it once, and use the dense buffer path instead of submitting sparse binds.
    if struct.unpack_from('<II', image, 0x558f68) != (0xeb09013f,0x54005b00):
        raise ValueError('Unexpected sparse queue search')
    struct.pack_into('<II',image,0x558f68,0x2a0a03f3,branch(0x558f84-0x558f6c))
    # vkSetDebugUtilsObjectNameEXT is optional. Skip the label entirely when
    # it is absent, as on the Android 14 SwiftShader loader.
    # Each type-specialized label helper has its own epilogue. Validate both
    # the optional dispatch slot and its success branch before linking.
    labels = (0x528c84, 0x534684, 0x534e98, 0x539a54, 0x53a268, 0x546628,
              0x54e014, 0x5ee1cc, 0x6140c0)
    for pc in labels:
        if struct.unpack_from('<4I', image, pc-8) != (0xf945dd08, 0xa9048be9, 0xd63f0100, 0x34003040):
            raise ValueError(f'Unexpected debug label call at {pc:#x}')
        imports[f'label_end_{pc:x}'] = pc + 4 + 0x608
    start = base + len(extra)
    with tempfile.TemporaryDirectory() as td:
        path = Path(td)
        cc = tools/'aarch64-linux-android26-clang'
        asm = '.text\n' + ''.join(f'.global enter_{fn}\nenter_{fn}:\n{args}\nb {fn}\n'
                                    for fn, args in dict(sites.values()).items())
        for pc in labels:
            asm += (f'.global optional_{pc:x}\noptional_{pc:x}:\n'
                    f'cbz x8, 1f\nbr x8\n1: b label_end_{pc:x}\n')
        subprocess.run([cc, '-c', '-x','assembler','-', '-o',path/'abi.o'], input=asm.encode(), check=True)
        subprocess.run([cc,'-march=armv8-a','-O2','-ffreestanding','-fno-builtin','-fno-stack-protector',
                        '-fno-unwind-tables','-fvisibility=hidden','-Wall','-Wextra','-Werror',
                        '-c', source, '-o',path/'guard.o'],check=True)
        script = ''.join(f'{name} = {addr:#x};\n' for name,addr in imports.items())
        script += f'SECTIONS {{ . = {start:#x}; .guard : {{ *(.text*) *(.rodata*) }} }}'
        (path/'guard.ld').write_text(script)
        subprocess.run([tools/'ld.lld', '-T',path/'guard.ld', '-e', 'enter_guard_device',
                        path/'abi.o',path/'guard.o','-o',path/'guard.elf'],check=True)
        with (path/'guard.elf').open('rb') as file:
            elf = ELFFile(file)
            code = elf.get_section_by_name('.guard')
            if any(s.name != '.guard' and s['sh_flags'] & 2 and s['sh_size'] for s in elf.iter_sections()):
                raise ValueError('Unexpected loadable data in guard')
            extra.extend(bytes(code['sh_addr'] - start))
            extra.extend(code.data())
            symbols = elf.get_section_by_name('.symtab')
            for pc in labels:
                label = symbols.get_symbol_by_name(f'optional_{pc:x}')[0]['st_value']
                struct.pack_into('<I', image, pc, 0x80000000 | branch(label-pc))
            for pc, (fn, _) in sites.items():
                expected = 0x80000000 | branch(imports[direct[pc]] - pc) if pc in direct else 0xd63f0100
                if fn == 'guard_features':
                    expected = 0xd63f0120  # blr x9
                if struct.unpack_from('<I', image, pc)[0] != expected:
                    raise ValueError('Unexpected Vulkan dispatch site')
                target = symbols.get_symbol_by_name('enter_' + fn)[0]['st_value']
                struct.pack_into('<I', image, pc, 0x80000000 | branch(target - pc))


def align_ordered_accesses(words):
    """Use natural alignment for the legacy lifter's ordered guest accesses."""
    # Run after LDAPR -> LDAR. Leave byte accesses and the 540 naturally
    # aligned, PC-relative releases of the split-lock word alone.
    counts = {}
    for load, opcode in ((False, 0x089ffc00), (True, 0x08dffc00)):
        for log in (1, 2, 3):
            ids = np.flatnonzero((words & 0xfffffc00) == opcode | (log << 30))
            if not load and log == 2:
                locks = ids[words[ids] == 0x889fffdf]  # stlr wzr, [x30]
                if (len(locks) != 540 or not np.all(words[locks-1] == 0x911303de)
                        or not np.all((words[locks-2] & 0x9f00001f) == 0x9000001e)):
                    raise ValueError('Unexpected split-lock release')
                ids = ids[words[ids] != 0x889fffdf]
            counts[load, log] = len(ids)
            scratch = (words[ids] >> 5) & 31
            addr = (words[ids-1] >> 16) & 31
            data = words[ids] & 31
            mask = (1 << log) - 1
            # Validate the complete guard and both paths before editing.
            plain = words[ids - (4 if load else 3)]
            expected = (log << 30) | 0x38206b80 | (addr << 16) | data
            if load:
                expected |= 0x400000
                signed = words[ids-2] == 0x14000004
                expected[signed] ^= 0xc00000
                if log == 1:
                    # LDRSH to a W or X register.
                    expected[signed] |= plain[signed] & 0x400000
            else:
                signed = False
            valid = (
                (addr != scratch) & (scratch < 8) & (addr != 31) &
                (words[ids-7] == (0x91000000 | (mask << 10) | (addr << 5) | scratch)) &
                (words[ids-6] == (0xca000000 | (addr << 16) | (scratch << 5) | scratch)) &
                (words[ids-5] == (0x36200080 | scratch)) &
                (words[ids-(3 if load else 4)] == (0xd50339bf if load else 0xd5033bbf)) &
                (plain == expected) &
                (words[ids-2] == (0x14000003 + signed)) &
                (words[ids-1] == (0x8b000380 | (addr << 16) | scratch)))
            if not np.all(valid):
                raise ValueError(f'Unexpected ordered access at guest word {ids[~valid][0]}')
            # AND (not ANDS) and CBZ preserve guest flags. Keep all offsets
            # fixed, including the fenced plain access and sign extension.
            words[ids-7] = 0x92400000 | ((log-1) << 10) | (addr << 5) | scratch
            words[ids-6] = 0xd503201f  # nop
            words[ids-5] = 0xb4000080 | scratch  # cbz xScratch, .+16
    if counts != {(False, 1): 6995, (False, 2): 66455, (False, 3): 84143,
                  (True, 1): 13489, (True, 2): 92512, (True, 3): 188800}:
        raise ValueError(counts)
    print('Natural alignment guards:', sum(counts.values()))


def build(source, output, tools):
    image = bytearray(source.read_bytes())
    if hashlib.sha256(image).hexdigest() != SOURCE:
        raise ValueError('Unknown runtime. Re-audit code ranges and opcodes before porting.')
    templates, sites = {}, []
    with source.open('rb') as f:
        elf = ELFFile(f)
        # The last header indexes only the Android ident and build ID notes.
        # Keep the note sections for tools and use that slot for a final RX LOAD.
        if elf.get_segment(8)['p_type'] != 'PT_NOTE':
            raise ValueError('Unexpected program headers')
        ph = elf['e_phoff'] + 8 * elf['e_phentsize']
        base = max(s['p_vaddr'] + s['p_memsz'] for s in elf.iter_segments())
        base = (base + 16383) & ~16383
        counts = {k:0 for k in OPS}
        for name in ('.text', '.recomp_guest'):
            s = elf.get_section_by_name(name)
            words = np.frombuffer(image, '<u4', s['sh_size']//4, s['sh_offset'])
            for kind, (mask, val, _) in OPS.items():
                ids = np.flatnonzero((words & mask) == val)
                counts[kind] += len(ids)
                if kind == 'acquire':
                    # LDAR is stronger than LDAPR; no ordering is lost.
                    words[ids] = (words[ids] & 0xc00003ff) | 0x08dffc00
                    continue
                for i in ids.tolist():
                    word = int(words[i])
                    if word not in templates:
                        templates[word] = body(kind, word)
                    sites.append((s['sh_offset'] + i*4, s['sh_addr'] + i*4, word))
            if name == '.recomp_guest':
                align_ordered_accesses(words)
            del words
    if counts != {k:v[2] for k,v in OPS.items()}:
        raise ValueError(counts)
    ops = assemble(templates, tools)
    extra = bytearray()
    for pos, pc, word in sites:
        struct.pack_into('<I', image, pos, branch(base + len(extra) - pc))
        extra.extend(ops[word])
        extra.extend(struct.pack('<I', branch(pc + 4 - (base + len(extra)))))
    link_renderer_checks(image, extra, base, tools)
    image.extend(bytes(-len(image) % 16384))
    struct.pack_into('<II6Q', image, ph, 1, 5, len(image), base, base, len(extra), len(extra), 16384)
    image.extend(extra)
    output.write_bytes(image)
    print(counts, 'templates', len(templates), 'bytes', len(extra))
    return ops


if __name__ == '__main__':
    import sys
    build(*map(Path, sys.argv[1:]))
