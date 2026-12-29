"""Offline release selection, network failure, and endpoint validation checks."""
import io
import json
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
import urllib.error

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "launcher"))
import release_updates as updates


def release(tag, **extra):
    return dict(tag_name=tag, draft=False, published_at="2026-11-28T00:00:00Z", **extra)


class Response(io.BytesIO):
    def __init__(self, data, url=updates.API_URL):
        super().__init__(data)
        self.url = url

    def geturl(self):
        return self.url


class UpdateTests(unittest.TestCase):
    @patch.object(updates, "VERSION", "0.4.9")
    def test_install_requires_matching_platform_asset_and_digest(self):
        for platform, suffix in updates.SUFFIX.items():
            name = "Condemned2-BloodierEdition-0.5.0-" + suffix
            asset = dict(name=name, state="uploaded", size=100, digest="sha256:" + "a" * 64,
                         browser_download_url=updates.RELEASES_URL + "/download/v0.5.0/" + name)
            row = release("v0.5.0", assets=[asset])
            selected = updates.select_release([row], platform)
            self.assertTrue(selected["installable"])
            self.assertEqual(selected["asset_size"], 100)
            for change in (dict(digest=None), dict(size=True), dict(size=0), dict(size=2 * 1024 ** 3 + 1),
                           dict(state="open"), dict(browser_download_url="https://example.com/" + name),
                           dict(name="wrong.zip")):
                invalid = updates.select_release([dict(row, assets=[dict(asset, **change)])], platform)
                self.assertTrue(invalid["available"])
                self.assertFalse(invalid["installable"])
            self.assertFalse(updates.select_release([dict(row, assets=[asset, asset])], platform)["installable"])
            self.assertFalse(updates.select_release([row], "unsupported")["installable"])

    def test_numeric_versions_and_optional_patch(self):
        self.assertEqual(updates.version_key("v0.1"), updates.version_key("0.1.0"))
        self.assertGreater(updates.version_key("0.10"), updates.version_key("0.9.99"))
        for tag in (None, True, 1, "", "0.01", "0.1/dev", "0.2#evil", "v9999999.0", "0.2-beta", "0.2.3.4"):
            self.assertIsNone(updates.version_key(tag), tag)

    def test_highest_stable_release_skips_newer_prereleases(self):
        row = updates.select_release([release("v0.11", prerelease=True), release("v0.10"), release("v0.9")])
        self.assertTrue(row["available"])
        self.assertEqual(row["latest"], "0.10")
        self.assertEqual(row["url"], updates.RELEASES_URL + "/tag/v0.10")

    def test_next_patch_uses_windows_zip_and_linux_release_page(self):
        major, minor, patch = updates.version_key(updates.VERSION)
        later = f"{major}.{minor}.{patch + 1}"
        tag = "v" + later
        assets = []
        for suffix in ("Windows.zip", "Linux-x86_64.AppImage"):
            name = f"Condemned2-BloodierEdition-{later}-{suffix}"
            assets.append(dict(name=name, state="uploaded", size=100, digest="sha256:" + "a" * 64,
                               browser_download_url=f"{updates.RELEASES_URL}/download/{tag}/{name}"))
        ignored = [dict(release("v9.0"), draft=True), release("v8.0", prerelease=True), release(updates.VERSION)]
        self.assertFalse(updates.select_release(ignored)["available"])
        rows = ignored + [release(tag, prerelease=False, assets=assets)]
        windows = updates.select_release(rows, "windows")
        self.assertTrue(windows["installable"])
        self.assertEqual(windows["asset_name"], assets[0]["name"])
        linux = updates.select_release(rows, "linux")
        self.assertTrue(linux["available"])
        self.assertFalse(linux["installable"])
        self.assertEqual(linux["url"], updates.RELEASES_URL + "/tag/" + tag)

    def test_drafts_unpublished_and_invalid_tags_do_not_count(self):
        rows = [dict(release("v9.0"), draft=True), dict(release("v8.0"), published_at=None), release("nightly")]
        row = updates.select_release(rows)
        self.assertTrue(row["ok"])
        self.assertFalse(row["available"])
        self.assertIn("no published release", row["message"])

    def test_current_and_older_release(self):
        for tag in ("0.0", "v0.1", "0.1.0", "v0.2", "0.2.0", "v0.2.1", "0.2.1", "v0.3", "0.3.0", "0.3.1", updates.VERSION):
            self.assertFalse(updates.select_release([release(tag)])["available"])

    @patch.object(updates, "VERSION", "0.4.9")
    def test_request_and_success(self):
        def open_url(request, timeout):
            self.assertEqual(request.full_url, updates.API_URL)
            self.assertEqual(timeout, 8)
            self.assertNotIn("Authorization", request.headers)
            return Response(json.dumps([release("v0.5")]).encode())
        self.assertTrue(updates.check_updates(open_url)["available"])

    def test_bad_response_is_retryable(self):
        for data in (b"not json", b"{}", b"[42]", b"[null]", b"x" * (updates.LIMIT + 1)):
            result = updates.check_updates(lambda *_args, **_kwargs: Response(data))
            self.assertFalse(result["ok"])
            self.assertFalse(result["available"])

    def test_redirect_cannot_change_source(self):
        result = updates.check_updates(lambda *_args, **_kwargs: Response(b"[]", "https://example.com/"))
        self.assertFalse(result["ok"])

    def test_network_and_rate_limit_are_nonfatal(self):
        for error in (TimeoutError(), urllib.error.URLError("offline"),
                      urllib.error.HTTPError(updates.API_URL, 403, "limited", {}, None),
                      urllib.error.HTTPError(updates.API_URL, 404, "missing", {}, None)):
            def fail(*_args, **_kwargs):
                raise error
            result = updates.check_updates(fail)
            self.assertFalse(result["ok"])
            self.assertFalse(result["available"])
            self.assertEqual(result["version"], updates.VERSION)


if __name__ == "__main__":
    unittest.main()
