"""Tessera-owned network packages for boards with an optional wired transport."""

import re
from pathlib import Path
from textwrap import indent


DEFINITIONS = Path(__file__).with_name('board_networks')
HEADER = '  tessera_ethernet:  # Managed by Tessera\n'
FOOTER = '  # End Tessera-managed Ethernet\n'
MANAGED = re.compile(r'^' + re.escape(HEADER) + r'.*?^' + re.escape(FOOTER), re.MULTILINE | re.DOTALL)
PACKAGE_KEY = re.compile(r'^[ \t]+tessera_ethernet\s*:', re.MULTILINE)
# Report through the original IP entity so discovery and OTA keep the same identity. The board fragment
# only adds hardware. Existing hosted chips and plugins, including Bluetooth Proxy, stay in the build.
COMMON = """wifi:
  enable_on_boot: false
network:
  priority: [ethernet, wifi]
text_sensor:
  - platform: ethernet_info
    mac_address:
      name: Ethernet MAC address
      entity_category: diagnostic
interval:
  - interval: 5s
    then:
      - lambda: |-
          if (!ethernet::global_eth_component->is_connected()) return;
          for (const auto &address : ethernet::global_eth_component->get_ip_addresses()) {
            if (!address.is_ip4() || !address.is_set()) continue;
            char ip[network::IP_ADDRESS_BUFFER_SIZE];
            address.str_to(ip);
            if (id(wifi_ip).state != ip) id(wifi_ip).publish_state(ip);
            return;
          }
"""


def ethernet_definition(profile_package):
    """Look up a shipped Ethernet definition by its normal board package."""
    match = re.fullmatch(r'packages/([a-zA-Z0-9_-]+)\.yaml', profile_package or '')
    if match:
        path = DEFINITIONS / f'{match[1]}.yaml'
        if path.is_file():
            return path
    return None


def has_ethernet(content):
    return MANAGED.search(content) is not None


def with_ethernet(content, enabled, definition):
    """Change only the managed package. Refuse a hand-written package with the reserved name."""
    managed = MANAGED.search(content)
    remaining = MANAGED.sub('', content, count=1)
    if PACKAGE_KEY.search(remaining):
        return None
    if managed:
        return content if enabled else remaining
    if not enabled:
        return content
    packages = re.search(r'^packages:[ \t]*(?:#[^\n]*)?\n', content, re.MULTILINE)
    if not packages:
        return None
    # Apply last, after all the board, plugin and local packages that the screen already uses.
    rest = content[packages.end():]
    boundary = re.search(r'^[^\s#]', rest, re.MULTILINE)
    end = packages.end() + boundary.start() if boundary else len(content)
    while end > packages.end() and content[:end].endswith('\n\n'):
        end -= 1
    newline = '' if content[:end].endswith('\n') else '\n'
    hardware = definition.read_text(encoding='utf-8').rstrip() + '\n'
    package = HEADER + indent(COMMON + hardware, '    ') + FOOTER
    return content[:end] + newline + package + content[end:]
