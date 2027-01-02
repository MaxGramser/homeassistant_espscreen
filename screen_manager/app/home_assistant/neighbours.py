"""The devices Home Assistant sees on the network, by name and address. The app itself runs in a container that hears no
mDNS and resolves no .local name; Home Assistant hears both and keeps the list (its `dhcp` and `zeroconf` integrations).

tests/test_build_server.py."""
import asyncio
import contextlib
import ipaddress
import time

from aiohttp import WSMsgType

SECONDS = 3   # both lists come right behind the subscription; then the conversation ends, and the subscriptions with it
LISTS = ('dhcp/subscribe_discovery', 'zeroconf/subscribe_discovery')


def devices(event):
    """(name, IPv4 address) of each device in one event of either list."""
    for device in event.get('add') or []:
        # zeroconf names a service: "Mac mini van Max._ssh._tcp.local." is the machine before the first "._".
        name = str(device.get('hostname') or str(device.get('name') or '').split('._')[0])
        for address in device.get('ip_addresses') or [device.get('ip_address')]:
            with contextlib.suppress(ValueError):
                if name and ipaddress.ip_address(str(address)).version == 4:
                    yield name, str(address)


async def neighbours(ha, seconds=SECONDS):
    """Every device Home Assistant sees now; an older Home Assistant without these lists gives none."""
    found, end = [], time.monotonic() + seconds
    async with ha.websocket() as ws:
        for key, kind in enumerate(LISTS, 1):
            await ws.send_json({'id': key, 'type': kind})
        with contextlib.suppress(asyncio.TimeoutError):
            while True:
                message = await ws.receive(timeout=max(0.01, end - time.monotonic()))
                if message.type != WSMsgType.TEXT:
                    break
                data = message.json()
                if data.get('type') == 'event' and isinstance(data.get('event'), dict):
                    found += devices(data['event'])
    return list(dict.fromkeys(found))
