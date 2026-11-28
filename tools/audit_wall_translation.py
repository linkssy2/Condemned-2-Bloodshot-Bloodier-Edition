"""Read-only scalar collision translation audit against the supplied TU words."""
import json
import re
from pathlib import Path
from xdk_probe import Image

ROOT = Path(__file__).resolve().parents[1]
image = Image(ROOT / 'evidence/updated-image.bin')
source = (ROOT / 'generated/game/ppc_recomp.5.cpp').read_text()
functions = [0x821B9360, 0x821B92A0, 0x821B99F8]
report = []

def compact(s):
    return re.sub(r'\s+', '', s)

for start in functions:
    begin = source.index(f'PPC_FUNC(__imp__sub_{start:08X}) {{')
    end = source.index('\n}\n', begin)
    body = source[begin:end]
    entries = list(re.finditer(r'\s*// ([0-9A-F]{8}) ([^\n]+)\n', body))
    actual_addresses = [int(m[1], 16) for m in entries]
    # Leaf functions without a .pdata record still have a contiguous supplied
    # instruction range; only this generated body, not an invented unwind size,
    # defines the audit's bounded extent.
    expected_addresses = list(range(start, actual_addresses[-1] + 4, 4))
    assert actual_addresses == expected_addresses, hex(start)
    checked = []
    for i, match in enumerate(entries):
        address = int(match[1], 16)
        word = image.word(address)
        opcode = word >> 26
        if opcode not in (59, 63):
            continue
        rt, ra, rb, rc = ((word >> shift) & 31 for shift in (21, 16, 11, 6))
        xo, xo10 = (word >> 1) & 31, (word >> 1) & 1023
        a, b, c = f'f{ra}', f'f{rb}', f'f{rc}'
        single = opcode == 59
        expression = None
        if opcode == 63 and xo10 in (0, 32):
            expected = f'cr{(word >> 23) & 7} = ppc_cmpf({a}, {b});'
        else:
            if xo == 18:
                expression = f'{a} / {b}'
            elif xo == 20:
                expression = f'{a} - {b}'
            elif xo == 21:
                expression = f'{a} + {b}'
            elif xo == 22:
                expression = f'__builtin_sqrt({b})'
            elif xo == 25:
                expression = f'{a} * {c}'
            elif xo == 29:
                expression = f'{"ppc_fmadds" if single else "__builtin_fma"}({a}, {c}, {b})'
                single = False  # The helper itself rounds single FMA once.
            elif opcode == 63 and xo10 == 40:
                expression = f'-{b}'
            elif opcode == 63 and xo10 == 72:
                expression = b
            else:
                raise AssertionError(f'unreviewed FP operation {address:08X}/{word:08X}')
            if single:
                expression = f'ppc_single({expression})'
            expected = f'f{rt} = {expression};'
        following = body[match.end():entries[i+1].start() if i+1 < len(entries) else len(body)]
        assert compact(expected) in compact(following), (hex(address), expected, following)
        checked.append({'address': f'{address:08X}', 'word': f'{word:08X}', 'expression': expected})
    report.append({'function': f'{start:08X}', 'native_instructions': len(entries),
                   'exact_address_sequence': True, 'checked_fp_expressions': len(checked),
                   'expressions': checked})

result = {'status': 'PASS', 'scope': 'Exact FP register/operation/rounding expressions in three native collision functions; not a full PPC or BSP audit.',
          'functions': report, 'total_fp_expressions': sum(r['checked_fp_expressions'] for r in report)}
out = ROOT / 'evidence/physics-review/wall-generated-math-audit.json'
out.write_text(json.dumps(result, indent=2) + '\n')
print(f"PASS: {result['total_fp_expressions']} raw-TU scalar FP expressions; "
      f"{sum(r['native_instructions'] for r in report)} exact instruction addresses in {len(report)} functions")
