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


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as td:
        check(compat.build(Path(sys.argv[1]), Path(td)/'libmain_compat.so', Path(sys.argv[2])))
