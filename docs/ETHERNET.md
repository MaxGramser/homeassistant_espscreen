# Ethernet

A board with a network port uses its cable whenever that works, and Wi-Fi when it does not. It goes over by itself and
comes back by itself. There is nothing to set: plug the cable in, or pull it out.

**This screen**, in the settings on the glass, says how the screen is connected: over Ethernet with the cable's speed, or
over Wi-Fi with its signal, for how long, and at which address. On Wi-Fi it also says what is the matter with the cable:
not connected, a router that does not answer, or a network Home Assistant cannot be reached on. The top bar's signal is a
plug on the cable, and Home Assistant has the sensor **Connection**.

The boards with Ethernet: the Guition JC1060P470 in its black case and its V2 ([JC1060P470.md](JC1060P470.md)), and the
Waveshare ESP32-P4 86 panel ([WAVESHAREP4.md](WAVESHAREP4.md)). The other ESP32-P4 boards have no port on their
schematics.

## One at a time

ESPHome can keep both networks up (`network: priority:`, since 2026.8) and sends new traffic over the cable while that
has a link and an address. Tessera uses one at a time instead: on the cable Wi-Fi is off. Why:

- Home Assistant calls the screen, not the other way round. With both up it stays on the address it has, so a screen
  that got its cable would go on over Wi-Fi.
- ESPHome's Wi-Fi opens its hotspot after a minute and a half without a network and restarts the screen after a quarter
  of an hour, also when the cable works (`WiFiComponent::loop`). A screen where no Wi-Fi reaches would restart for ever.
- On an ESP32-P4 Wi-Fi is another chip behind a bus, with memory of its own.

The price is the few seconds Wi-Fi needs to join when the cable goes.

## When a cable does not help

A link and an address are all ESPHome looks at. `network_way.h` holds what else counts:

| What | Noticed by | Then |
| --- | --- | --- |
| The cable is out, or gives no address | ESPHome | Wi-Fi at once; the cable is listened to |
| Its router no longer answers | Home Assistant is gone or words find no answer, then five large pings, twice (`link_guard.h`) | Wi-Fi; the router is asked again after 1, 2, 4, 8, then every 10 minutes, while Wi-Fi goes on |
| Home Assistant never comes over it | 90 seconds without it since the cable took over | Wi-Fi; the cable gets another chance after 10 minutes, then half as often each time, up to 12 hours |
| Home Assistant does not come over Wi-Fi either | 2 minutes | the cable again, and twice the patience next time |

Home Assistant that was there over the cable and goes is no reason to leave it: it is restarting. A cable that
made way is switched off, so the screen cannot see that it was pulled out; the next look at it, within those
minutes, does.

The rules are free of ESPHome, and `tests/test_network_way.cpp` runs them through days of a house: a router that dies, a
power cut, a network without Home Assistant.

ESP-IDF forgets every name server whenever one of the two asks for an address, also those of the network that works, and
ESPHome asks for one every 15 seconds while no cable is in (esphome/esphome#19805, repaired in ESPHome 2026.12.3).
`network_way.cpp` puts them back at once.

When the cable takes over, the screen says goodbye to Home Assistant before Wi-Fi goes, so that Home Assistant looks for
the new address right away: it is back within a few seconds. A cable that is pulled out leaves no time for that. The
screen is on Wi-Fi some ten seconds later, but Home Assistant only gives up on the old address after a minute or so, and
until then the tiles do not work.

## A board with a port

The three boards above share `packages/hardware/parts/esp32p4-ip101.yaml`. For another chip, a hardware file includes
`packages/features/ethernet.yaml` and names the chip as ESPHome's
[`ethernet:`](https://esphome.io/components/ethernet.html) does. Any chip ESPHome knows will do, also one on an SPI bus
or with a gigabit; the speed on the glass is what the cable agreed on.

On an ESP32-P4 the port's transmit pin is GPIO35, the BOOT key. Such a board includes
`packages/features/ethernet-key.yaml` instead of `standby-key.yaml`: the pin is the port's while a cable has a link, and
the key's without one (`network_way.cpp`).

A board like this has `ethernet` in `boards.json`. Before the port was built in, its owner added it in the Override YAML
(GitHub #497). That block may stay, but ESPHome adds the two lists under `network: priority:` together and refuses a
network named twice, so the app turns that part of the Override YAML into a comment before a build
(`Sidecars.drop_network_order`). Someone who builds without the app removes those lines.
