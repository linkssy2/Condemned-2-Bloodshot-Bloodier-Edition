"""Offline installer, download and recovery tests. No game assets required."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "launcher"))
import release_download
import russian_pack as pack
import setup_backend as api


class Response(io.BytesIO):
    status = 200
    headers = {}

    def geturl(self):
        return "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/raw/release-assets/v0.5.3/Condemned2-Russian.zip?inline=false"


class RussianPackTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name).resolve()
        self.b = api.Backend(root, reporter=lambda *a, **kw: None)
        self.b.state.mkdir()
        self.b.lock = contextlib.nullcontext
        self.b.install_state = lambda **kwargs: dict(ready=True, message="ready", game="assets/test")
        self.b.community_payload = lambda: root
        self.b.community_overlays = lambda *args: root
        (root / "moves.ranges").write_bytes(b"moves")
        self.file = root / "language.zip"
        self.file.write_bytes(b"test archive")
        self.data = {name: name.encode() for name in pack.FILES}
        self.status = self.b.state / "russian/active.json"
        hashes = dict(virtual=1000, files={k: pack.digest(v) for k, v in self.data.items()})
        self.spec = dict(size=self.file.stat().st_size, sha256=pack.digest(self.file.read_bytes()),
                         windows=hashes, linux=hashes)
        api.atomic_json(root / "russian_manifest.json", self.spec)
        self.work = {}
        for obj, name, value in [(api, "game_running", Mock(return_value=False)),
                                 (pack, "HERE", root), (api, "module", Mock()),
                                 (pack, "render", Mock(return_value=(self.data, 1000, {"Back": "Назад"})))]:
            guard = patch.object(obj, name, value)
            self.work[name] = guard.start()
            self.addCleanup(guard.stop)

    def test_local_install_activate_remove(self):
        pack.change(api, self.b, False, self.file)
        env = {}
        pack.activate(api, self.b, env)
        self.assertEqual(env["C2_RUSSIAN_DATA"], str(self.status.parent))
        self.assertEqual(env["C2_RUSSIAN_SIZE"], "1000")
        self.assertEqual(json.loads(self.status.read_bytes())["ui"]["Back"], "Назад")
        other = self.status.parent / "unrelated"
        other.touch()
        pack.change(api, self.b, True, None)
        env.clear()
        pack.activate(api, self.b, env)
        self.assertFalse(env)
        self.assertTrue(other.exists())
        self.assertTrue(self.file.is_file())

    def test_network_and_local_use_the_same_verifier(self):
        with patch.object(release_download.urllib.request, "build_opener") as opener:
            opener.return_value.open.return_value = Response(self.file.read_bytes())
            pack.change(api, self.b, False, None)
            url = opener.return_value.open.call_args.args[0].full_url
            self.assertEqual(url, "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition/-/raw/release-assets/v0.5.3/Condemned2-Russian.zip?inline=false")
            self.assertTrue(self.status.exists())
            opener.return_value.open.return_value = Response(b"bad download")
            with self.assertRaises(ValueError):
                pack.change(api, self.b, False, None)
            self.assertEqual(self.work["render"].call_count, 1)

    def test_incomplete_and_corrupt_installs(self):
        pack.change(api, self.b, False, self.file)
        old = self.status.read_bytes()
        self.file.write_bytes(b"wrong")
        with self.assertRaises(ValueError):
            pack.change(api, self.b, False, self.file)
        self.assertEqual(self.status.read_bytes(), old)
        (self.status.parent / "ui.bin").write_bytes(b"corrupt")
        with self.assertRaises(ValueError):
            pack.activate(api, self.b, {})
        pack.change(api, self.b, True, None)
        self.assertFalse(self.status.exists())

    def test_bad_layer_and_live_game_are_rejected(self):
        self.data["language.ranges"] = b"bad"
        with self.assertRaises(ValueError):
            pack.change(api, self.b, False, self.file)
        self.assertFalse(self.status.exists())
        self.work["game_running"].return_value = True
        with self.assertRaises(ValueError):
            pack.change(api, self.b, True, None)

    def test_cancel_before_activation(self):
        self.b.cancelled = Mock(side_effect=api.Cancelled("cancel"))
        with self.assertRaises(api.Cancelled):
            pack.change(api, self.b, False, self.file)
        self.assertFalse(self.status.exists())


if __name__ == "__main__":
    unittest.main()
