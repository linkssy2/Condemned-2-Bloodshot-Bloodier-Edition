"""Compile bounded production stamp/selection functions against isolated filesystem fixtures."""
import pathlib,subprocess,uuid
root=pathlib.Path(__file__).resolve().parents[1]
out=root/'evidence/windows-launcher-113';out.mkdir(exist_ok=True)
code=(root/'sdk/runtime/app/game_code.cpp').read_text()
files=(root/'sdk/runtime/app/game_files.cpp').read_text()
def extract(text,start,end):return text[text.index(start):text.index(end,text.index(start))]
functions=extract(files,'std::string Sha1(','\nbool FindGame(')
functions+=extract(code,'bool StampFor(','\n// build.bat')
functions+=extract(code,'bool Current(','\n// an image\'s xex')
functions+=extract(code,'bool StaleTargets(','\n// a source to compile')
(out/'game_code_stamp_functions.inc').write_text(functions)
# Both real entry paths must gate preparation on the shared result.
assert 'const bool verified = StaleTargets(game, images, stale);' in code
assert 'bool built = verified && (stale.empty() || BuildWithWindow(stale));' in code
assert 'else if (!StaleTargets(game, images, stale)) built = false;' in code
fixture=out/('game-code-stamp-fixture-'+uuid.uuid4().hex)
subprocess.run(['cmd','/c','tools\\verify_game_code_stamp.cmd',str(fixture.relative_to(root))],cwd=root,check=True)
