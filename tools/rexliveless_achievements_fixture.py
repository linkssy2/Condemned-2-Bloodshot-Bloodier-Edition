"""Check the actual HTTP backend against an isolated, deliberately failing service."""
import json
from pathlib import Path
import subprocess
import sys
import threading
from http.server import ThreadingHTTPServer
from rexliveless_matchmaking_fixture import Fixture, make_handler

directory = Path(sys.argv[2]).resolve()
directory.mkdir(parents=True, exist_ok=True)
fixture = Fixture(directory / "server-state.json")
reports = []

class Handler(make_handler(fixture)):
    def route(self, path, body, profile):
        if path == "/api/achievements":
            assert profile and profile["gamertag"] == "FixtureHost"
            reports.append(body)
            if len(reports) == 1:
                return 503, {"error": "deliberate fixture failure"}
            profile["gamerscore"] = 10
            return 200, {"gamerscore": 10}
        return super().route(path, body, profile)

server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
try:
    subprocess.run([str(Path(sys.argv[1]).resolve()), f"http://127.0.0.1:{server.server_port}",
                    str(directory / "profile")], check=True, timeout=20)
    assert len(reports) == 2 and reports[0] == reports[1], reports
    assert reports[1]["title_id"] == "534507D3"
    assert reports[1]["achievements"][0]["id"] == 1
    (directory / "achievement-requests.json").write_text(json.dumps(reports, indent=2))
    print("PASS exactly two identical requests: initial failure and successful retry; no duplicate or signed-out unlock")
finally:
    server.shutdown()
    server.server_close()
