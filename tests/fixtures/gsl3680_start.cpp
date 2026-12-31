// The start of components/gsl3680_v3 against a touch chip that is played: tests/test_gsl3680_start.py builds and runs it.
// Adapted from jtenniswood/espcontrol, tests/firmware/gsl3680_startup_test.cpp (pull request 2171).
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace esphome {
template<class... Args> void log(const char *, const char *, Args...) {}
#define ESP_LOGD(...) esphome::log(__VA_ARGS__)
#define ESP_LOGI(...) esphome::log(__VA_ARGS__)
#define ESP_LOGW(...) esphome::log(__VA_ARGS__)
#define ESP_LOGE(...) esphome::log(__VA_ARGS__)
#define ESP_LOGV(...) esphome::log(__VA_ARGS__)
#define ESP_LOGCONFIG(...) esphome::log(__VA_ARGS__)
#define LOG_STR(value) value
unsigned elapsed = 0;
// Everything the driver does to the chip, in order, when GSL_TRACE is set: to lay two drivers side by side.
const bool tracing = std::getenv("GSL_TRACE") != nullptr;
#define trace(...) do { if (esphome::tracing) std::printf(__VA_ARGS__); } while (0)
void delay(unsigned ms) { elapsed += ms; trace("wait %u\n", ms); }
struct Application { unsigned feeds = 0; void feed_wdt() { ++feeds; } } App;
namespace gpio {
enum Flags { FLAG_OUTPUT = 1, FLAG_INPUT = 2, FLAG_PULLUP = 4, INTERRUPT_FALLING_EDGE = 8 };
}
struct InternalGPIOPin {
    void pin_mode(int) {}
    void setup() {}
    void digital_write(bool);
};
namespace touchscreen {
struct Display {
    unsigned get_native_height() { return 1280; }
    unsigned get_native_width() { return 800; }
};
struct Touchscreen {
    virtual ~Touchscreen() = default;
    virtual void setup() {}
    virtual void dump_config() {}
    virtual void update_touches() {}
    bool swap_x_y_ = false, failed = false, attached = false;
    int x_raw_min_ = 0, y_raw_min_ = 0, x_raw_max_ = 0, y_raw_max_ = 0;
    Display display;
    Display *get_display() { return &display; }
    void mark_failed(const char *) { failed = true; }
    bool is_failed() const { return failed; }
    void attach_interrupt_(InternalGPIOPin *, int) { attached = true; }
    void add_raw_touch_position_(int, int, int) {}
};
}
namespace i2c {
enum ErrorCode { ERROR_OK = 0, ERROR_NOT_ACKNOWLEDGED = 2, ERROR_TIMEOUT = 3, ERROR_UNKNOWN = 6 };
// Which start the chip that is played takes. A page it does not take is acknowledged all the same, as the real ones do.
enum class Takes { BOTH, FIRST_WAY, SECOND_WAY };
struct Bus {
    std::map<uint32_t, std::array<uint8_t, 128>> ram;
    std::array<uint8_t, 4> page_register{};
    uint32_t page = 0;
    Takes takes = Takes::BOTH;
    unsigned count = 0, uploads = 0, verified = 0, starts = 0, status_reads = 0;
    unsigned ready_after = 0, ready_at = 0;
    bool reads_differently = false, read_error = false, write_error = false;
    bool never_ready = false, started = false, ram_unavailable = false;
    bool holds_firmware();
    bool runs() {
        if (!started || never_ready || elapsed < ready_at || !holds_firmware()) return false;
        if (takes == Takes::FIRST_WAY) return count == 0;
        return takes == Takes::BOTH || count == 3;
    }
    ErrorCode write(uint8_t reg, const uint8_t *data, size_t len) {
        trace("write %02x", reg);
        for (size_t i = 0; i < len; i++) trace(" %02x", data[i]);
        trace("\n");
        if (write_error) return ERROR_TIMEOUT;
        if (reg == 0xf0) {
            if (len == 4) std::memcpy(page_register.data(), data, 4);
            if (len == 1 ? takes == Takes::SECOND_WAY : takes == Takes::FIRST_WAY) return ERROR_OK;
            page = data[0];
            for (size_t i = 1; i < len; i++) page |= uint32_t(data[i]) << (8 * i);
        } else if (reg == 0x80) {
            count = data[0];
        } else if (reg == 0xe0) {
            if (data[0] == 0x88) {
                started = false;
            } else if (data[0] == 0 && uploads > 0) {
                ++starts;
                started = true;
                ready_at = elapsed + ready_after;
            }
        } else if (reg < 0x80 && len == 4) {
            std::memcpy(ram[page].data() + reg, data, 4);
            ++uploads;
        }
        return ERROR_OK;
    }
    ErrorCode read(uint8_t reg, uint8_t *data, size_t len) {
        trace("read %02x %u\n", reg, unsigned(len));
        if (read_error) return ERROR_TIMEOUT;
        std::memset(data, 0, len);
        if (reg == 0xf0) std::memcpy(data, page_register.data(), len);
        else if (reg == 0xb0) {
            ++status_reads;
            if (runs()) std::memset(data, 0x5a, len);
        } else if (reg < 0x80) {
            if (ram_unavailable) return ERROR_NOT_ACKNOWLEDGED;
            assert(len == 4);
            ++verified;
            std::memcpy(data, ram[page].data() + reg, len);
            if (reads_differently) data[0] ^= 1;
        }
        return ERROR_OK;
    }
};
Bus *bus = nullptr;
struct I2CDevice {
    ErrorCode write_register(uint8_t reg, const uint8_t *data, size_t len) {
        return bus->write(reg, data, len);
    }
    ErrorCode read_register(uint8_t reg, uint8_t *data, size_t len) {
        return bus->read(reg, data, len);
    }
};
}
void InternalGPIOPin::digital_write(bool high) {
    trace("reset pin %d\n", int(high));
    if (!high && i2c::bus != nullptr) {
        i2c::bus->count = 0;
        i2c::bus->uploads = 0;
        i2c::bus->started = false;
        i2c::bus->ram.clear();
    }
}
}

#include "driver.cpp"

bool esphome::i2c::Bus::holds_firmware() {
    uint32_t at = 0;
    for (const auto &word : esphome::gsl3680::GSLX680_FW) {
        if (word.offset == 0xf0) { at = word.val; continue; }
        uint8_t expected[4];
        for (int i = 0; i < 4; i++) expected[i] = uint8_t(word.val >> (8 * i));
        if (std::memcmp(ram[at].data() + word.offset, expected, 4) != 0) return false;
    }
    return true;
}
unsigned int gsl_mask_tiaoping() { return 0; }
void gsl_alg_id_main(gsl_touch_info *) {}
void gsl_DataInit(unsigned int *) {}

struct Fixture {
    esphome::i2c::Bus bus;
    esphome::InternalGPIOPin reset, interrupt;
    esphome::gsl3680::GSL3680 driver;
    Fixture() {
        esphome::elapsed = 0;
        esphome::App.feeds = 0;
        esphome::i2c::bus = &bus;
        driver.set_reset_pin(&reset);
        driver.set_interrupt_pin(&interrupt);
    }
};

int main() {
    using esphome::i2c::Takes;
    unsigned words = 0;
    for (const auto &word : esphome::gsl3680::GSLX680_FW) if (word.offset != 0xf0) ++words;
    // A chip that runs on the start every screen had: it gets that one, once, and is never read back.
    for (Takes takes : {Takes::BOTH, Takes::FIRST_WAY}) {
        Fixture f;
        f.bus.takes = takes;
        f.driver.setup();
        if (esphome::tracing) return 0;
        assert(!f.driver.failed && f.driver.attached);
        assert(f.bus.starts == 1 && f.bus.status_reads == 1);
        assert(f.bus.verified == 0 && f.bus.count == 0);
    }
    // One that took it and never ran (GitHub #52) starts at the second try. What it reads back decides nothing: not
    // when it refuses to be read, and not when a word comes back differently.
    for (int reads : {0, 1, 2}) {
        Fixture f;
        f.bus.takes = Takes::SECOND_WAY;
        f.bus.ram_unavailable = reads == 1;
        f.bus.reads_differently = reads == 2;
        f.driver.setup();
        assert(!f.driver.failed && f.driver.attached);
        assert(f.bus.starts == 2 && f.bus.count == 3);
        assert(f.bus.verified == (reads == 1 ? 0 : words));
        assert(reads == 1 || esphome::App.feeds > 100);  // the watchdog, while every page is read back
    }
    // One that needs longer than the 30 ms it had until then still starts at the first try.
    {
        Fixture f;
        f.bus.ready_after = 150;
        f.driver.setup();
        assert(!f.driver.failed && f.driver.attached);
        assert(f.bus.starts == 1 && f.bus.status_reads > 1);
    }
    // One that never runs is given up after three tries.
    {
        Fixture f;
        f.bus.never_ready = true;
        f.driver.setup();
        assert(f.driver.failed && !f.driver.attached);
        assert(f.bus.starts == 3 && f.bus.status_reads == 30);
        assert(esphome::elapsed < 3000);
    }
    // And one that does not answer is never started.
    for (bool write : {false, true}) {
        Fixture f;
        f.bus.read_error = !write;
        f.bus.write_error = write;
        f.driver.setup();
        assert(f.driver.failed && !f.driver.attached);
        assert(f.bus.starts == 0);
    }
    std::puts("GSL3680 startup checks passed");
}
