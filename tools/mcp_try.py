"""Try the app's MCP server (docs/MCP.md) without a Home Assistant or a screen: it opens the real server over the made-up home
of the tests, on this computer alone, and stays open until Ctrl-C.

    python3 tools/mcp_try.py --folder /tmp/tessera-mcp [--port 8097]

The folder keeps the layouts between runs, and `found.json` in it holds the address and the key, as the app announces them
to Home Assistant. Point any MCP client that speaks Streamable HTTP at these. Nothing here reaches a real home."""
import argparse
import asyncio
import ipaddress
import logging
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
from mcp_home import Tried


async def serve(folder, port):
    import atomic
    from mcp_server import Door
    from mcp_server.everything import INTRODUCTION
    tried = Tried(folder)
    door = Door(tried.ha, None, lambda: list(tried.tools.values()), INTRODUCTION, folder, '0-try', ipaddress.ip_network('127.0.0.0/8'), port)
    if not await door.open('127.0.0.1'):
        return 1
    atomic.write_json(folder / 'found.json', {'version': 1, 'url': f'http://127.0.0.1:{port}/mcp', 'token': door.key})
    os.chmod(folder / 'found.json', 0o600)
    print(f'MCP server open on http://127.0.0.1:{port}/mcp, its key is in {folder / "found.json"}', flush=True)
    try:
        await asyncio.Event().wait()
    finally:
        await door.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--folder', type=Path, required=True)
    parser.add_argument('--port', type=int, default=8097)
    given = parser.parse_args()
    given.folder.mkdir(parents=True, exist_ok=True)
    logging.basicConfig(level=logging.INFO)
    try:
        return asyncio.run(serve(given.folder.resolve(), given.port))
    except KeyboardInterrupt:
        return 0


if __name__ == '__main__':
    raise SystemExit(main())
