# LCDWIKI ES3C28P, 2.8 inch, new

The LCDWIKI ES3C28P is a 2.8-inch 240 x 320 IPS board: an ILI9341V panel over SPI, FT6336G capacitive touch over I2C, an ES8311 audio codec with onboard MEMS microphone and FM8002E speaker amplifier, a WS2812 RGB status LED, LiPo battery monitoring, and an ESP32-S3 with 16 MB flash and 8 MB octal PSRAM.

## Install

Update Tessera Screen Manager and choose **LCDWIKI · 2.8 inch, ES3C28P** in **New screen**. Follow Easy setup to create a profile with its own name, Wi-Fi references and unique API/OTA keys, then flash it over USB or download the firmware for ESPHome Web.

The remote package is `packages/es3c28p.yaml` and the checkout entry is `checkout/es3c28p.yaml`. Both combine `packages/core.yaml` with the board file `packages/boards/es3c28p.yaml`.

## Layout and capabilities

Lying down 320 x 240, three columns of two cells; standing up 240 x 320, two columns of three. The standard look at 100 dpi. The backlight is a PWM pin (`GPIO45`): brightness is a percentage, and standby, night mode, Sleep, Wake and alert flashes are enabled.

The FT6336G touch panel reports pixels over I2C (`0x38`) and is read through its interrupt line (`GPIO17`). Audio input and output (`ts_microphone` and `ts_speaker_out`) are provided by the ES8311 codec (`0x18`) over I2S, with the speaker amplifier enabled via `GPIO1` (active-LOW). Battery voltage (`GPIO9`) and percentage are calibrated to a 3000 mAh LiPo discharge curve, accompanied by a template binary sensor for charging detection (`> 4.18 V`).

## Hardware references

| Part | Pins |
| --- | --- |
| Display (ILI9341V, SPI) | CLK `GPIO12`, MOSI `GPIO11`, MISO `GPIO13`, CS `GPIO10`, DC `GPIO46` |
| Backlight | `GPIO45` (PWM) |
| Touch (FT6336G, I2C `0x38`) | SDA `GPIO16`, SCL `GPIO15`, interrupt `GPIO17` |
| Audio (ES8311, I2C `0x18` & I2S) | MCLK `GPIO4`, BCLK `GPIO5`, LRCLK `GPIO7`, DOUT `GPIO8`, DIN `GPIO6` |
| Speaker amplifier (FM8002E) | Enable `GPIO1` (active-LOW) |
| Status LED (WS2812) | `GPIO42` |
| Battery ADC | `GPIO9` (voltage divider `2.03x`) |
