"""A screen's own log, read from it over the native API (docs/REPORTS.md). tests/test_reports.py"""
import asyncio
import contextlib
import logging
import time

import redaction

LOG = logging.getLogger('screen_manager')

CAPTURE_SECONDS = 45         # of the screen's live log in a report
LINES_MAX = 3000             # of any one log file
API_PORT = 6053


def strip_ansi(text):
    return redaction.ANSI.sub('', text)


DEBUG_SWITCH = 'debug_mode'  # the object id of the screen's Debug mode switch (packages/core.yaml)


async def _maybe(result):
    """aioesphomeapi's commands return nothing in some versions and a coroutine in others."""
    if asyncio.iscoroutine(result) or isinstance(result, asyncio.Future):
        await result


# The kinds of entity whose value a report reads straight from the screen (readings, below).
READ_KINDS = ('SensorInfo', 'TextSensorInfo', 'BinarySensorInfo')


async def debug_on(client, wait=2.0, readings=None):
    """Turn the screen's Debug mode on for a read of its log: a screen logs its warnings and errors alone while it is
    off (settings_screen.h), and the report wants every line. The switch's key when this turned it on, so the caller
    turns it off again, else None: a screen without the switch (firmware before it), or one already in Debug mode.
    `readings`, a dict, takes what the screen's sensors say now, by their name in lower case: a screen's measuring
    sensors are off in Home Assistant unless someone wants them (debug_sensors.py), and the screen itself always has
    them."""
    entities, _ = await client.list_entities_services()
    switch = next((e for e in entities if getattr(e, 'object_id', '') == DEBUG_SWITCH and type(e).__name__ == 'SwitchInfo'), None)
    names = {e.key: str(getattr(e, 'name', '') or '').lower() for e in entities if type(e).__name__ in READ_KINDS}
    if switch is None and (readings is None or not names):
        return None
    state = asyncio.get_running_loop().create_future()

    def on_state(update):
        key = getattr(update, 'key', None)
        if switch is not None and key == switch.key and not state.done():
            state.set_result(bool(getattr(update, 'state', False)))
        if readings is not None and names.get(key) and not getattr(update, 'missing_state', False):
            value = getattr(update, 'state', None)
            if value is not None and value == value:   # a sensor without a value yet says NaN
                readings[names[key]] = str(value)

    client.subscribe_states(on_state)
    if switch is None:
        return None
    with contextlib.suppress(asyncio.TimeoutError):
        if await asyncio.wait_for(state, wait):
            return None
    await _maybe(client.switch_command(switch.key, True))
    return switch.key


async def screen_log(host, key, seconds, *, port=API_PORT, dump_config=True, level='DEBUG', limit=LINES_MAX, name='tessera',
                     debug=False, readings=None):
    """Up to `seconds` of a screen's log over the native API, from the first line (ESPHome's kept crash record goes to
    the first subscriber after a reboot, then the config dump with the reset reason). (lines, device_info or None).
    `debug`: the screen's Debug mode on for the read and back as it was after it, so the log has every line and not
    only the warnings and errors a screen keeps to otherwise. `readings`: see debug_on."""
    from aioesphomeapi import APIClient, LogLevel
    client = APIClient(host, port, None, noise_psk=key or None, client_info=f'ESP Screen Manager {name}')
    lines, info = [], None
    done = asyncio.Event()
    turned_on = None

    def on_log(message):
        text = message.message.decode('utf-8', 'replace') if isinstance(message.message, bytes) else str(message.message)
        for line in strip_ansi(text).splitlines():
            if line.strip():
                lines.append(line)
        if len(lines) >= limit:
            done.set()

    started = time.monotonic()
    await client.connect(login=True)
    try:
        with contextlib.suppress(Exception):
            info = await client.device_info()
        if debug:
            try:
                turned_on = await debug_on(client, readings=readings)
            except Exception as error:  # noqa: BLE001 - the log is still worth reading without it
                LOG.info('Debug mode of %s could not be turned on (%s)', name, type(error).__name__)
        client.subscribe_logs(on_log, log_level=getattr(LogLevel, f'LOG_LEVEL_{level}'), dump_config=dump_config)
        with contextlib.suppress(asyncio.TimeoutError):
            await asyncio.wait_for(done.wait(), seconds)
    finally:
        if turned_on is not None:
            with contextlib.suppress(Exception):
                await _maybe(client.switch_command(turned_on, False))
        with contextlib.suppress(Exception):
            await client.disconnect()
    LOG.info('Read %d log lines of %s in %.0f s', len(lines), name, time.monotonic() - started)
    return lines, info


def device_info_dict(info):
    if info is None:
        return {}
    keys = ('name', 'friendly_name', 'esphome_version', 'compilation_time', 'model', 'manufacturer', 'project_name',
            'project_version', 'api_encryption_supported', 'has_deep_sleep')
    return {key: getattr(info, key, None) for key in keys if getattr(info, key, None) not in (None, '')}
