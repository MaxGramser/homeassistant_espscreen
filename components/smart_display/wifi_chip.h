// The Wi-Fi co-processor of an ESP32-P4 screen: an ESP32-C6 on SDIO through esp_hosted (hardware/esp32p4-c6.yaml,
// hardware/m5stack-tab5.yaml).
//
// A restart is a whole-system reset. On the P4, ESP-IDF's esp_restart() resets only the two CPUs, the DMAs, the flash
// bus and the crypto blocks (esp_restart_noos in esp_system/port/soc/esp32p4/system_internal.c), not the SDIO host the
// C6 hangs on. Now and then that link came out of a restart stuck: "ESP-Hosted link not yet up",
// "sdmmc_host_wait_for_event returned 0x107", "sdio_read_task: Failed to read data - -1 838860 838860" (a packet
// length read as 0xCCCCC, espressif/esp-hosted-mcu #240), esp_hosted restarted the P4 after 13 s with the same CPU
// reset, and so on until the power went off; the bootloader's rollback to the previous firmware looped the same way,
// safe mode included. On the bench Guition V3 about one restart in five did that (2026-10-26); holding the C6 itself in
// reset for ten seconds at every start did not help once it was stuck, and a hardware reset of the P4 always did. An
// M5Stack Tab5 elsewhere showed the same, and every restart through esp_rom_software_reset_system() cured it
// (SimmoDev/homedeck #8, some 2000 restarts).
// So a shutdown handler, registered before anything else and so run after every other one, ends every esp_restart()
// (an update, ESPHome's restart, esp_hosted's own after a failed link) in that reset of the whole digital system. A
// crash still restarts the CPUs only (ESP-IDF's panic path calls no handler); a link it leaves stuck costs one more
// start, which esp_hosted's restart then ends in the whole reset.
//
// A scan it refuses. A C6 whose firmware is older than ESP-Hosted 2.12.0 joins the network it has stored by itself the
// moment the station starts ("Disable auto connect upon sta mode started", its changelog), and while it is at that
// ESP-IDF refuses a scan (ESP_ERR_WIFI_STATE). ESPHome's start_scanning() does not look at that answer and waits 31
// seconds for the end of a scan that never began, its API closing every connection meanwhile though the screen answers
// a ping; then it leaves the C6's connection and makes its own, which looked like a second restart from outside. So
// the scan ends the C6's attempt when it is refused and asks again (scan_or_leave, on esp_wifi_scan_start by a linker
// wrap, p4_build.WIFI_CHIP_WRAPS). Measured on a CrowPanel Advanced 5 with a C6 on 2.3.0 (2026-12-15): Home Assistant
// is back 12 seconds after a restart instead of 43.
//
// Its firmware. The C6 keeps its own, which flashing the P4 never changes. firmware() asks it once, with Wi-Fi up, logs
// it and gives it to the "Wi-Fi co-processor" sensor (hardware/esp32p4-core.yaml), which the troubleshooting report
// reads, so the reports tell which C6 firmwares the screens out there run.
// Its tests: tests/test_wifi_chip.cpp and tests/test_wifi_chip.py.
#pragma once

#include <string>

namespace wifi_chip {

// What the co-processor runs, "ESP-Hosted 2.3.2 (host 2.12.12)"; "unknown" while Wi-Fi is not up yet, and on a screen
// without one. The first call with Wi-Fi connected asks the C6 (one RPC over the link); every later one gives that.
std::string firmware();

// Asks for a scan; while the C6 refuses it for an attempt of its own (`refused` is that answer), `leave` ends the
// attempt and the scan is asked again, three times at most. With Wi-Fi `up` the connection is the screen's own (a scan
// for a better access point) and is never left. Pure (tests/test_wifi_chip.cpp); gives the last answer.
constexpr int SCAN_AGAIN = 3;
template <typename Scan, typename Leave>
int scan_or_leave(bool up, int refused, Scan &&scan, Leave &&leave) {
  int answer = scan();
  for (int i = 0; i < SCAN_AGAIN && !up && answer == refused; ++i) {
    leave();
    answer = scan();
  }
  return answer;
}

// firmware()'s rule, pure (tests/test_wifi_chip.cpp proves it on a PC): never asked before Wi-Fi is up, since the
// question goes over the link Wi-Fi brings up, and never again once it answered. `up` says whether Wi-Fi is connected,
// `ask` asks the C6 and returns its words.
struct FirmwareOnce {
  std::string told;
  int asked = 0;
  template <typename Up, typename Ask>
  std::string get(Up &&up, Ask &&ask) {
    if (!told.empty()) return told;
    if (!up()) return "unknown";
    ++asked;
    told = ask();
    return told;
  }
};

}  // namespace wifi_chip
