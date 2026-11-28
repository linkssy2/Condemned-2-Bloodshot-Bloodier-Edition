"""Build actual Linux ELF fixtures against production preparation/dispatch. No game assets or packages are changed."""
from pathlib import Path
import os
import resource
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = ROOT / "evidence/linux-native-114"
assert sys.platform.startswith("linux")
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
CXX = os.environ.get("CXX", "clang++-22")
LINKER = os.environ.get("LD", "ld.lld-22")

def run(command, **kwargs):
    print("RUN", repr([str(x) for x in command]), flush=True)
    return subprocess.run([str(x) for x in command], check=True, **kwargs)

def verify(folder):
    include = folder / "include"; include.mkdir()
    (include / "image_symbols.h").write_text('#define IMAGE_XEX "default.xex"\n')
    flags = [CXX, "-std=c++20", "-O1", "-march=x86-64-v2", "-DPPC_DYNAMIC_CODE", "-I", ROOT / "sdk/runtime", "-I", ROOT / ".deps/tomlplusplus/include", "-I", include]
    test = folder / "test-game-code"
    run(flags + [ROOT / "tools/test_linux_game_code.cpp", ROOT / "sdk/runtime/cpu/dispatch.cpp", ROOT / "sdk/runtime/app/game_files.cpp",
                 ROOT / "sdk/runtime/kernel/crypto.cpp", ROOT / "sdk/runtime/kernel/disc.cpp", "-lcrypto", "-ldl", "-lm", "-pthread", "-rdynamic", "-o", test])
    native = folder / "native game"; (native / "compiler/config").mkdir(parents=True)
    compiler = native / "compiler"
    shutil.copy2(test, native / "Host")
    shutil.copytree(ROOT / "sdk/runtime/cpu", compiler / "include/cpu")
    shutil.copytree(ROOT / "sdk/runtime/cpu/freestanding", compiler / "include/freestanding")
    for name, executable in (("clang++", CXX), ("ld.lld", LINKER)):
        (compiler / name).symlink_to(Path(shutil.which(executable)).resolve())
    (compiler / "config/game.toml").write_text('[xex]\nlibrary="Host.dll"\npartitions=1\n')
    (compiler / "xdk").mkdir()
    (compiler / "ppc_recomp_shared.h").write_text('#include "cpu/ppc_ops.h"\n')
    guest = '#include "ppc_recomp_shared.h"\nPPC_FUNC(__imp__sub_00001000) { ctx.r[3] += 1; }\nPPC_WEAK_FUNC(sub_00001000, __imp__sub_00001000)\nPPC_FUNC(__imp__sub_00001004) { ctx.r[3] += 2; }\nPPC_WEAK_FUNC(sub_00001004, __imp__sub_00001004)\n'
    mapping = '''#include "ppc_recomp_shared.h"
PPC_EXTERN_FUNC(sub_00001000); PPC_EXTERN_FUNC(sub_00001004);
PPC_FUNC(__imp__sub_00001000); PPC_FUNC(__imp__sub_00001004);
const uint32_t PPCCodeBase=0x1000, PPCCodeEnd=0x1008, PPCEntryPoint=0x1000;
const PPCFuncMapping PPCFuncMappings[]={{0x1000,sub_00001000},{0x1004,sub_00001004},{0,nullptr}};
const PPCImport PPCImports[]={{nullptr,0}};
PPCFunc* const PPCBodies[]={__imp__sub_00001000,__imp__sub_00001004};
const uint8_t PPCExactCallees[]={BAD_EXACT,1};
'''
    (compiler / "ppc_recomp.0.cpp").write_text(guest)
    (compiler / "ppc_func_mapping.cpp").write_text('#define BAD_EXACT 0\n' + mapping)
    translator = folder / "translator.cpp"
    translator.write_text('''#include <filesystem>
int main(int argc,char** argv){if(argc!=6)return 2;namespace fs=std::filesystem;
auto source=fs::path(argv[0]).parent_path();auto target=fs::path(argv[3]);
for(auto name:{"ppc_recomp_shared.h","ppc_recomp.0.cpp","ppc_func_mapping.cpp"})
fs::copy_file(source/name,target/name,fs::copy_options::overwrite_existing);return 0;}
''')
    run([CXX, "-std=c++20", translator, "-o", compiler / "xex_recomp"])
    missing = folder / "missing.cpp"; missing.write_text('extern "C" int unrelated() { return 0; }\n')
    run([CXX, "-shared", "-fPIC", missing, "-o", native / "missing-table.so"])
    run([test, native, "positive"])
    (compiler / "ppc_func_mapping.cpp").write_text('#define BAD_EXACT 1\n' + mapping)
    run([CXX, "-std=c++20", "-shared", "-fPIC", "-DPPC_GAME_CODE", "-I", compiler / "include", "-I", compiler,
         compiler / "ppc_recomp.0.cpp", compiler / "ppc_func_mapping.cpp", "-o", native / "bad-exact.so"])
    unexpected = subprocess.run([test, native, "exact-override"])
    assert unexpected.returncode == -6, unexpected.returncode
    print("Unexpected exact-callee override rejected with SIGABRT, as required.")
    parser = folder / "test-installed"
    run([CXX, "-std=c++20", ROOT / "tools/test_installed_game.cpp", "-lcrypto", "-o", parser])
    run([parser, folder / "installed-fixture"])

if "--worker" not in sys.argv:
    with (EVIDENCE / "native-game-code-tests.log").open("w") as log:
        result = subprocess.run([sys.executable, __file__, "--worker"], stdout=log, stderr=subprocess.STDOUT)
    (EVIDENCE / "native-game-code-tests.exit").write_text(str(result.returncode) + "\n")
    raise SystemExit(result.returncode)
with tempfile.TemporaryDirectory(prefix="c2-native-code-") as temporary:
    verify(Path(temporary))
