"""Run diagnostic switches in fresh processes; no game data or live session needed."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--exe", type=Path, action="append", required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
output = root / "out/tools"
output.mkdir(parents=True, exist_ok=True)
cases = ((None, "off", True), ("0", "off", True), ("false", "off", True),
         ("10", "off", True), ("1", "on", True), ("1", "on-quiet", False))
count = 0
with tempfile.TemporaryDirectory(prefix="diagnostics-", dir=output) as temporary:
    work = Path(temporary).resolve()
    assert work.is_relative_to(output.resolve())
    for executable in args.exe:
        for index, (value, mode, traces) in enumerate(cases):
            folder = work / executable.stem / (str(index) + "-Unicode-\u6e2c\u8a66-\u00e9")
            env = dict(os.environ)
            env.pop("C2_DIAGNOSTICS", None)
            if value is not None:
                env["C2_DIAGNOSTICS"] = value
            env["XEX_CAPTURE_DIR"] = str(folder / "diagnostics")
            for name in ("XEX_TRACE_FRAME_PACING", "XEX_TRACE_AUDIO_GRAPH", "XEX_TRACE_AUDIO_GLITCH"):
                env[name] = "1" if traces else "0"
            result = subprocess.run([str(executable.resolve()), mode, str(folder)], env=env,
                                    capture_output=True, timeout=15)
            print(f"{executable.name}: master={value!r} traces={traces} exit={result.returncode}", flush=True)
            print(result.stdout.decode("utf-8", errors="replace"), end="")
            print(result.stderr.decode("utf-8", errors="replace"), end="")
            if result.returncode:
                raise SystemExit(result.returncode)
            count += 1
print(f"PASS: {count} fresh-process diagnostic cases; Unicode paths, exact opt-in and secondary switches")
