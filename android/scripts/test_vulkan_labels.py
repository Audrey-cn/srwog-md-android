"""Exercise the packed optional object-name calls without a GPU or a game.
Supply the baseline and rebuilt compatibility libraries in that order.
"""
from pathlib import Path
import sys

from elftools.elf.elffile import ELFFile
import unicorn as uc
from unicorn import arm64_const as arm


SITES = (0x528c84, 0x534684, 0x534e98, 0x539a54, 0x53a268,
         0x546628, 0x54e014, 0x5ee1cc, 0x6140c0)


def execute(path, patched):
    with path.open('rb') as stream:
        elf = ELFFile(stream)
        code = elf.get_segment(8)
        start, extra = code['p_vaddr'], code.data()
    image = path.read_bytes()
    vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
    vm.mem_map(start, (len(extra) + 4095) & -4096)
    vm.mem_write(start, extra)
    vm.mem_map(0x520000, 0x100000)
    vm.mem_write(0x520000, image[0x520000:0x620000])
    # Use a distinct marker for an available driver function. Stop at entry,
    # before any driver code executes. Also catch a branch to a NULL pointer.
    marker = 0x10000
    vm.mem_map(marker, 4096)
    for pc in SITES:
        for function in (0, marker):
            end = marker if function else pc + 4 + 0x608
            vm.reg_write(arm.UC_ARM64_REG_X8, function)
            vm.reg_write(arm.UC_ARM64_REG_X0, 42)
            vm.reg_write(arm.UC_ARM64_REG_X1, 84)
            try:
                vm.emu_start(pc, end, count=5)
            except uc.UcError as error:
                assert error.errno == uc.UC_ERR_FETCH_UNMAPPED
            result = vm.reg_read(arm.UC_ARM64_REG_PC)
            expected = end if patched or function or pc == 0x528c84 else 0
            assert result == expected, (hex(pc), hex(result), hex(expected))
            assert vm.reg_read(arm.UC_ARM64_REG_X0) == 42
            assert vm.reg_read(arm.UC_ARM64_REG_X1) == 84
            if function:
                assert vm.reg_read(arm.UC_ARM64_REG_X30) == pc + 4
        print(hex(pc), 'optional' if expected and (patched or pc == 0x528c84) else 'baseline: null dispatch')


if __name__ == '__main__':
    execute(Path(sys.argv[1]), False)
    execute(Path(sys.argv[2]), True)
