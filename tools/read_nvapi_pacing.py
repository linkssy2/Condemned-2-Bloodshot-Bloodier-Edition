"""Read only NVIDIA pacing settings for one executable; never resolve a writer API.

ABI and IDs: official NVIDIA/nvapi headers in evidence/nvapi-primary.
The transient DRS session loads settings, queries them, then closes without saving.
"""
import ctypes as C
import datetime
import hashlib
import json
import pathlib
import re
import sys

U32, Handle = C.c_uint32, C.c_void_p
Unicode = C.c_wchar * 2048

class Value(C.Union):
    _pack_ = 4
    _fields_ = [('dword', U32), ('storage', C.c_ubyte * 4100)]

class Setting(C.Structure):
    _pack_ = 4
    _fields_ = [('version', U32), ('name', Unicode), ('id', U32), ('type', U32),
                ('location', U32), ('predefined', U32), ('predefined_valid', U32),
                ('default', Value), ('current', Value)]

class Application(C.Structure):
    _fields_ = [('version', U32), ('predefined', U32), ('name', Unicode),
                ('friendly', Unicode), ('launcher', Unicode), ('file_in_folder', Unicode),
                ('flags', U32), ('command_line', Unicode)]

class Profile(C.Structure):
    _fields_ = [('version', U32), ('name', Unicode), ('gpu_support', U32),
                ('predefined', U32), ('applications', U32), ('settings', U32)]

assert C.sizeof(C.c_wchar) == 2 and C.sizeof(Handle) == 8, 'Requires Windows x64'
assert C.sizeof(Setting) == 12320 and Setting.current.offset == 8220
assert C.sizeof(Application) == 20492 and C.sizeof(Profile) == 4116

root = pathlib.Path(__file__).resolve().parent.parent
headers = root / 'evidence/nvapi-primary'
interface = (headers / 'nvapi_interface.h').read_text()
settings_header = (headers / 'NvApiDriverSettings.h').read_text()
ids = {name: int(value, 16) for name, value in re.findall(r'\{\s*"(NvAPI_[^"]+)"\s*,\s*(0x[0-9a-fA-F]+)', interface)}
setting_ids = {name: int(value, 16) for name, value in re.findall(r'\b(\w+_ID)\s*=\s*(0x[0-9a-fA-F]+)', settings_header)}
allowed = {'NvAPI_Initialize', 'NvAPI_Unload', 'NvAPI_GetErrorMessage', 'NvAPI_SYS_GetDriverAndBranchVersion',
           'NvAPI_DRS_CreateSession', 'NvAPI_DRS_DestroySession', 'NvAPI_DRS_LoadSettings',
           'NvAPI_DRS_GetBaseProfile', 'NvAPI_DRS_GetCurrentGlobalProfile',
           'NvAPI_DRS_FindApplicationByName', 'NvAPI_DRS_GetSetting', 'NvAPI_DRS_GetProfileInfo'}
library = C.WinDLL('C:/Windows/System32/nvapi64.dll')
query = library.nvapi_QueryInterface
query.restype, query.argtypes = Handle, [U32]
called = []
def api(name, *arguments):
    assert name in allowed, 'Only read-only/session-lifetime APIs allowed'
    address = query(ids[name])
    if not address: raise RuntimeError(f'{name}: unavailable')
    called.append(name)
    return C.CFUNCTYPE(C.c_int, *arguments)(address)

error_fn = api('NvAPI_GetErrorMessage', C.c_int, C.c_char_p)
def status(code):
    buf = C.create_string_buffer(64)
    error_fn(code, buf)
    return {'code': code, 'message': buf.value.decode('ascii', 'replace')}
def require(code, operation):
    if code: raise RuntimeError(f'{operation}: {status(code)}')

target = pathlib.Path(sys.argv[1]).resolve(strict=True)
report = {'utc': datetime.datetime.now(datetime.timezone.utc).isoformat(), 'target': str(target),
          'read_only': True, 'header_sha256': {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in headers.glob('*.h')}}
require(api('NvAPI_Initialize')(), 'Initialize')
session = Handle()
try:
    version, branch = U32(), C.create_string_buffer(64)
    code = api('NvAPI_SYS_GetDriverAndBranchVersion', C.POINTER(U32), C.c_char_p)(C.byref(version), branch)
    report['driver'] = {'status': status(code), 'version': version.value, 'branch': branch.value.decode()}
    require(api('NvAPI_DRS_CreateSession', C.POINTER(Handle))(C.byref(session)), 'CreateSession')
    require(api('NvAPI_DRS_LoadSettings', Handle)(session), 'LoadSettings')
    get_info = api('NvAPI_DRS_GetProfileInfo', Handle, Handle, C.POINTER(Profile))
    get_setting = api('NvAPI_DRS_GetSetting', Handle, Handle, U32, C.POINTER(Setting))
    def profile_info(handle):
        info = Profile(); info.version = C.sizeof(info) | (1 << 16)
        require(get_info(session, handle, C.byref(info)), 'GetProfileInfo')
        result = {'name': info.name, 'predefined': info.predefined, 'settings': {}}
        for name in ['FRL_FPS_ID', 'APPIDLE_DYNAMIC_FRL_FPS_ID', 'VSYNCMODE_ID', 'VSYNCTEARCONTROL_ID',
                     'VRR_MODE_ID', 'VSYNCVRRCONTROL_ID', 'REFRESH_RATE_OVERRIDE_ID', 'PREFERRED_PSTATE_ID']:
            setting = Setting(); setting.version = C.sizeof(setting) | (1 << 16)
            code = get_setting(session, handle, setting_ids[name], C.byref(setting))
            row = {'id': f'{setting_ids[name]:08X}', 'status': status(code)}
            if code == 0:
                row.update(name=setting.name, type=setting.type, location=setting.location,
                           current_predefined=setting.predefined, predefined_valid=setting.predefined_valid)
                if setting.type == 0:
                    row.update(current=setting.current.dword, current_hex=f'{setting.current.dword:08X}',
                               default=setting.default.dword, default_hex=f'{setting.default.dword:08X}')
            result['settings'][name] = row
        return result
    report['profiles'] = {}
    for name in ['NvAPI_DRS_GetBaseProfile', 'NvAPI_DRS_GetCurrentGlobalProfile']:
        profile = Handle()
        code = api(name, Handle, C.POINTER(Handle))(session, C.byref(profile))
        report['profiles'][name] = profile_info(profile) if code == 0 else {'status': status(code)}
    profile = Handle(); app = Application(); app.version = C.sizeof(app) | (4 << 16)
    code = api('NvAPI_DRS_FindApplicationByName', Handle, C.c_wchar_p, C.POINTER(Handle), C.POINTER(Application))(
        session, str(target), C.byref(profile), C.byref(app))
    report['application_lookup'] = {'status': status(code)}
    if code == 0:
        report['application_lookup'].update(name=app.name, predefined=app.predefined)
        report['profiles']['application'] = profile_info(profile)
finally:
    if session:
        report['destroy_session'] = status(api('NvAPI_DRS_DestroySession', Handle)(session))
    # Error-message function pointers must not be called after the API unloads.
    report['unload_code'] = api('NvAPI_Unload')()
    report['resolved_apis'] = called
print(json.dumps(report, indent=2))
