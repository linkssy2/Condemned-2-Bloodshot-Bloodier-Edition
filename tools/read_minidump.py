"""Read module/exception/context/memory evidence from a local Windows minidump."""
import argparse
import struct
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument('dump')
p.add_argument('--memory', action='append', default=[], help='host hex address:size')
a = p.parse_args()
b = Path(a.dump).read_bytes()
assert b[:4] == b'MDMP'
u32 = lambda o: struct.unpack_from('<I', b, o)[0]
u64 = lambda o: struct.unpack_from('<Q', b, o)[0]
streams = {}
for i in range(u32(8)):
    kind, size, rva = struct.unpack_from('<III', b, u32(12) + i * 12)
    streams[kind] = (rva, size)
modules = []
if 4 in streams:
    at, _ = streams[4]
    for i in range(u32(at)):
        off = at + 4 + i * 108
        name_at = u32(off + 20)
        name = b[name_at+4:name_at+4+u32(name_at)].decode('utf-16-le')
        modules.append((u64(off), u32(off+8), name))
if 6 in streams:
    at, _ = streams[6]
    pc = u64(at + 24)
    print(f'exception={u32(at+8):08X} thread={u32(at)} pc={pc:016X}')
    for base, size, name in modules:
        if base <= pc < base + size or 'Condemned' in name:
            print(f'module base={base:016X} size={size:X} pc-rva={pc-base:X} {name}')
    context = u32(at + 164)
    for i, name in enumerate(('rax','rcx','rdx','rbx','rsp','rbp','rsi','rdi','r8','r9','r10','r11','r12','r13','r14','r15','rip')):
        print(f'{name}={u64(context+120+i*8):016X}')
ranges = []
if 5 in streams:
    at, _ = streams[5]
    for i in range(u32(at)):
        start, size, off = struct.unpack_from('<QII', b, at+4+i*16)
        ranges.append((start, size, off))
if 9 in streams:
    at, _ = streams[9]
    off = u64(at+8)
    for i in range(u64(at)):
        start, size = struct.unpack_from('<QQ', b, at+16+i*16)
        ranges.append((start, size, off))
        off += size
for spec in a.memory:
    address, length = (int(n, 16) for n in spec.split(':'))
    for start, size, off in ranges:
        if start <= address and address+length <= start+size:
            data = b[off+address-start:off+address-start+length]
            for i in range(0, len(data), 16):
                part = data[i:i+16]
                print(f'{address+i:016X} {part.hex(" "):47}  '+''.join(chr(x) if 32<=x<127 else '.' for x in part))
            break
    else:
        print(f'{address:016X}: not captured ({length:X} bytes)')
