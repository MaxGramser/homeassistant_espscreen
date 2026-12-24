"""The mark of the networks a screen's YAML names (wifi_keep.h): it changes with a network or a password, and with
nothing else. Free of ESPHome, so tests/test_wifi_keep.py checks it."""
import hashlib


def mark(networks):
    """A 32-bit mark of `wifi: networks:` as ESPHome validated them."""
    told = hashlib.sha256()
    for network in networks:
        for name in ('ssid', 'password'):
            value = str(network.get(name) or '').encode()
            told.update(len(value).to_bytes(2, 'big') + value)
    return int.from_bytes(told.digest()[:4], 'big')
