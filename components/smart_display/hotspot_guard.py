"""No firmware upload over the fallback hotspot.

ESPHome's captive portal brings the `web_server` OTA platform along by itself: a page (/update) that takes any firmware
without a password from whoever is on the hotspot, and a screen without its network shows how to join that. The screen's
own `ota:` password covers only ESPHome's own way over Wi-Fi. So a screen builds without that page: the portal still
takes a new Wi-Fi network, and firmware comes from the app (with the password) or over USB.

Someone who put `web_server:` in their own YAML asked for its page, with the login they gave it there, and keeps it.

tests/test_hotspot_guard.py checks it.
"""


def drop_upload(full_config):
    """Take the `web_server` OTA platform the captive portal brought out of a validated configuration."""
    if "captive_portal" not in full_config or "web_server" in full_config:
        return
    platforms = full_config.get("ota") or []
    kept = [item for item in platforms if item.get("platform") != "web_server"]
    if len(kept) != len(platforms):
        full_config["ota"] = kept
