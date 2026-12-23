"""The screen an entry is for: its device in Home Assistant and the ESPHome entry behind it (its host and API key)."""
from __future__ import annotations

from homeassistant.core import HomeAssistant
from homeassistant.helpers import device_registry as dr


def _entries_of(device) -> set[str]:
    """The entries a device belongs to: one from Home Assistant 2026.11 (config_entry_id), several before."""
    if hasattr(device, "config_entry_id"):
        return {device.config_entry_id}
    return set(device.config_entries)


def _screen(hass: HomeAssistant, device_id: str):
    """The device, its MAC and the ESPHome entry behind it, each None while it is not there."""
    device = dr.async_get(hass).async_get(device_id)
    if device is None:
        return None, None, None
    mac = next((value for kind, value in device.connections if kind == dr.CONNECTION_NETWORK_MAC), None)
    held = _entries_of(device)
    esphome = next((e for e in hass.config_entries.async_entries("esphome") if e.entry_id in held), None)
    return device, mac, esphome
