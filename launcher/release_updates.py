"""Find published Bloodier Edition releases and verified platform download metadata."""
from datetime import datetime, timezone
from http.client import HTTPException
import json
import os
import re
import sys
import urllib.error
import urllib.request

from email.utils import parsedate_to_datetime
from pathlib import Path
import queue
import tempfile
import threading
import time
from urllib.parse import urlsplit

PROFILE = "linkssy2/Condemned-2-Bloodshot-Bloodier-Edition"
GITHUB_PAGE = f"https://github.com/{PROFILE}/releases/tag"
GITHUB_API = f"https://api.github.com/repos/{PROFILE}/releases?per_page=30"
CACHE_NAME = "BloodierEdition"
VERSION = "0.5.3"
REPOSITORY = "https://gitlab.com/linkssy4/condemned-2-bloodshot-bloodier-edition"
RELEASES_URL = REPOSITORY + "/-/releases"
API = "https://gitlab.com/api/v4/projects/90893314"
API_URL = API + "/releases?per_page=30"
RUSSIAN_URL = REPOSITORY + f"/-/raw/release-assets/v{VERSION}/Condemned2-Russian.zip?inline=false"
MAX_DOWNLOAD = 2 * 1024 ** 3
LIMIT = 1024 * 1024
SUFFIX = {"windows": "Windows.zip", "linux": "Linux-experimental.tar.gz"}


# The UI starts a fresh checker process on each click. Honor a server's cooldown
# across those processes, even if the other repository is still responding.
def retry_after(host, header=None):
    directory = os.getenv("LOCALAPPDATA" if os.name == "nt" else "XDG_CACHE_HOME")
    try:
        folder = (Path(directory) if directory else Path.home() / ".cache") / CACHE_NAME
        path = folder / (host + ".retry")
        if header is None:
            with path.open("rt", encoding="ascii") as stream:
                return float(stream.read(32)) > time.time()
        if not isinstance(header, str):
            return False
        deadline = time.time() + int(header) if header.isdigit() else parsedate_to_datetime(header).timestamp()
        folder.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=folder, mode="w", delete=False) as stream:
            stream.write(str(deadline))
        os.replace(stream.name, path)
    except (OSError, ValueError, TypeError, OverflowError, RuntimeError):
        pass
    return False


def both_hosts(lookup):
    # Bound the entire check, including DNS and metadata, below the UI timeout.
    done = queue.Queue()
    def worker(host):
        try:
            if retry_after(host):
                raise TimeoutError()
            result = lookup(host)
        except (OSError, ValueError, TypeError, HTTPException, RecursionError):
            result = None
        done.put((host, result))

    pending = {"GitLab", "GitHub"}
    results = {}
    deadline = time.monotonic() + 10
    for host in sorted(pending):
        threading.Thread(target=worker, args=(host,), daemon=True).start()
    for _ in range(2):
        try:
            host, result = done.get(timeout=max(0, deadline - time.monotonic()))
        except queue.Empty:
            break
        if result is not None:
            pending.remove(host)
            results[host] = result
    if not results:
        raise ValueError("Check unavailable. Please retry later.")
    return results, (" " + next(iter(pending)) + " unavailable. Partial results.") if pending else ""


def github_asset(row, name):
    matches = [a for a in row["assets"] if isinstance(a, dict) and a.get("name") == name]
    if len(matches) != 1:
        raise ValueError("Missing or ambiguous GitHub asset.")
    item = matches[0]
    tag = row["tag_name"]
    url = f"https://github.com/{PROFILE}/releases/download/{tag}/{name}"
    size, digest = item.get("size"), item.get("digest")
    if (item.get("browser_download_url") != url or item.get("state") != "uploaded"
            or type(size) is not int or not 0 < size <= 2 << 30 or not isinstance(digest, str)
            or not re.fullmatch("sha256:[0-9a-f]{64}", digest)):
        raise ValueError("Invalid GitHub asset or SHA-256.")
    return dict(name=name, url=url, size=size, digest=digest)


def github_cdn(url):
    if not isinstance(url, str):
        return False
    parts = urlsplit(url)
    return (parts.scheme == "https" and not parts.fragment and
            parts.netloc in {"release-assets.githubusercontent.com", "objects.githubusercontent.com"})


def current_platform():
    return "windows" if sys.platform == "win32" else "linux" if sys.platform.startswith("linux") else None


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, request, fp, code, message, headers, new_url):
        return None


def valid_destination(url, final):
    return url == final or (url.startswith(f"https://github.com/{PROFILE}/releases/download/") and github_cdn(final))


class AssetRedirect(NoRedirect):
    def redirect_request(self, request, fp, code, message, headers, new_url):
        if request.full_url != new_url and valid_destination(request.full_url, new_url):
            return urllib.request.Request(new_url, headers=request.headers, method=request.get_method())


def asset_location(url):
    if not isinstance(url, str):
        raise ValueError("Invalid release URL.")
    match = re.fullmatch(re.escape(REPOSITORY) + r"/-/raw/([0-9a-f]{40})/v([0-9.]{3,20})/"
                         r"([A-Za-z0-9._-]{1,128})(?:\?inline=false)?", url)
    if match:
        commit, latest, name = match.groups()
    else:
        match = re.fullmatch(re.escape(f"https://github.com/{PROFILE}/releases/download/") +
                             r"v([0-9.]{3,20})/([A-Za-z0-9._-]{1,128})", url)
        if not match:
            raise ValueError("Invalid release URL.")
        commit, latest, name = None, *match.groups()
    if version_key(latest) is None or name not in {
            f"Condemned2-BloodierEdition-{latest}-{suffix}" for suffix in (*SUFFIX.values(), "Linux-x86_64.AppImage")}:
        raise ValueError("Invalid release filename.")
    return commit, latest, name


def release_asset(row, name):
    matches = [asset for asset in row["assets"]["links"] if isinstance(asset, dict) and asset.get("name") == name]
    if len(matches) != 1:
        raise ValueError("Ambiguous GitLab asset.")
    url = matches[0].get("url")
    commit, latest, filename = asset_location(url)
    if not commit or ("v" + latest, filename) != (row["tag_name"], name):
        raise ValueError("Unexpected GitLab asset.")
    return dict(asset_name=name, asset_url=url)


def published(row):
    if (row.get("upcoming_release") is not False or row.get("draft", False) is not False or
            row.get("prerelease", False) is not False or not isinstance(row.get("released_at"), str)):
        return False
    try:
        stamp = datetime.fromisoformat(row["released_at"].replace("Z", "+00:00"))
        return stamp.tzinfo is not None and stamp <= datetime.now(timezone.utc)
    except (ValueError, OverflowError):
        return False


def version_key(tag):
    if not isinstance(tag, str) or not re.fullmatch(r"v?(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})(\.(0|[1-9][0-9]{0,5}))?", tag):
        return None
    parts = tuple(int(part) for part in tag.removeprefix("v").split("."))
    return parts + (0,) * (3 - len(parts))


def select_release(rows, platform=None, host="GitLab"):
    if not isinstance(rows, list):
        raise ValueError("Invalid release list")
    latest = None
    github = host == "GitHub"
    base = GITHUB_PAGE if github else RELEASES_URL
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError("Invalid release entry")
        tag = row.get("tag_name")
        key = version_key(tag)
        if key is None or not tag.startswith("v"):
            continue
        if github:
            if (row.get("draft") is not False or row.get("prerelease") is not False or
                    row.get("html_url") != base + "/" + tag or
                    not published(dict(row, upcoming_release=row.get("upcoming_release", False),
                                       released_at=row.get("published_at")))):
                continue
            links = row.get("assets")
        else:
            links = row.get("_links")
            if (not published(row) or not isinstance(links, dict) or links.get("self") != base + "/" + tag):
                continue
            assets = row.get("assets")
            links = assets.get("links") if isinstance(assets, dict) else None
        if not isinstance(links, list):
            continue
        if platform:
            suffixes = ["Linux-x86_64.AppImage"] if platform == "linux" else []
            if platform in SUFFIX and not (platform == "linux" and os.getenv("C2_APPIMAGE_DATA")):
                suffixes.append(SUFFIX[platform])
            names = {a.get("name") for a in links if isinstance(a, dict) and isinstance(a.get("name"), str)}
            name = next((n for suffix in suffixes if (n := f"Condemned2-BloodierEdition-{tag[1:]}-{suffix}") in names), None)
            if name is None:
                continue
        if latest is None or key > latest[0]:
            latest = key, tag, row, name if platform else None
    result = dict(ok=True, version=VERSION, available=False, installable=False, latest=VERSION, url=base)
    if latest is None:
        result["message"] = "Version " + VERSION + " — no published release yet."
    elif latest[0] > version_key(VERSION):
        _, tag, row, name = latest
        result.update(available=True, latest=tag[1:], url=base + "/" + tag,
                      message=f"Version {tag[1:]} is available. View the release to download it.")
        if name:
            if github:
                item = github_asset(row, name)
                result.update(asset_name=name, asset_url=item["url"], asset_size=item["size"], asset_digest=item["digest"])
            else:
                result.update(release_asset(row, name))
    else:
        result["message"] = "Version " + VERSION + " — you're up to date."
    return result


def check_updates(open_url=None, platform=None):
    base = dict(version=VERSION, available=False, installable=False, latest=VERSION, url=RELEASES_URL)
    if os.environ.get("RECOMPLAUNCHER") == "1":
        return dict(base, ok=True, message="Updates are managed by RecompLauncher.")
    platform = platform or current_platform()
    if platform not in SUFFIX:
        return dict(base, ok=False, message="Unsupported update platform.")

    def lookup(host):
        opener = open_url or urllib.request.build_opener(NoRedirect()).open
        def fetch(url, limit, accept):
            request = urllib.request.Request(url, headers={"Accept": accept, "User-Agent": "BloodierEdition/" + VERSION})
            with opener(request, timeout=8) as response:
                if response.geturl() != url or getattr(response, "status", 200) != 200:
                    raise ValueError("Unexpected release response")
                data = response.read(limit + 1)
            if len(data) > limit:
                raise ValueError("Release response is too large")
            return data
        try:
            url = API_URL if host == "GitLab" else GITHUB_API
            row = select_release(json.loads(fetch(url, LIMIT, "application/json")), platform, host)
            if not row["available"]:
                return row
            if host == "GitLab":
                # GitLab release links lack digests. Verify against the LFS pointer at the exact commit.
                commit, latest, name = asset_location(row["asset_url"])
                endpoint = f"{API}/repository/files/v{latest}%2F{name}/raw?ref={commit}&lfs=false"
                pointer = fetch(endpoint, 1024, "*/*")
                match = re.fullmatch(rb"version https://git-lfs\.github\.com/spec/v1\noid sha256:([0-9a-f]{64})\nsize ([1-9][0-9]{0,9})\n", pointer)
                if not match or int(match[2]) > MAX_DOWNLOAD:
                    raise ValueError("Invalid Git LFS pointer")
                row.update(asset_size=int(match[2]), asset_digest="sha256:" + match[1].decode("ascii"))
            if row["asset_name"].endswith(".AppImage"):
                # Confirm the manual download works before opening its release page.
                request = urllib.request.Request(row["asset_url"], method="HEAD", headers={"User-Agent": "BloodierEdition/" + VERSION})
                probe = open_url or urllib.request.build_opener(AssetRedirect()).open
                with probe(request, timeout=8) as response:
                    if (response.status != 200 or not valid_destination(row["asset_url"], response.geturl()) or
                            int(response.headers.get("Content-Length", -1)) != row["asset_size"]):
                        raise ValueError("Unavailable AppImage.")
            else:
                row.update(installable=True, message=f"Version {row['latest']} is available. Choose Install update.")
            return row
        except urllib.error.HTTPError as error:
            if error.headers.get("Retry-After"):
                retry_after(host, error.headers["Retry-After"])
            raise

    try:
        results, warning = both_hosts(lookup)
    except ValueError as error:
        return dict(base, ok=False, message=str(error))
    # Stable tie-breaker. Prefer AppImage migration over legacy Linux archives.
    selected = max(results, key=lambda host: (version_key(results[host]["latest"]),
                   results[host].get("asset_name", "").endswith(".AppImage"), host == "GitLab"))
    row = results[selected]
    if row["available"]:
        for host, other in results.items():
            if host == selected or row["asset_name"] != other.get("asset_name"):
                continue
            if (row["asset_size"], row["asset_digest"]) != (other["asset_size"], other["asset_digest"]):
                return dict(base, ok=False, message="Conflicting release checksums or sizes. Check again later.")
            row["mirror_url"] = other["asset_url"]
    elif warning:
        row["message"] = "No update found on " + selected + "."
    row["message"] += warning
    return row


if __name__ == "__main__":
    print(json.dumps(check_updates()), flush=True)

