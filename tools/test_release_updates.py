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


COMMIT = "01234567" * 5


def release(tag, suffixes=(), **extra):
    links = []
    for suffix in suffixes:
        name = "Condemned2-BloodierEdition-" + tag.removeprefix("v") + "-" + suffix
        links.append(dict(name=name, url=f"{updates.REPOSITORY}/-/raw/{COMMIT}/{tag}/{name}?inline=false"))
    return dict(tag_name=tag, upcoming_release=False, released_at="2025-11-28T00:00:00Z",
                _links={"self": updates.RELEASES_URL + "/" + tag}, assets={"links": links}) | extra


def pointer(size=100, digest="a" * 64):
    return f"version https://git-lfs.github.com/spec/v1\noid sha256:{digest}\nsize {size}\n".encode()


class Response(io.BytesIO):
    def __init__(self, data, url=updates.API_URL):
        super().__init__(data)
        self.url = url

    def geturl(self):
        return self.url


class UpdateTests(unittest.TestCase):
    def check_feed(self, row, platform, metadata=None):
        def fetch(request, timeout):
            self.assertEqual(timeout, 8)
            self.assertNotIn("Authorization", request.headers)
            if request.full_url == "https://gitlab.com/api/v4/projects/90893314/releases?per_page=30":
                return Response(json.dumps([row]).encode())
            if request.full_url == updates.GITHUB_API:
                raise TimeoutError()
            if request.get_method() == "HEAD":
                response = Response(b"", request.full_url)
                response.status = 200
                response.headers = {"Content-Length": "100"}
                return response
            self.assertIsNotNone(metadata)
            asset = row["assets"]["links"][-1 if platform == "linux" else 0]
            self.assertEqual(request.full_url, updates.API + "/repository/files/" + row["tag_name"] +
                             "%2F" + asset["name"] + "/raw?ref=" + COMMIT + "&lfs=false")
            if isinstance(metadata, Exception):
                raise metadata
            return Response(metadata, request.full_url)
        return updates.check_updates(fetch, platform)

    def test_install_requires_matching_platform_asset_and_digest(self):
        for platform, suffix in updates.SUFFIX.items():
            row = release("v1.0", [suffix])
            asset, = row["assets"]["links"]
            asset.update(size=42, digest="sha256:" + "b" * 64)
            selected = self.check_feed(row, platform, pointer())
            self.assertTrue(selected["installable"])
            self.assertEqual(selected["asset_size"], 100)
            self.assertEqual(selected["asset_digest"], "sha256:" + "a" * 64)
            for change in (dict(url="https://example.com/file"), dict(name="wrong.zip"),
                           dict(url=asset["url"].replace(COMMIT, "main")),
                           dict(url=asset["url"].replace("/v1.0/", "/v2.0/")),
                           dict(url=asset["url"] + "#bad")):
                invalid = self.check_feed(dict(row, assets={"links": [dict(asset, **change)]}), platform)
                self.assertFalse(invalid["available"])
                self.assertFalse(invalid["installable"])
            self.assertFalse(self.check_feed(dict(row, assets={"links": [asset, asset]}), platform)["installable"])
            self.assertFalse(self.check_feed(row, "unsupported")["installable"])

    def test_malformed_or_missing_git_lfs_metadata_fails_safely_then_retries(self):
        row = release("v1.0", ["Windows.zip"])
        for bad in (TimeoutError(), b"", b"x" * 1025, pointer(0), pointer(-1), pointer(2 * 1024**3 + 1),
                    pointer(digest="b" * 63), pointer(digest="z" * 64), pointer() + b"size 123\n"):
            result = self.check_feed(row, "windows", bad)
            self.assertFalse(result["ok"])
            self.assertFalse(result["installable"])
            self.assertNotIn("asset_url", result)
        self.assertTrue(self.check_feed(row, "windows", pointer())["installable"])

    def test_mirrors_conflicts_outages_and_stable_order(self):
        import os
        import tempfile
        with tempfile.TemporaryDirectory() as scratch, patch.dict(os.environ, LOCALAPPDATA=scratch, XDG_CACHE_HOME=scratch):
            tag = "v1.0"
            lab = release(tag, ["Windows.zip"])
            name = lab["assets"]["links"][0]["name"]
            asset = dict(name=name, size=100, state="uploaded", digest="sha256:" + "a"*64,
                         browser_download_url=f"https://github.com/{updates.PROFILE}/releases/download/{tag}/{name}")
            hub = dict(tag_name=tag, html_url=updates.GITHUB_PAGE + "/" + tag, published_at=lab["released_at"],
                       draft=False, prerelease=False, assets=[asset])
            feeds = {updates.API_URL: [lab], updates.GITHUB_API: [hub]}
            seen = []
            def fetch(request, timeout):
                url = request.full_url
                seen.append(url)
                if url in feeds:
                    if isinstance(feeds[url], Exception):
                        raise feeds[url]
                    return Response(json.dumps(feeds[url]).encode(), url)
                return Response(pointer(), url)
            def check():
                return updates.check_updates(fetch, "windows")
            self.assertEqual(check()["mirror_url"], asset["browser_download_url"])
            for field, bad in (("digest", "sha256:" + "b"*64), ("size", 99)):
                with patch.dict(asset, {field: bad}):
                    self.assertFalse(check()["ok"])
            with patch.dict(feeds, {updates.API_URL: [release("v2.1", ["Windows.zip"])]}):
                self.assertEqual(check()["latest"], "2.1")
                self.assertNotIn("mirror_url", check())
            with patch.dict(feeds, {updates.API_URL: [release("v0.8", ["Windows.zip"])]}):
                self.assertEqual(check()["asset_url"], asset["browser_download_url"])
            with patch.dict(feeds, {updates.API_URL: TimeoutError()}):
                self.assertTrue(check()["installable"])
                with patch.dict(hub, prerelease=True):
                    self.assertFalse(check()["available"])
                with patch.dict(asset, browser_download_url="https://example.org/file"):
                    self.assertFalse(check()["ok"])
                with patch.dict(feeds, {updates.GITHUB_API: TimeoutError()}):
                    self.assertIn("Check unavailable", check()["message"])
            with patch.dict(feeds, {updates.GITHUB_API: urllib.error.HTTPError(
                    updates.GITHUB_API, 429, "limited", {"Retry-After":"60"}, None)}):
                self.assertIn("GitHub unavailable", check()["message"])
            seen.clear()
            self.assertTrue(check()["installable"])
            self.assertNotIn(updates.GITHUB_API, seen)
            seen.clear()
            with patch.dict(os.environ, RECOMPLAUNCHER="1"):
                self.assertFalse(check()["available"])
                self.assertEqual(seen, [])

    def test_numeric_versions_and_optional_patch(self):
        self.assertEqual(updates.version_key("v0.1"), updates.version_key("0.1.0"))
        self.assertGreater(updates.version_key("0.10"), updates.version_key("0.9.99"))
        for tag in (None, True, 1, "", "0.01", "0.1/dev", "0.2#evil", "v9999999.0", "0.2-beta", "0.2.3.4"):
            self.assertIsNone(updates.version_key(tag), tag)

    def test_highest_stable_release_skips_newer_prereleases(self):
        row = updates.select_release([release("v0.11", prerelease=True), release("v0.10"), release("v0.9")])
        self.assertTrue(row["available"])
        self.assertEqual(row["latest"], "0.10")
        self.assertEqual(row["url"], updates.RELEASES_URL + "/v0.10")

    def test_next_patch_uses_windows_zip_and_linux_release_page(self):
        major, minor, patch = updates.version_key(updates.VERSION)
        later = f"{major}.{minor}.{patch + 1}"
        tag = "v" + later
        row = release(tag, ["Windows.zip", "Linux-x86_64.AppImage"])
        windows = self.check_feed(row, "windows", pointer())
        self.assertTrue(windows["installable"])
        self.assertEqual(windows["asset_name"], row["assets"]["links"][0]["name"])
        linux = self.check_feed(row, "linux", pointer())
        self.assertTrue(linux["available"])
        self.assertFalse(linux["installable"])
        self.assertEqual(linux["url"], updates.RELEASES_URL + "/" + tag)

    def test_drafts_unpublished_and_invalid_tags_do_not_count(self):
        rows = [dict(release("v9.0"), draft=True), release("v8.0", released_at=None), release("nightly"),
                release("v8.0", upcoming_release=True), release("v8.0", released_at="2999-01-01T00:00:00Z"),
                release("v8.0", _links={"self": "https://example.org/v8.0"}), release("v8.0", released_at="garbage")]
        row = updates.select_release(rows)
        self.assertTrue(row["ok"])
        self.assertFalse(row["available"])
        self.assertIn("no published release", row["message"])

    def test_current_and_older_release(self):
        for tag in ("0.0", "v0.1", "0.1.0", "v0.2", "0.2.0", "v0.2.1", "0.2.1", "v0.3", "0.3.0", "0.3.1", updates.VERSION):
            self.assertFalse(updates.select_release([release(tag)])["available"])

    @patch.object(updates, "VERSION", "0.4.9")
    def test_request_and_success(self):
        self.assertTrue(self.check_feed(release("v0.5", ["Windows.zip"]), "windows", pointer())["available"])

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
