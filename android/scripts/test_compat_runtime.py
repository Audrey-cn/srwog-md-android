"""Exercise the actual baseline sequences on an emulated Cortex-A53 CPU."""
import random
from pathlib import Path
import sys
import tempfile
import unicorn as uc
from unicorn import arm64_const as arm
import build_compat_runtime as compat


def check(ops):
    rng = random.Random(2157)
    count = 0
    for word, code in ops.items():
        vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        vm.ctl_set_cpu_model(arm.UC_CPU_ARM64_A53)
        vm.mem_map(0x1000, 0x7000)
        vm.mem_write(0x1000, code)
        for i in range(128):
            flags = i % 16
            vm.reg_write(arm.UC_ARM64_REG_NZCV, flags << 28)
            vm.reg_write(arm.UC_ARM64_REG_SP, 0x7000)
            regs = [rng.getrandbits(64) for _ in range(31)] + [0]
            regs[3] = [0,127,128,255,256,32767,32768,65535,65536][i%9] if i < 90 else regs[3]
            reg = (word >> 5) & 31
            if word == 0xd500401f:
                flags ^= 2
            elif word == 0xd500405f:
                flags = (4 if flags & 5 else 0) | (2 if flags & 3 == 2 else 0)
            elif word & 0xffe07c10 == 0xba000400:
                n = (word >> 15) & 63
                bits = (regs[reg] >> n) | (regs[reg] << (64-n))
                flags = (flags & ~(word & 15)) | (bits & word & 15)
            elif word & 0xffffbc1f == 0x3a00080d:
                width = 16 if word & 0x4000 else 8
                n = (regs[reg] >> (width-1)) & 1
                z = not (regs[reg] & ((1<<width)-1))
                flags = (n<<3) | (z<<2) | (flags & 2) | (n ^ ((regs[reg] >> width) & 1))
            else:
                assert reg < 31
                regs[reg] = 0x4000
                addr = 0x4000 + (((word >> 12) + 256) % 512 - 256)
                width = 1 << (word >> 30)
                value = rng.randbytes(width)
                vm.mem_write(addr, value)
            def rid(r):
                return getattr(arm,'UC_ARM64_REG_X%d' % r)
            for r in range(31):
                vm.reg_write(rid(r), regs[r])
            vm.emu_start(0x1000, 0x1000 + len(code), count=32)
            if word & 0x3f800c00 == 0x19000000:
                if word & 0x400000:
                    regs[word & 31] = int.from_bytes(value, 'little')
                else:
                    assert vm.mem_read(addr,width) == regs[word & 31].to_bytes(8,'little')[:width]
            assert vm.reg_read(arm.UC_ARM64_REG_SP) == 0x7000
            assert vm.reg_read(arm.UC_ARM64_REG_NZCV) >> 28 == flags, hex(word)
            assert all(vm.reg_read(rid(r)) == regs[r] for r in range(31)), hex(word)
            count += 1
    print(count, 'compatibility instruction cases passed')


def check_alignment(image):
    # Actual guest sequences. Trace the branch because some emulators accept
    # unaligned ordered instructions even on the Cortex-A53 model.
    cases = [
        # Ordered PC, width, data register, load, sign-extension target bits
        (0x6fa8a8, 2, 17, False, 0),
        (0x20b015c, 4, 17, False, 0),  # V2157A: object + 1
        (0x6e4334, 8, 17, False, 0),
        (0x6ede24, 2, 17, True, 0),
        (0x6e5f50, 4, 17, True, 0),
        (0x6e6930, 8, 17, True, 0),
        (0x6ee0e8, 2, 21, True, 32),
        (0x6e70ac, 4, 20, True, 64),
    ]
    for pc, width, reg, load, extend in cases:
        start = pc - (36 if pc == 0x20b015c else 28)
        end = pc + (8 if extend else 4)
        vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        vm.ctl_set_cpu_model(arm.UC_CPU_ARM64_A53)
        vm.mem_map(start & ~4095, 8192)
        vm.mem_write(start, image[start:end])
        vm.mem_map(0x10000, 4096)
        visited = []
        vm.hook_add(uc.UC_HOOK_CODE, lambda vm, addr, size, user: visited.append(addr))
        data = getattr(arm, f'UC_ARM64_REG_X{reg}')
        for offset in range(16):
            visited.clear()
            buf = bytearray(range(0x80, 0xa0))
            vm.mem_write(0x10000, bytes(buf))
            vm.reg_write(arm.UC_ARM64_REG_X28, 0x10000)
            vm.reg_write(arm.UC_ARM64_REG_X24, offset)
            vm.reg_write(arm.UC_ARM64_REG_X16, offset)
            vm.reg_write(arm.UC_ARM64_REG_NZCV, offset << 28)
            value = 0x123456789abcdef0
            vm.reg_write(data, value)
            vm.emu_start(start, end, count=12)
            pos = offset + (pc == 0x20b015c)
            aligned = pos % width == 0
            assert vm.reg_read(arm.UC_ARM64_REG_PC) == end
            assert (pc in visited) == aligned, (hex(pc), pos)
            assert (pc-16 in visited) == (pc-12 in visited) == (not aligned)
            assert vm.reg_read(arm.UC_ARM64_REG_NZCV) == offset << 28
            if load:
                value = int.from_bytes(buf[pos:pos+width], 'little', signed=bool(extend))
                if extend:
                    value &= (1 << extend) - 1
            else:
                buf[pos:pos+width] = value.to_bytes(8, 'little')[:width]
            assert vm.reg_read(data) == value
            assert vm.mem_read(0x10000, len(buf)) == buf
    print(len(cases) * 16, 'alignment and memory ordering cases passed')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as td:
        output = Path(td) / 'libmain_compat.so'
        check(compat.build(Path(sys.argv[1]), output, Path(sys.argv[2])))
        check_alignment(output.read_bytes())
