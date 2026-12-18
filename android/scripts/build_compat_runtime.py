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
            del words
    if counts != {k:v[2] for k,v in OPS.items()}:
        raise ValueError(counts)
    ops = assemble(templates, tools)
    extra = bytearray()
    for pos, pc, word in sites:
        struct.pack_into('<I', image, pos, branch(base + len(extra) - pc))
        extra.extend(ops[word])
        extra.extend(struct.pack('<I', branch(pc + 4 - (base + len(extra)))))
    image.extend(bytes(-len(image) % 16384))
    struct.pack_into('<II6Q', image, ph, 1, 5, len(image), base, base, len(extra), len(extra), 16384)
    image.extend(extra)
    output.write_bytes(image)
    print(counts, 'templates', len(templates), 'bytes', len(extra))
    return ops


if __name__ == '__main__':
    import sys
    build(*map(Path, sys.argv[1:]))
