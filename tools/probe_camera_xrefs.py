"""Bounded, read-only lis/D-form references in the exact loaded TU image."""
import sys
from xdk_probe import Image

image = Image('evidence/updated-image.bin')
targets = {int(value, 0) for value in sys.argv[1:]}
for start in image.starts:
    end = start + image.functions[start]
    for address in range(start, end, 4):
        word = image.word(address)
        if word >> 26 != 15 or (word >> 16) & 31:
            continue
        register = (word >> 21) & 31
        high = (word & 65535) << 16
        for consumer in range(address + 4, min(address + 68, end), 4):
            current = image.word(consumer)
            opcode = current >> 26
            if opcode in (14, 32, 36, 48, 50) and (current >> 16) & 31 == register:
                low = current & 65535
                target = (high + (low if low < 32768 else low - 65536)) & 0xffffffff
                if target in targets:
                    print(f'{target:08X} function={start:08X} lis={address:08X} consumer={consumer:08X} word={current:08X}')
