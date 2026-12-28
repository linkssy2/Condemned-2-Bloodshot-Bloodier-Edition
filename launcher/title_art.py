"""Read only the player's native menu art. Never install or approve game files."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
# The portable Windows interpreter uses an isolated ._pth search path.
sys.path.insert(0, str(HERE))
try:
    import setup_backend as setup
    from menu_textures import read_menu
finally:
    sys.path.pop(0)

LAYER = "layer01.arch02"
if HERE.name == "payload":
    DECODER = HERE / ("tools/libArch02.so" if setup.LINUX else "multiplayer/Arch02.dll")
else:
    DECODER = HERE.parent / "out/build" / ("linux-native/libArch02.so" if setup.LINUX else "multiplayer/native/Arch02.dll")


def sources(root, selected):
    """Installed copy first. Never scan inactive installs or follow metadata outside assets."""
    for state in ("launcher", ".launcher"):
        try:
            active = setup.read_json(setup.inside(root, state + "/active.json"))
            game = active.get("game")
            if (active.get("schema") == 1 and active.get("title_id") == "534507EF"
                    and isinstance(game, str) and setup.GENERATION.fullmatch(game)):
                yield setup.inside(root, game)
        except (OSError, ValueError):
            continue
    if selected:
        yield Path(selected)
        return
    try:
        assets = setup.inside(root, "assets")
        yield assets
        for path in sorted(assets.iterdir(), key=lambda p: p.name.casefold()):
            if not path.name.startswith(".") and (path.suffix.lower() == ".iso" or path.is_dir()):
                yield path
    except (OSError, ValueError):
        return


def candidates(root, selected):
    files = {}
    for path in sources(root, selected):
        try:
            path = setup.no_links(path)
            if path.is_dir():
                matches = [p for p in path.iterdir() if p.name.casefold() == LAYER]
                if len(matches) != 1:
                    continue
                path = setup.no_links(matches[0])
            elif path.suffix.lower() != ".iso":
                continue
            if path.is_file():
                info = path.stat()
                files[path] = [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns]
        except (OSError, ValueError):
            continue
    return files


def refresh(root, source=None, stamp=None):
    files = candidates(Path(root), source)
    key = hashlib.sha256(json.dumps([(str(p), v) for p, v in files.items()]).encode()).hexdigest()
    if key == stamp:
        return None
    result = {"stamp": key}
    for path in files:
        try:
            with setup.source_file(path) as stream:
                before = setup.fingerprint(stream)
                offset, size = 0, before[2]
                if path.suffix.lower() == ".iso":
                    rows = setup.disc.inventory(stream, size)["entries"]
                    layer = next((r for r in rows if not r["directory"] and r["path"].casefold() == LAYER), None)
                    if not layer:
                        continue
                    offset, size = layer["offset"], layer["size"]
                images = read_menu(stream, offset, size, setup.no_links(DECODER))
                if setup.fingerprint(stream) != before:
                    continue
            result.update({k: base64.b64encode(v).decode("ascii") for k, v in images.items()})
            break
        except (OSError, ValueError):
            continue
    # A source can be replaced or a new installation activated during the decode.
    return result if candidates(Path(root), source) == files else None


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--source", type=Path)
    parser.add_argument("--stamp")
    args = parser.parse_args()
    art = refresh(args.root, args.source, args.stamp)
    if art is not None:
        print(json.dumps(art, separators=(",", ":")))
