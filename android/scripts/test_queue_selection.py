"""Execute the released ARM64 queue-family selection loop with recorded Vulkan flags."""
from pathlib import Path
import struct
import sys
import unicorn as uc
from unicorn import arm64_const as arm

def select(image, flags):
    machine = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
    machine.mem_map(0x558000, 0x2000)
    machine.mem_write(0x558000, image[0x558000:0x55a000])
    machine.mem_map(0x10000,0x5000)
    machine.reg_write(arm.UC_ARM64_REG_X20,0x10000)
    machine.reg_write(arm.UC_ARM64_REG_SP,0x11000)
    machine.mem_write(0x114b8,struct.pack("<I",len(flags)))
    machine.mem_write(0x11088,struct.pack('<QQ',0x13000,0x13000+24*len(flags)))
    for i,flag in enumerate(flags):
        machine.mem_write(0x13000+24*i,struct.pack('<II',flag,1))
    def stop(vm, addr, size, data):
        if addr in (0x558f84,0x559acc,0x558dac,0x558e44):
            vm.emu_stop()
    machine.hook_add(uc.UC_HOOK_CODE,stop)
    machine.emu_start(0x558cb0,0,count=500)
    pc=machine.reg_read(arm.UC_ARM64_REG_PC)
    if pc in (0x559acc,0x558dac,0x558e44):
        return None
    assert pc==0x558f84, hex(pc)
    return (machine.reg_read(arm.UC_ARM64_REG_W10), machine.reg_read(arm.UC_ARM64_REG_W19))

if __name__=='__main__':
    for path in sys.argv[1:]:
        data=Path(path).read_bytes()
        for flags, expected in [([7],(0,0)),([6,7],(1,1)),([15],(0,0)),([7,8],(0,1)),([8,7],(1,0)),([6],None),([],None)]:
            result=select(data,flags)
            print(flags, result)
            assert result==expected
