"""Build the unified guest during setup, or serve one in-game multiplayer visit."""
import asyncio
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
from adapter import Adapter
from combat_sessions import configure
import gameplay
from mp_files import replace
from setup_backend import inside, require


def status(folder, message):
    replace(folder / "connection.txt", (message + "\n").encode("utf-8"))


async def session(data, pid):
    guide = inside(data, "rex-profile")
    guide.mkdir(parents=True, exist_ok=True)
    client = Adapter(data, guide, status)
    client.nonce = os.environ["BLOODSHOT_LOGIN_NONCE"]
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    handle = wintypes.HANDLE
    kernel.OpenProcess.restype = kernel.OpenEventW.restype = handle
    kernel.OpenEventW.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR)
    kernel.WaitForMultipleObjects.argtypes = (wintypes.DWORD, ctypes.POINTER(handle),
                                              wintypes.BOOL, wintypes.DWORD)
    kernel.SetEvent.argtypes = kernel.CloseHandle.argtypes = (handle,)
    name = f"Local\\BloodierCommunity-{pid}"
    game = kernel.OpenProcess(0x100000, False, pid)
    stop = kernel.OpenEventW(0x100000, False, name + "-stop")
    ready = kernel.OpenEventW(2, False, name + "-ready")
    try:
        require(game and stop and ready, "Missing game session.")
        await client.open()
        # Recording is opt-in. All visits in one process share its open streams.
        recording = {}
        folder = ""
        if not os.getenv("C2_COMBAT_GAME") and configure(data.parent, recording):
            folder = Path(recording["C2_COMBAT_GAME"]).parent.name
        replace(guide / "game-base.txt", f"{client.own} {folder}".encode("ascii"))
        require(kernel.SetEvent(ready), "Could not signal the game.")
        await asyncio.to_thread(kernel.WaitForMultipleObjects, 2, (handle * 2)(game, stop),
                                False, 0xffffffff)
    finally:
        client.close()
        for h in (game, stop, ready):
            if h:
                kernel.CloseHandle(h)
        if hasattr(client, "port"):
            endpoint = inside(guide, "lan-server.txt")
            if endpoint.is_file() and endpoint.read_bytes() == f"127.0.0.1:{client.port}".encode():
                endpoint.unlink()
        status(data, "Disconnected")


if __name__ == "__main__":
    package = HERE.parents[2]
    root = Path(os.environ["C2_RUNTIME_DATA"]).parent if os.environ.get("C2_RUNTIME_DATA") else package
    if sys.argv[1:] == ["prepare"]:
        game = inside(root, "game")
        with tempfile.TemporaryDirectory(dir=root) as tmp:
            gameplay.build(inside(package, "game"), Path(tmp), work_game=game).replace(inside(game, "Condemned2.dll"))
    else:
        require(len(sys.argv) == 3 and sys.argv[1] == "session", "Start the game through Play.")
        asyncio.run(session(inside(root, "Multiplayer/Integrated"), int(sys.argv[2])))
