# Lanbon L8, 2.8 inch wall switch, 240 × 320 (experimental)

The **Lanbon L8** is an 86 × 86 mm EU wall switch with a touch screen: a 240 x 320 **ST7789** panel with **FT6336**
capacitive touch, on an **ESP32-WROVER-B** (ESP32-D0WD, 8 MB flash, 8 MB PSRAM), with its own mains power supply.
It comes as the L8-HS (three relays), the L8-HD (a dimmer), the L8-HB (a boiler relay) and the L8-HT (a thermostat).
The board file drives the screen, the touch and the backlight, which all models share; the relays, the dimmer, the
mood light and the energy counter are each model's own and stay out of it (see [The switch itself](#the-switch-itself)).

The board is **experimental**: an L8-HS (PCB V1.15) runs it, and the glass checks of docs/ADDING_A_BOARD.md passed on
it, standing up and lying down: the picture upright, a tap at the outer edge of each corner tile, a page swipe from
the edge, the colours, standby dimming and waking on a tap. Other PCB revisions and the other models have not been
tried. If you have one, [tell others how it went](https://tessera-maxgramser.on-forge.com/community/share?type=installation&board=lanbonl8).

## Install

The first flash goes over a USB-serial adapter on the 12-pin header where the panel plugs onto its mains base. No
soldering is needed: push thin solid-core wire (from an Ethernet cable) into the header; Dupont wires are too thick.

1. Switch the mains off and take the panel off its base. Never connect the adapter while the panel sits on a live base.
2. Wire the header, as labelled on the PCB (V1.15):

   | Header | Top row | Bottom row |
   | --- | --- | --- |
   | 1 | GND | K1 |
   | 2 | K2 | BP |
   | 3 | K3 | HUMI |
   | 4 | 5V | 3V3 |
   | 5 | TX | CF |
   | 6 | RX | IO0 |

   Adapter GND to GND, adapter 5V to 5V (the adapter must give enough current: the screen lights up), adapter RX to
   TX, adapter TX to RX. Hold IO0 on GND while the panel powers up: the board has no reset pin, so that power-up is
   what starts flash mode.
3. In Tessera Screen Manager, choose **Lanbon · 2.8 inch** (L8) in **New screen** and install over USB, or choose
   **Download** and flash the factory image with ESPHome Web or esptool. Take IO0 off GND and power the panel up again.

From then on the screen updates over Wi-Fi. Keep a copy of the factory firmware first if you may want it back:
`esptool read-flash 0 0x800000 l8-factory.bin` while the panel is in flash mode.

The remote package is `packages/lanbonl8.yaml`; the checkout entry is `checkout/lanbonl8.yaml`. Both combine
`packages/core.yaml` with `packages/boards/lanbonl8.yaml`.

## Layout and capabilities

- Standing up, as it hangs on a wall: 240 x 320, one column of four cells (two by four is the most it takes).
  Lying down: 320 x 240, two columns of three, like the CYD.
- The compact look at 143 dpi, the CYD's own glass size and density.
- Capacitive touch: no calibration. Pages change with a swipe inward from the left or right edge.
- The backlight is a PWM pin (GPIO5): dimming, standby, night and an alert's flashes work.
- 8 MB of flash: the large icons and the Wi-Fi hotspot's QR code. A unit first flashed with ESPHome's 4 MB table
  (any plain ESPHome install without `flash_size: 8MB`) is refused the larger Tessera image over the air: flash it
  over USB once, or write the 8 MB partition table first with `esphome upload --partition-table`.
- PSRAM: the firmware's self test runs on the board.
- No standby key: GPIO0, the BOOT pin on other boards, is the touch panel's clock line here.

## Pins

| Part | Pins |
| --- | --- |
| SPI bus (display) | CLK GPIO19, MOSI GPIO23, MISO GPIO25 |
| Display (ST7789, ESPHome model `LANBON-L8`) | CS GPIO22, DC GPIO21, reset GPIO18 |
| Touch (FT6336, I2C) | SDA GPIO4, SCL GPIO0 |
| Backlight | GPIO5 |
| Relays (L8-HS) | GPIO12, GPIO14, GPIO27 |

## The switch itself

The relays are the model's, so a screen's own **Override YAML** adds them (··· → Override YAML). For the three-gang
L8-HS:

```yaml
switch:
  - platform: gpio
    id: relay_1
    name: Relay 1
    pin:
      number: GPIO12
      ignore_strapping_warning: true   # MTDI: the relay output stays low at boot
    restore_mode: RESTORE_DEFAULT_OFF
  - platform: gpio
    id: relay_2
    name: Relay 2
    pin: GPIO14
    restore_mode: RESTORE_DEFAULT_OFF
  - platform: gpio
    id: relay_3
    name: Relay 3
    pin: GPIO27
    restore_mode: RESTORE_DEFAULT_OFF
```

They are then switches in Home Assistant, and tiles like any other.

## Not supported yet

- The mood light: older units drive RGB LEDs on GPIO26, GPIO32 and GPIO33, newer ones an addressable strip on GPIO26.
- The energy counter (CF), the dimmer of the L8-HD and the thermostat of the L8-HT.
- PCB V1.17 carries a Tuya chip besides the ESP32; Tessera ignores it.
