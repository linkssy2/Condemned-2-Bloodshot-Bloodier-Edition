"""Build the optional, deterministic Russian ZIP and pin its two generated layers."""
import argparse
import json
from pathlib import Path
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "launcher"))
import russian_pack as pack
from ru_font import generate


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--text", type=Path, default=ROOT / "localization/ru/text.json")
    parser.add_argument("--output", type=Path, default=ROOT / "out/preview")
    parser.add_argument("--layer", type=Path, required=True)
    parser.add_argument("--decoder", type=Path, required=True)
    parser.add_argument("--moves", type=Path, required=True)
    parser.add_argument("--font", type=Path, required=True)
    args = parser.parse_args()
    path = args.output / pack.NAME
    path.parent.mkdir(parents=True, exist_ok=True)
    files = {"text.json": args.text, "ui.json": ROOT / "localization/ru/ui.json",
             "ru_glyphs.bin": Path(__file__).with_name("ru_glyphs.bin"),
             "Roboto-Medium.ttf": args.font, "Roboto-LICENSE.txt": Path(__file__).with_name("Roboto-LICENSE.txt"),
             "README.txt": ROOT / "localization/ru/README.txt"}
    with zipfile.ZipFile(path, "w") as out:
        for name, source in files.items():
            data = source.read_bytes()
            if name.endswith(".json"):
                data = json.dumps(json.loads(data), ensure_ascii=False, separators=(",", ":")).encode()
            out.writestr(zipfile.ZipInfo(name), data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    manifest = dict(size=path.stat().st_size, sha256=pack.digest(path.read_bytes()))
    for target, moves in (("linux", None), ("windows", args.moves.read_bytes())):
        outputs, size, ui = pack.render(path, generate, args.layer, args.decoder, moves, lambda: None)
        manifest[target] = dict(virtual=size, files={k: pack.digest(v) for k, v in outputs.items()})
    (ROOT / "launcher/russian_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(path, manifest["size"], manifest["sha256"], len(ui), "UI entries")


if __name__ == "__main__":
    main()
