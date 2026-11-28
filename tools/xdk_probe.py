"""Read-only exact-image probes; never treats cross-build matches as layouts."""
import argparse
import bisect
import json
import re
import struct
from pathlib import Path


class Image:
    def __init__(self, path):
        raw = Path(path).read_bytes()
        self.base, self.entry = struct.unpack_from('<II', raw)
        self.data = raw[8:]
        assert self.data[:2] == b'MZ'
        nt = struct.unpack_from('<I', self.data, 0x3c)[0]
        assert self.data[nt:nt+4] == b'PE\0\0'
        optional = nt + 24
        pdata, size = struct.unpack_from('<II', self.data, optional + 96 + 24)
        self.functions = {}
        for off in range(pdata, pdata + size, 8):
            addr, bits = struct.unpack_from('>II', self.data, off)
            words = (bits >> 8) & 0x3fffff
            if words and self.base <= addr < self.base + len(self.data):
                assert addr + words * 4 <= self.base + len(self.data)
                self.functions[addr] = words * 4
        self.starts = sorted(self.functions)

    def word(self, addr):
        return struct.unpack_from('>I', self.data, addr-self.base)[0]

    def containing(self, addr):
        idx = bisect.bisect_right(self.starts, addr)-1
        if idx >= 0:
            start = self.starts[idx]
            if addr < start + self.functions[start]:
                return start
        return None

    def refs(self, target):
        for start in self.starts:
            for addr in range(start, start+self.functions[start], 4):
                word = self.word(addr)
                if word >> 26 == 18:
                    disp = word & 0x3fffffc
                    if disp & 0x2000000:
                        disp -= 0x4000000
                    dest = ((0 if word & 2 else addr) + disp) & 0xffffffff
                    if dest == target:
                        yield start, addr

    def imports(self, path):
        raw = Path(path).read_bytes()
        assert raw[:4] == b'XEX2'
        be = lambda off: struct.unpack_from('>I', raw, off)[0]
        headers = dict(struct.unpack_from('>II', raw, 24+i*8)
                       for i in range(be(20)))
        at = headers[0x103ff]
        names_size, count = be(at+4), be(at+8)
        names = [n.decode('ascii') for n in raw[at+12:at+12+names_size].split(b'\0') if n]
        off = at + 12 + names_size
        for _ in range(count):
            name, records = struct.unpack_from('>HH', raw, off+0x24)
            for i in range(records):
                addr = be(off+0x28+i*4)
                value = self.word(addr)
                if value >> 24 == 1:
                    yield names[name], value & 0xffff, addr
            off += be(off)


def assembly(generated, wanted):
    for file in Path(generated).glob('ppc_recomp.*.cpp'):
        active = False
        for line in file.open(encoding='utf-8'):
            match = re.match(r'PPC_FUNC\(__imp__sub_([0-9A-F]+)\)', line)
            if match:
                active = int(match[1], 16) in wanted
                if active:
                    print(f'\n{file.name}: {line.strip()}')
            if active and re.match(r'\s*// [0-9A-F]{8} ', line):
                print(line.strip()[3:])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--image', default='evidence/disc-image.bin')
    p.add_argument('--generated', default='generated/game')
    p.add_argument('--refs', type=lambda n: int(n, 0), nargs='*', default=[])
    p.add_argument('--asm', type=lambda n: int(n, 0), nargs='*', default=[])
    p.add_argument('--strings', nargs='*', default=[])
    p.add_argument('--xex', default='assets/default.xex')
    p.add_argument('--kernel', type=lambda n: int(n, 0), nargs='*', default=[])
    a = p.parse_args()
    img = Image(a.image)
    print(f'base={img.base:08X} entry={img.entry:08X} pdata_functions={len(img.functions)}')
    for target in a.refs:
        print(f'\nrefs to {target:08X}')
        for start, addr in img.refs(target):
            print(f'  {addr:08X} in {start:08X}')
    for lib, ordinal, target in img.imports(a.xex):
        if lib == 'xboxkrnl.exe' and ordinal in a.kernel:
            print(f'\n{lib} ordinal {ordinal:03X} thunk {target:08X}')
            for start, addr in img.refs(target):
                print(f'  {addr:08X} in {start:08X}')
    for pattern in a.strings:
        for match in re.finditer(rb'[ -~]{4,}', img.data):
            value = match[0].decode('ascii')
            if re.search(pattern, value, re.IGNORECASE):
                print(f'{img.base+match.start():08X}: {value}')
    assembly(a.generated, set(a.asm))


if __name__ == '__main__':
    main()
