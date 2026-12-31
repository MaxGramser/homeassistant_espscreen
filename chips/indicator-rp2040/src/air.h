#pragma once
// The air sensors of a SenseCAP Indicator, read by the RP2040 they hang on (docs/SECOND_CHIP.md, "The sensors"): the
// SCD41 (CO2) and the SGP40 (volatile organic compounds) inside a D1S and a D1Pro, and the AHT20 (temperature and
// humidity) that lies loose in their box and goes into the port for I2C.
//
// Which of them there are is found out, not told: one that is not there is asked for again every few seconds, so the
// loose sensor may go in and out while the screen runs.
//
// What it does not know: who asks for the readings (main.cpp).
#include <cstddef>
#include <cstdint>

namespace air {

void setup();
// Every turn of the main loop: at most one word with one sensor, a millisecond or two on the bus.
void loop();
// The payload of a READINGS frame (chip_protocol.h) into `out`, which holds READINGS_SIZE bytes.
void readings(uint8_t *out);

}  // namespace air
