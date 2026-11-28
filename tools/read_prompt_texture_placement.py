"""Read-only evidence: exact GFx bitmap placement and original TEX provenance."""
import hashlib
import importlib.util
import json
import pathlib
import struct
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path('evidence/prompt-textures')
out.mkdir(exist_ok=True)
names = {'xbox_' + key + '_btn.tex' for key in ('a', 'b', 'x', 'y')}
names |= {'xbox_' + side + 'trigger' + suffix + '.tex'
          for side in ('l', 'r') for suffix in ('', '_trigger_up', '_trigger_down')}
b = (root / 'common.bndl').read_bytes()
head = struct.unpack_from('>6I', b)
p = 24 + head[2]
entries = []
for i in range(head[5]):
    nameoff, size = struct.unpack_from('>2I', b, p)
    p += 8
    name = b[24 + nameoff:b.index(0, 24 + nameoff)].decode()
    filename = pathlib.PureWindowsPath(name).name.lower()
    assert p + size <= len(b)
    if filename in names:
        data = b[p:p + size]
        (out / filename).write_bytes(data)
        entries.append({'name': name, 'offset': p, 'size': size, 'sha256': hashlib.sha256(data).hexdigest()})
    p += size
assert p == len(b)
assert len(entries) == len(names)
(out / 'source.json').write_text(json.dumps({
    'bundle': str(root / 'common.bndl'), 'sha256': hashlib.sha256(b).hexdigest(), 'entries': entries}, indent=2))
spec = importlib.util.spec_from_file_location('geo', 'evidence/prompt-combat-geometry.py')
geo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(geo)
result = {}
for name, ids in [('ui_prompts.gfx', [27, 33, 35, 48]),
                  ('player_hud.gfx', [525, 526, 528, 532, 533, 535]),
                  ('player_evidence.gfx', [24, 140]),
                  ('player_tutorialscreen.gfx', [104])]:
    g = geo.Movie(root / name)
    external, rows = {}, []
    for row in g.sprites['root']:
        if row['tag'] != 1001:
            continue
        q = int(row['offset'], 16) + 2
        if g.u16(q - 2) & 63 == 63:
            q += 4
        external[g.u16(q)] = {'offset': row['offset'], 'name': g.b[q + 9:q + 9 + g.b[q + 8]].decode()}
    for cid in ids:
        shape = g.shapes[cid]
        q = int(shape['offset'], 16)
        tag = g.u16(q) >> 6
        q += 6 if g.u16(q) & 63 == 63 else 2
        bits = g.bits(q + 2)
        n = bits.n(5)
        [bits.s(n) for _ in range(4)]
        q = bits.end()
        if tag == 83:
            bits = g.bits(q)
            n = bits.n(5)
            [bits.s(n) for _ in range(4)]
            q = bits.end() + 1
        count = g.b[q]
        q += 1
        fills = []
        for k in range(count):
            kind = g.b[q]
            q += 1
            assert kind in range(64, 68), kind
            bitmap = g.u16(q)
            matrix, q = g.matrix(q + 2)
            if bitmap != 65535:
                fills.append({'bitmap': bitmap, 'matrix': matrix, 'external': external[bitmap]})
        rows.append({'shape': cid, **shape, 'fills': fills})
    result[name] = {'sha256': hashlib.sha256(g.b).hexdigest(), 'shapes': rows}
pathlib.Path('evidence/prompt-texture-placement.json').write_text(json.dumps(result, indent=2))
print('Saved exact texture-to-shape associations and source hashes')
