# GSL3680 touch for the JC8012P4A1 V3

The GSL3680 touch driver of kvj/esphome (`esphome/components/gsl3680` at `dca6f3eed895ee03b894a7d172855c919ee7eda1`,
an ESPHome fork, license alongside), for the Guition JC8012P4A1 V3 alone (`packages/hardware/guition-jc8012p4a1.yaml`,
`platform: gsl3680_v3`). It is a separate name so that no other board picks it up: the first JC8012P4A1 keeps ESPHome's
own `gsl3670`.

Why: on the V3, ESPHome 2026.9.0's `gsl3670` loads the touch firmware without an I2C error and then never reports a
touch, with or without a pull-up on the interrupt pin (GitHub #52). This driver is the one the community configurations
for the V3 run, and touch works there. It differs from ESPHome's in how it starts the chip: longer reset pulses, a check
that the chip answers before the firmware goes in and one that it runs after, no second reset once the firmware is
loaded, and Silead's own point tracking (`gsl_point_id.cpp`) on every read. The firmware table in
`gsl3680_firmware.h` is the same as the one ESPHome's `gsl3670` loads for this board.

It differs from kvj's copy in `gsl3680.cpp`: `mark_failed(LOG_STR(...))` for the current ESPHome API, the watchdog fed
while the firmware loads, and the touch report read as its count (byte 0) and up to five points, where kvj read four
bytes as the count and only two points. The first finger is reported whenever there is one. And in how the chip starts:

## The start

Some chips took their firmware without an error and never ran it: `Read RAM: 0, 0, 0, 0` in the log, and no touch until
the screen had been off power (GitHub #52). So there are two ways to start the chip, and 0xb0 reading `5a5a5a5a` says
whether one worked:

1. **The first try is the start this driver always had**, step for step. A screen whose touch works keeps it.
2. **The second and third are that of jtenniswood/espcontrol** (pull request 2171, October 2026, under the same
   licence), which its reporter and its maintainer confirmed on a V3:
   - The finger count, 3, goes to register 0x80, as in Linux's `silead.c`. The first way writes 1 to 0x88, as the
     vendor's code. AgentDeck found the same on a JC8012P4A1 with an ESP32-P4 rev 1.3: with the address right, 0xb0
     said 5a5a5a5a for the first time.
   - The reset pin comes before the count is set, and not again after it.
   - A firmware page is chosen with four bytes, not one: some chips acknowledge one byte and stay on their page.
   - The firmware is read back before the chip starts, for the log alone. A chip may refuse that, or read a word back
     differently, and run well.

Each try gives the chip 300 ms to say that it runs, where it had 30. The log says at which try it started
(`GSL3680 touchscreen: running, started at try 1`).

`tests/test_gsl3680_start.py` runs this driver against a chip that is played. Nobody on the project has seen the second
way on the glass of a V2 or a V3 yet (2026-12-29).

`gsl_point_id.cpp` is Silead's code from the Linux driver (GPL-2.0 or later, header in the file).

It goes away when ESPHome's own `gsl3670` works on the V3: then the hardware file goes back to `platform: gsl3670` with
`model: GUITION-JC8012P4A1`. Read on 2026-11-28: ESPHome 2026.11.1's `gsl3670` starts the chip as 2026.9.0's did (the
same order of steps, the same reset pulses of 1 ms low and 5 ms high through its new `pulse_reset` helper, no check
that the chip answers), so nothing says it works there now. What decides is a V3's glass: a build with
`platform: gsl3670` and a finger on it.
