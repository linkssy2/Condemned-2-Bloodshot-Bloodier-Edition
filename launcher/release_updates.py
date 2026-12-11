"""Find published Bloodier Edition releases and verified platform download metadata."""
import json
import os
import re
import sys
import urllib.error
import urllib.request

VERSION = "0.4.2"
REPOSITORY = "linkssy2/Condemned-2-Bloodshot-Bloodier-Edition"
RELEASES_URL = "https://github.com/" + REPOSITORY + "/releases"
API_URL = "https://api.github.com/repos/" + REPOSITORY + "/releases?per_page=100"
LIMIT = 1024 * 1024
SUFFIX = {"windows": "Windows.zip", "linux": "Linux-experimental.tar.gz"}


def current_platform():
    return "windows" if sys.platform == "win32" else "linux" if sys.platform.startswith("linux") else None


def release_asset(row, platform):
    tag = row.get("tag_name")
    if version_key(tag) is None or platform not in SUFFIX:
        return None
    name = "Condemned2-BloodierEdition-" + tag.removeprefix("v") + "-" + SUFFIX[platform]
    assets = row.get("assets")
    if not isinstance(assets, list):
        return None
    matches = [asset for asset in assets if isinstance(asset, dict) and asset.get("name") == name]
    if len(matches) != 1:
        return None
    asset = matches[0]
    url = RELEASES_URL + "/download/" + tag + "/" + name
    size, digest = asset.get("size"), asset.get("digest")
    if (asset.get("state") != "uploaded" or asset.get("browser_download_url") != url or
            type(size) is not int or not 0 < size <= 2 * 1024 ** 3 or
            not isinstance(digest, str) or not re.fullmatch(r"sha256:[0-9a-f]{64}", digest)):
        return None
    return dict(asset_name=name, asset_url=url, asset_size=size, asset_digest=digest)


def version_key(tag):
    if not isinstance(tag, str) or not re.fullmatch(r"v?(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})(\.(0|[1-9][0-9]{0,5}))?", tag):
        return None
    parts = tuple(int(part) for part in tag.removeprefix("v").split("."))
    return parts + (0,) * (3 - len(parts))


def select_release(rows, platform=None):
    if not isinstance(rows, list):
        raise ValueError("Invalid release list")
    latest = None
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError("Invalid release entry")
        # Early numbered builds may be marked prerelease on GitHub. Drafts
        # never count, and unrecognized tags never override a known version.
        if row.get("draft") is not False or not isinstance(row.get("published_at"), str) or not row["published_at"]:
            continue
        tag = row.get("tag_name")
        key = version_key(tag)
        if key is not None and (latest is None or key > latest[0]):
            latest = (key, tag, row)
    result = dict(ok=True, version=VERSION, available=False, installable=False, latest=VERSION, url=RELEASES_URL)
    if latest is None:
        result["message"] = "Version " + VERSION + " — no published release yet."
    elif latest[0] > version_key(VERSION):
        result.update(available=True, latest=latest[1].removeprefix("v"),
                      url=RELEASES_URL + "/tag/" + latest[1],
                      message="Version " + latest[1].removeprefix("v") + " is available. View the release to download it.")
        asset = release_asset(latest[2], platform or current_platform())
        if asset:
            result.update(asset, installable=True,
                          message="Version " + result["latest"] + " is available. Choose Install update.")
    else:
        result["message"] = "Version " + VERSION + " — you're up to date."
    return result


def check_updates(open_url=urllib.request.urlopen, platform=None):
    if os.environ.get("RECOMPLAUNCHER") == "1":
        return dict(ok=True, version=VERSION, available=False, installable=False,
                    latest=VERSION, url=RELEASES_URL, message="Updates are managed by RecompLauncher.")
    request = urllib.request.Request(API_URL, headers={
        "Accept": "application/vnd.github+json", "User-Agent": "BloodierEdition/" + VERSION,
        "X-GitHub-Api-Version": "2026-03-10",
    })
    try:
        with open_url(request, timeout=8) as response:
            if response.geturl() != API_URL:
                raise ValueError("Unexpected release endpoint")
            data = response.read(LIMIT + 1)
        if len(data) > LIMIT:
            raise ValueError("Release response is too large")
        return select_release(json.loads(data), platform)
    except urllib.error.HTTPError as error:
        message = "GitHub's request limit was reached. Try again later." if error.code in (403, 429) else "Could not check GitHub releases. Try again later."
    except (OSError, ValueError, TypeError, urllib.error.URLError):
        message = "Could not check for updates. Check your connection and try again."
    return dict(ok=False, version=VERSION, available=False, installable=False, latest=VERSION, url=RELEASES_URL, message=message)


if __name__ == "__main__":
    print(json.dumps(check_updates()), flush=True)
