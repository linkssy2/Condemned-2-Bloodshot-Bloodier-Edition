"""Extract the exact Windows compiler process owner and run an isolated real-child fixture."""
import argparse
from pathlib import Path
import subprocess
import uuid

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', type=Path, default=root / 'evidence/windows-prepare-135')
args = parser.parse_args()
output = args.output.resolve()
if output == root or not output.is_relative_to(root):
    raise RuntimeError('Fixture output must stay in this workspace.')
output.mkdir(parents=True, exist_ok=True)
source = (root / 'sdk/runtime/app/game_code.cpp').read_text(encoding='utf-8')
start = source.index('class Processes {')
end = source.index('\n// xex_recomp writes', start)
(output / 'game_code_processes.inc').write_text(source[start:end], encoding='utf-8')
fixture = output / ('process-fixture-' + uuid.uuid4().hex)
result = subprocess.run(['cmd', '/c', 'tools\\verify_game_code_processes.cmd',
                         str(output), str(fixture)], cwd=root)
raise SystemExit(result.returncode)
