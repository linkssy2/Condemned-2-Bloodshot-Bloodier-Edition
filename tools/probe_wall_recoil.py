"""Read-only exact local recoil eligibility snapshot; no scan or guest calls."""
import ctypes, json, struct, sys
from ctypes import wintypes
from pathlib import Path
from datetime import datetime, timezone

pid=int(sys.argv[1]); output=Path(sys.argv[2]); api=ctypes.WinDLL('kernel32',use_last_error=True)
api.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD];api.OpenProcess.restype=wintypes.HANDLE
api.CloseHandle.argtypes=[wintypes.HANDLE]
api.QueryFullProcessImageNameW.argtypes=[wintypes.HANDLE,wintypes.DWORD,wintypes.LPWSTR,ctypes.POINTER(wintypes.DWORD)]
api.ReadProcessMemory.argtypes=[wintypes.HANDLE,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)]
h=api.OpenProcess(0x410,False,pid)
if not h:raise ctypes.WinError(ctypes.get_last_error())
try:
    name=ctypes.create_unicode_buffer(32768);size=wintypes.DWORD(len(name))
    if not api.QueryFullProcessImageNameW(h,0,name,ctypes.byref(size)):raise ctypes.WinError(ctypes.get_last_error())
    if Path(name.value).resolve()!=Path(__file__).resolve().parents[1]/'out/build/release/Condemned2.exe':raise ValueError('Wrong workspace executable')
    total=0
    def read(a,n):
        global total
        if not 0x10000<=a<=0xFFFFFFFF-n:raise ValueError('Invalid guest pointer')
        b=ctypes.create_string_buffer(n);got=ctypes.c_size_t()
        if not api.ReadProcessMemory(h,0x100000000+a,b,n,ctypes.byref(got)) or got.value!=n:raise ValueError(f'Unreadable {a:08X}')
        total+=n;return b.raw
    def u32(a):return struct.unpack('>I',read(a,4))[0]
    def u8(a):return read(a,1)[0]
    manager=u32(0x829343AC);player=next(p for p in [u32(manager+i) for i in range(604,620,4)] if p)
    body=u32(player+216);camera=u32(player+208);inv=u32(player+200);inp=u32(player+260);recoil=u32(player+268);weapon=u32(inv+472)
    result={'utc':datetime.now(timezone.utc).isoformat(),'pid':pid,'image':name.value,'player':hex(player),'body':hex(body),
      'game':u32(0x82936328),'loading':u8(0x829363E4),'player_state':u32(player+320),'special':u32(player+376),
      'tutorial':hex(u32(player+0xF70)),'suppressed':[u8(player+371),u8(player+552)],'camera_mode':u32(camera+604),
      'input_owner':hex(u32(inp+4)),'input_enabled':u8(inp+60),'body_owner':hex(u32(body+4)),'body_model':hex(u32(body+320)),
      'inventory_index':hex(u32(inv+464)),'weapon':hex(weapon),'weapon_owner':hex(u32(weapon+20)),
      'weapon_inventory':hex(u32(weapon+24)),'weapon_record':hex(u32(weapon+524)),'weapon_property':u32(weapon+580),
      'recoil':hex(recoil),'recoil_vtable':hex(u32(recoil)),'recoil_owner':hex(u32(recoil+4)),
      'recoil_model':hex(u32(recoil+40)),'recoil_tree':hex(u32(recoil+44)),'recoil_timer':u8(recoil+137),'contexts':[]}
    for offset in (296,304,300):
        c=u32(body+offset);row={'offset':offset,'address':hex(c)}
        if c:
            row.update(model=hex(u32(c+12)),state=u32(c+632),tracker=u8(c+836),disabled=u8(c+989),
              cached_group9=u32(c+344+76),cached_group13=u32(c+344+108))
        result['contexts'].append(row)
    interface=u32(0x829644F0);vt=u32(interface)
    result['model_interface']={'object':hex(interface),'vtable':hex(vt),'get_current_anim':hex(u32(vt+172))}
    result['read_bytes']=total;output.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
finally:api.CloseHandle(h)
