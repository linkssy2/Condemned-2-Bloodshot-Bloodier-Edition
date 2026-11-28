"""Read only the running title's client interface and its bounded vtable."""
import ctypes
import json
import struct
import sys
from ctypes import wintypes
from pathlib import Path

pid = int(sys.argv[1])
guest_base = int(sys.argv[2], 0)
kind = sys.argv[3] if len(sys.argv) > 3 else "client"
global_pointer = {"client": 0x82932814, "renderer": 0x82927860}[kind]
api = ctypes.WinDLL("kernel32", use_last_error=True)
api.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
api.OpenProcess.restype = wintypes.HANDLE
api.CloseHandle.argtypes = [wintypes.HANDLE]
api.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
api.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
handle = api.OpenProcess(0x410, False, pid)
if not handle:
    raise ctypes.WinError(ctypes.get_last_error())
try:
    name = ctypes.create_unicode_buffer(32768)
    size = wintypes.DWORD(len(name))
    if not api.QueryFullProcessImageNameW(handle, 0, name, ctypes.byref(size)):
        raise ctypes.WinError(ctypes.get_last_error())
    expected = Path(__file__).resolve().parents[1] / "out/build/release/Condemned2.exe"
    if Path(name.value).resolve() != expected:
        raise RuntimeError("Process is not this workspace's game")

    def read(address, count):
        if not 0x10000 <= address <= 0x100000000 - count:
            raise ValueError("Invalid guest address")
        buffer = ctypes.create_string_buffer(count)
        received = ctypes.c_size_t()
        if not api.ReadProcessMemory(handle, guest_base + address, buffer, count, ctypes.byref(received)) or received.value != count:
            raise ctypes.WinError(ctypes.get_last_error())
        return buffer.raw

    def u32(address):
        return struct.unpack(">I", read(address, 4))[0]

    if read(0x82000000, 2) != b"MZ":
        raise RuntimeError("Guest image base does not match")
    client = u32(global_pointer)
    vtable = u32(client)
    print(json.dumps({"pid": pid, "guest_base": hex(guest_base), kind: hex(client),
                      "vtable": hex(vtable), "slots": {str(offset): hex(u32(vtable + offset))
                      for offset in range(0, 516, 4)}}, indent=2))
finally:
    api.CloseHandle(handle)
