"""Optional, data-only Russian localization. Never extract paths or execute ZIP contents."""
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
import urllib.error
import zipfile

HERE = Path(__file__).resolve().parent
NAME = "Condemned2-Russian.zip"
FILES = ("language.ranges", "ui.bin", "Roboto-Medium.ttf", "Roboto-LICENSE.txt")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def render(archive, generate, source, decoder, moves, cancel):
    with zipfile.ZipFile(archive) as pack:
        text = json.loads(pack.read("text.json"))
        ui = json.loads(pack.read("ui.json"))
        layer, virtual = generate(source, text, pack.read("ru_glyphs.bin"), decoder, moves, cancel)
        # Preserve embedded newlines and the exact English keys used by ImGui.
        catalog = "".join(f"{key}\0{value}\0" for key, value in ui.items()).encode()
        files = dict(zip(FILES, (layer, catalog, pack.read(FILES[2]), pack.read(FILES[3]))))
        return files, virtual, ui


def download(path, manifest, backend):
    # Isolated bundled Python does not put the script directory on sys.path.
    sys.path.insert(0, str(HERE))
    try:
        import release_download
        import release_updates
    finally:
        sys.path.pop(0)
    info = dict(asset_url=release_updates.RELEASES_URL + "/latest/download/" + NAME,
                asset_size=manifest["size"], asset_digest="sha256:" + manifest["sha256"])
    def progress(event, message, **fields):
        backend.progress("downloading", "Downloading Russian translation…", fields["progress"])
    try:
        release_download.download(info, path, progress, backend.cancelled)
    except (OSError, urllib.error.HTTPError) as error:
        raise ValueError("Russian translation download failed. Retry or install from a local ZIP.") from error


def change(api, backend, remove, local):
    with backend.lock():
        root = api.inside(backend.state, "russian")
        active = api.inside(root, "active.json")
        api.require(not api.game_running(api.inside(backend.package, backend.runtime_path)),
                    "Close the game before changing the Russian translation.")
        if remove:
            backend.cancelled()
            active.unlink(missing_ok=True)
            for name in FILES:
                api.inside(root, name).unlink(missing_ok=True)
            return dict(ready=backend.install_state()["ready"], message="Russian translation removed.")
        state = backend.install_state(deep=True)
        api.require(state["ready"], state["message"])
        spec = api.read_json(HERE / "russian_manifest.json")
        root.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=root) as tmp:
            stage = Path(tmp)
            archive = stage / NAME
            if local is None:
                download(archive, spec, backend)
            else:
                with api.source_file(local) as stream:
                    archive.write_bytes(stream.read(spec["size"] + 1))
            api.require(archive.stat().st_size == spec["size"] and api.verify_file(
                archive, spec["sha256"], backend.cancelled), "Incorrect Russian translation ZIP for this build.")
            backend.progress("checking", "Installing Russian translation…", .7, force=True)
            source = api.inside(backend.root, state["game"])
            folder = backend.community_payload()
            if api.LINUX:
                decoder = api.inside(backend.package, "payload/tools/libArch02.so")
                moves = None
            else:
                api.require(folder is not None, "Restore the complete Windows game package.")
                decoder = api.inside(folder, "Arch02.dll")
                moves = api.inside(backend.community_overlays(folder, source), "moves.ranges").read_bytes()
            generate = api.module("ru_font", api.TOOLS / "russian/ru_font.py").generate
            files, virtual, ui = render(archive, generate, api.inside(source, "Layer01.Arch02"),
                                        decoder, moves, backend.cancelled)
            expected = spec["linux" if api.LINUX else "windows"]
            api.require(virtual == expected["virtual"] and
                        {k: digest(v) for k, v in files.items()} == expected["files"],
                        "Generated Russian translation failed verification.")
            for name, data in files.items():
                (stage / name).write_bytes(data)
                api.require(api.verify_file(stage / name, expected["files"][name], backend.cancelled),
                            "Russian translation write verification failed.")
            backend.cancelled()
            for name in FILES:
                os.replace(stage / name, api.inside(root, name))
            api.atomic_json(active, dict(pack=spec["sha256"], ui=ui))
        return dict(ready=True, message="Russian translation installed.")


def activate(api, backend, env):
    root = api.inside(backend.state, "russian")
    marker = api.inside(root, "active.json")
    if not marker.is_file():
        return
    spec = api.read_json(HERE / "russian_manifest.json")
    expected = spec["linux" if api.LINUX else "windows"]
    if (api.read_json(marker).get("pack") != spec["sha256"] or
            not all(api.verify_file(api.inside(root, name), expected["files"][name],
                                    backend.cancelled) for name in FILES)):
        raise ValueError("Reinstall or remove the Russian translation in the launcher.")
    env.update(C2_RUSSIAN_DATA=str(root), C2_RUSSIAN_SHA256=expected["files"]["language.ranges"],
               C2_RUSSIAN_SIZE=str(expected["virtual"]))
