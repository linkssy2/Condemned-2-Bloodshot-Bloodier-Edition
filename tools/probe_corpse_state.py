"""Bounded read-only snapshot of this workspace's native corpse physics state."""
import ctypes
import json
import struct
import sys
from datetime import datetime, timezone
from ctypes import wintypes
from pathlib import Path

pid = int(sys.argv[1])
base = int(sys.argv[2], 0)
api = ctypes.WinDLL('kernel32', use_last_error=True)
api.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
api.OpenProcess.restype = wintypes.HANDLE
api.CloseHandle.argtypes = [wintypes.HANDLE]
api.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
api.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
class MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_void_p), ('AllocationBase', ctypes.c_void_p),
                ('AllocationProtect', wintypes.DWORD), ('PartitionId', wintypes.WORD),
                ('RegionSize', ctypes.c_size_t), ('State', wintypes.DWORD),
                ('Protect', wintypes.DWORD), ('Type', wintypes.DWORD)]
api.VirtualQueryEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.POINTER(MBI), ctypes.c_size_t]
api.VirtualQueryEx.restype = ctypes.c_size_t
handle = api.OpenProcess(0x410, False, pid)
if not handle:
    raise ctypes.WinError(ctypes.get_last_error())
try:
    name = ctypes.create_unicode_buffer(32768)
    size = wintypes.DWORD(len(name))
    if not api.QueryFullProcessImageNameW(handle, 0, name, ctypes.byref(size)):
        raise ctypes.WinError(ctypes.get_last_error())
    expected = Path(__file__).resolve().parents[1] / 'out/build/release/Condemned2.exe'
    if Path(name.value).resolve() != expected:
        raise RuntimeError('PID is not this workspace game')
    def read(addr, count):
        if not 0x10000 <= addr <= 0x100000000-count:
            raise ValueError(f'Invalid guest range {addr:X}/{count}')
        buf = ctypes.create_string_buffer(count)
        got = ctypes.c_size_t()
        if not api.ReadProcessMemory(handle, base+addr, buf, count, ctypes.byref(got)) or got.value != count:
            raise OSError(f'Read failed {addr:X}/{count}')
        return buf.raw
    def u32(a): return struct.unpack('>I', read(a, 4))[0]
    def f32(a): return struct.unpack('>f', read(a, 4))[0]
    def u8(a): return read(a, 1)[0]
    def u16(a): return struct.unpack('>H', read(a,2))[0]
    def vec(a, count=3): return list(struct.unpack('>'+'f'*count, read(a, 4*count)))
    if read(0x82000000, 2) != b'MZ': raise RuntimeError('Guest base mismatch')
    manager = u32(0x829343AC)
    player = next((p for p in (u32(manager+i) for i in range(604,620,4)) if p), 0)
    bsp = u32(0x8292787C)
    world = u32(u32(bsp+452)+32)
    camera = u32(player+208)
    client = u32(0x82932814)
    result = dict(captured_utc=datetime.now(timezone.utc).isoformat(), pid=pid, guest_base=hex(base), player=hex(player), world=hex(world),
                  camera=hex(camera), camera_object=hex(u32(camera+188)),
                  transform_function=hex(u32(u32(client)+84)), characters=[])
    result['camera_transform'] = vec(u32(camera+188)+20,8)
    result['player_context'] = {'game_state':u32(0x82936328),'loading':u8(0x829363E4),
        'state320':u32(player+320),'flag371':u8(player+371),'flag552':u8(player+552),
        'special376':u32(player+376),'tutorialF70':hex(u32(player+0xF70)),
        'camera_owner':hex(u32(camera+4)),'camera_mode604':u32(camera+604)}
    for label, global_at, offsets in [('common',0x829644FC,[0x10,0x14,0x28]),('model',0x829644F0,[0xF4,0xF8,0xFC])]:
        interface=u32(global_at);table=u32(interface)
        result[label]={'object':hex(interface),'vtable':hex(table),'functions':{hex(off):hex(u32(table+off)) for off in offsets}}
    scanned = 0
    cursor = 0x40000000
    limit = 0x48000000 # Only the bounded game heap containing observed title objects.
    addresses = []
    while cursor < limit:
        info = MBI()
        if not api.VirtualQueryEx(handle, base+cursor, ctypes.byref(info), ctypes.sizeof(info)): break
        end = min(limit, info.BaseAddress-base+info.RegionSize)
        if end <= cursor: raise RuntimeError('Invalid memory-region result')
        if info.State == 0x1000 and not info.Protect & 0x101:
            for at in range(cursor, end, 0x100000):
                data = read(at, min(0x100000, end-at))
                scanned += len(data)
                pos = data.find(bytes.fromhex('82014E34'))
                while pos >= 0:
                    if (at+pos)%4 == 0: addresses.append(at+pos)
                    pos = data.find(bytes.fromhex('82014E34'), pos+4)
        cursor = end
    result['scanned_bytes'] = scanned
    for fx in addresses[:256]:
        row = dict(fx=hex(fx))
        try:
            obj = u32(fx+36)
            row.update(client=hex(u32(fx+4)), object=hex(obj), remove=u8(fx+40),
                       player=u8(fx+69), dead=u8(fx+70), localplayer=hex(u32(fx+176)))
            if obj:
                row['object_position']=vec(obj+20)
                row['network_id']=hex(u16(obj+18))
                row['held_limb_helper']=hex(u32(fx+3912))
                proxy = u32(fx+2856)
                row['hitbox_owner'] = hex(u32(fx+2872))
                row['hitbox_offset'] = vec(fx+2844+32)
                row['hitbox'] = hex(proxy)
                if proxy:
                    row['hitbox_type'] = u8(proxy+16)
                    row['hitbox_position'] = vec(proxy+20)
            if not obj or row['remove'] or row['player'] or row['dead'] != 1 or u32(fx+176):
                result['characters'].append(row); continue
            row.update(object_type=u8(obj+16), physics_instance=hex(u32(obj+308)))
            row['object_words_0_20']=[hex(u32(obj+i)) for i in range(0,20,4)]
            row['flags2']=hex(u16(obj+68))
            row['flags3']=hex(u16(obj+70))
            row['physics_active']=u8(obj+328)
            row['physics_weightset']=hex(u32(obj+332))
            model = u32(obj+236)
            row['model_resource'] = hex(model)
            node_table = u32(model+28)
            row['node_table'] = hex(node_table)
            row['bounds_node'] = u16(model+86)
            row['bounds_center'] = vec(obj+348)
            row['root_sync_byte342'] = u8(obj+342)
            row['owner'] = hex(u32(obj+52))
            if u32(obj+52):
                row['owner_vtable'] = hex(u32(u32(obj+52)))
            if node_table:
                row['root_body_index'] = u8(node_table+1)
                row['root_node'] = u8(node_table+2)
            count = u32(model+8)
            server_manager = u32(0x8292BB70)
            entries, entries_end = u32(server_manager+1784), u32(server_manager+1788)
            entry = entries+u16(obj+18)*8
            if entries <= entry and entry+8 <= entries_end and u32(entry) == 1:
                other = u32(entry+4)
                pair = dict(object=hex(other), vtable=hex(u32(other)), network_id=hex(u16(other+18)),
                            position=vec(other+20), owner=hex(u32(other+52)),
                            flags2=hex(u16(other+68)), flags3=hex(u16(other+70)),
                            model=hex(u32(other+236)), physics_instance=hex(u32(other+308)),
                            physics_active=u8(other+328), weightset=hex(u32(other+332)), bodies=[])
                row['server_counterpart'] = pair
                server_owner = u32(other+52)
                pair['owner_vtable'] = hex(u32(server_owner))
                pair['owner_callbacks'] = {hex(off): hex(u32(u32(server_owner)+off)) for off in (4,16,40)}
                pair['physics_interface_vtable'] = hex(u32(0x828E42C0))
                server_global = u32(0x82930764)
                pair['server_global'] = hex(server_global)
                pair['server_global_vtable'] = hex(u32(server_global))
                pair['server_global_slot40'] = hex(u32(u32(server_global)+40))
                other_model = u32(other+236)
                other_count = u32(other_model+8)
                pair['body_count'] = other_count
                if other_count <= 128:
                    for i in range(other_count):
                        body = u32(u32(other+312)+i*4)
                        if not body: continue
                        raw = u32(body+16)
                        pair['bodies'].append(dict(index=i, native_index=u16(body+2), shape=hex(u32(body+4)), body=hex(body), owner=hex(u32(body+8)),
                            raw=hex(raw), world=hex(u32(raw+8)), motion_type=u8(raw+0xD8), position_m=vec(raw+0x110)))
            row.update(body_count=count, bodies=[])
            if count > 128: result['characters'].append(row); continue
            body_array = u32(obj+312)
            for i in range(count):
                body = u32(body_array+i*4)
                if not body: continue
                raw = u32(body+16)
                bodyrow = dict(index=i, native_index=u16(body+2), shape=hex(u32(body+4)), body=hex(body), owner=hex(u32(body+8)), refs=u32(body+12),
                               pinned=bool(u8(body+1)&16), raw=hex(raw))
                if raw:
                    bodyrow.update(world=hex(u32(raw+8)), motion_type=u8(raw+0xD8),
                                   inverse_mass=f32(raw+0x19C), position_m=vec(raw+0x110), rotation=vec(raw+0x150,4))
                    island=u32(raw+0xB8)
                    bodyrow['island']=hex(island)
                    if island:
                        bodyrow['island_active_bits']=(u8(island+0x28)>>4)&3
                        bodyrow['island_flags_27_28']=read(island+0x27,2).hex()
                    bodyrow['linear_velocity_m_s']=vec(raw+0x1A0)
                    bodyrow['angular_velocity_rad_s']=vec(raw+0x1B0)
                    saved=u32(raw+0x1E8)
                    bodyrow['saved_motion']=hex(saved)
                    if saved:
                        bodyrow['saved_motion_words']=[hex(u32(saved+x)) for x in range(0,16,4)]
                        bodyrow['saved_motion_type']=u8(saved+8)
                        bodyrow['saved_inverse_mass']=f32(saved+0xCC)
                row['bodies'].append(bodyrow)
        except (OSError, ValueError) as error:
            row['error'] = str(error)
        result['characters'].append(row)
    print(json.dumps(result, indent=2))
finally:
    api.CloseHandle(handle)
