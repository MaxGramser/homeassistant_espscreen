// A picture downloaded beside the main loop: the task and its socket (picture_fetch.h says why and what).
//
// One task per download, made when a load starts and gone when it ends; the main loop never waits for it. The task
// talks to the add-on over a plain socket (lwIP on the ESP32, the system's on a host render): a GET, the answer's head,
// then the BMP's bytes straight into the pixels LVGL draws. Everything the main loop reads of a slot it reads in
// tick(), after the task has written `state` DONE (release/acquire), and everything the task reads was written before
// the task was made. The picture's buffer is written in place when the size is the one on the glass (a camera's next
// frame, as online_image did it), and into a new one otherwise, which tick() swaps in: a widget that drew the old one
// is told about the new size by the slot's `done`, as it always was.
// Its test: tests/test_picture_fetch.cpp.
#include "picture_fetch.h"
#include "picture_engine.h"
#include "picture_store.h"
// Only a board with pictures builds this (SCREEN_PICTURES, packages/features/camera.yaml): the CYD keeps its flash.
#ifdef SCREEN_PICTURES
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef USE_ESP32
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "psram_task.h"
#else
#include <thread>
#endif

namespace picture_fetch {
static const char *const TAG = "picture";
constexpr uint32_t RECV_MS = 4000;    // a chunk that does not come in this long ends the download
constexpr uint32_t WHOLE_MS = 30000;  // and a picture that takes longer than this altogether
constexpr size_t CHUNK = 8192;        // what one recv takes at most
constexpr size_t HEAD_MAX = 4096;     // an answer's head larger than this is no picture
constexpr uint32_t SLOW_MS = 2000;    // a picture that took longer says where the time went
// The task's stack: a socket, the head, a row of a BMP, and on a P4 the decode of a whole JPEG (the hardware decoder's
// driver and the PPA's, picture_engine_p4.cpp). 6 KB from the days of BMP alone left 61 bytes unused on a reTerminal
// D1001 (2026-10-24, a cover of 1.5 KB), and the stack's canary turns an overflow into a restart; 10 KB, in PSRAM
// (psram_task.h), costs no internal RAM. The least a task ever left is logged (task_main).
constexpr uint32_t STACK_BYTES = 10240;

enum State : int { IDLE = 0, LOADING = 1, DONE = 2 };

struct Slot {
  explicit Slot(const char *n) : name(n) {}
  const char *name;
#ifdef USE_ESP32
  psram_task::Task task;  // the download's task, its stack in PSRAM: tick deletes it once done (psram_task.h)
#endif
  Done done;
  std::string url, etag;  // the link on the glass (or on its way) and the ETag the add-on gave for it
  // The picture LVGL draws.
  lv_image_dsc_t dsc{};
  uint16_t *pixels = nullptr;
  size_t bytes = 0;
  // The download: the main loop's side.
  std::atomic<int> state{IDLE};
  std::atomic<bool> cancel{false};
  bool free_after = false;   // released while loading: the picture goes once the task has ended
  bool has_pending = false;  // a load asked for while one ran: it follows
  std::string pending;
  std::string pending_etag;  // the ETag it was asked with (load with an ETag)
  bool pending_has_etag = false;
  // What the task was given, and what it gives back (written before `state` becomes DONE).
  std::string task_url, task_etag;
  uint32_t started = 0;
  // Its way, in ms after `started`: connected, its first bytes, all of it, and decoded (a JPEG, in the glass's turn).
  uint32_t connected_ms = 0, first_ms = 0, body_ms = 0, decoded_ms = 0;
  uint32_t waited_ms = 0, held_ms = 0;  // of the decoding: its wait for the glass, then its hold of it
  bool ok = false, cached = false;
  int status = 0;
  size_t received = 0;
  uint16_t *fresh = nullptr;  // a buffer of a new size, or null when the task wrote in place
  size_t fresh_bytes = 0;
  int fresh_w = 0, fresh_h = 0, fresh_stride = 0;  // stride: pixels a row (a JPEG's are whole MCUs)
  std::string fresh_etag;
};

static Slot slots[3] = {Slot("camera"), Slot("alert"), Slot("live")};
Slot &full() { return slots[0]; }
Slot &thumb() { return slots[1]; }
Slot &live() { return slots[2]; }

// Pixels and the read buffer take PSRAM first (roomy.h): only this file's code reads them, never a DMA.

// ---- the task ----
// Pixels of a new size for the slot, which tick() swaps in.
static void hand_in(Slot &slot, uint16_t *pixels, size_t bytes, int w, int h, int stride) {
  slot.fresh = pixels;
  slot.fresh_bytes = bytes;
  slot.fresh_w = w;
  slot.fresh_h = h;
  slot.fresh_stride = stride;
}

// Where a BMP's rows go: in place where the picture on the glass has that size (its rows without the padding a JPEG's
// whole MCUs leave), else into a buffer of its own.
static uint16_t *pixels_for(Slot &slot, int width, int height) {
  const size_t needed = picture_store::bytes_of(width, height);  // what the store books for it
  if (slot.pixels && slot.bytes == needed && slot.dsc.header.stride == static_cast<uint32_t>(width) * 2)
    return slot.pixels;
  auto *pixels = static_cast<uint16_t *>(roomy::allocate(needed));
  if (!pixels) {
    ESP_LOGW(TAG, "%s: no memory for %dx%d", slot.name, width, height);
    return nullptr;
  }
  hand_in(slot, pixels, needed, width, height, width);
  return pixels;
}

// One download, from the link to pixels: run() does it all and leaves in the slot how it went (`ok`, `cached`).
class Download {
 public:
  explicit Download(Slot &slot)
      : slot_(slot), decoder_([&slot](int width, int height) { return pixels_for(slot, width, height); }) {}
  ~Download() {
    this->hang_up_();
    if (this->jpeg_.buffer) roomy::release(this->jpeg_.buffer);
  }
  void run() {
    if (!this->ask_() || !this->chunk_made_()) return;
    Step step = Step::MORE;
    while (step == Step::MORE && !this->cancelled_()) step = this->read_();
    this->hang_up_();
    this->slot_.body_ms = this->slot_.decoded_ms = this->since_();
    if (step != Step::FAILED && !this->slot_.cached) this->finish_();
  }

 private:
  // After a chunk: on to the next, the picture is all here (or the add-on closed the link), or it will not come.
  enum class Step { MORE, ENDED, FAILED };
  // What the body is, from its first bytes on: a BMP is decoded row by row as it comes, a JPEG (a P4) gathered whole.
  enum class Body { UNKNOWN, BMP, JPEG };

  uint32_t since_() const { return esphome::millis() - this->slot_.started; }
  bool cancelled_() const { return this->slot_.cancel.load(std::memory_order_relaxed); }

  // The connection and its chunk given back: before the decoding, which may wait for the glass.
  void hang_up_() {
    if (this->fd_ >= 0) close(this->fd_);
    if (this->chunk_) roomy::release(this->chunk_);
    this->fd_ = -1;
    this->chunk_ = nullptr;
  }

  // The link opened and the picture asked for.
  bool ask_() {
    const char *name = this->slot_.name;
    const Address a = split(this->slot_.task_url);
    if (!a.ok) {
      ESP_LOGW(TAG, "%s: not a link: %s", name, this->slot_.task_url.c_str());
      return false;
    }
    this->fd_ = connect_to(a, RECV_MS);
    if (this->fd_ < 0) {
      ESP_LOGW(TAG, "%s: no connection to %s:%u", name, a.host.c_str(), a.port);
      return false;
    }
    this->slot_.connected_ms = this->since_();
    // A P4 takes JPEG as well (picture_engine::JPEG); the app answers with the format the question named first.
    std::string request =
        "GET " + a.path + " HTTP/1.1\r\nHost: " + a.host + ":" + std::to_string(a.port) +
        (picture_engine::JPEG ? "\r\nAccept: image/jpeg,image/bmp,*/*;q=0.8" : "\r\nAccept: image/bmp,*/*;q=0.8") +
        "\r\nConnection: close\r\n";
    if (!this->slot_.task_etag.empty()) request += "If-None-Match: " + this->slot_.task_etag + "\r\n";
    request += "\r\n";
    if (send_all(this->fd_, request)) return true;
    ESP_LOGW(TAG, "%s: the request did not go out", name);
    return false;
  }

  bool chunk_made_() {
    this->chunk_ = static_cast<uint8_t *>(roomy::allocate(CHUNK));
    if (!this->chunk_) ESP_LOGW(TAG, "%s: no memory for the download", this->slot_.name);
    this->head_.reserve(1024);
    return this->chunk_ != nullptr;
  }

  // The next chunk of the answer: its head first, then the picture.
  Step read_() {
    const char *name = this->slot_.name;
    if (this->since_() > WHOLE_MS) {
      ESP_LOGW(TAG, "%s: took too long", name);
      return Step::FAILED;
    }
    const auto n = recv(this->fd_, this->chunk_, CHUNK, 0);
    if (n < 0) {
      if (errno == EINTR) return Step::MORE;
      ESP_LOGW(TAG, "%s: the download stopped (%d)", name, errno);
      return Step::FAILED;
    }
    if (n == 0) return Step::ENDED;
    if (this->slot_.received == 0) this->slot_.first_ms = this->since_();
    this->slot_.received += static_cast<size_t>(n);
    if (this->answer_.complete) return this->take_(this->chunk_, static_cast<size_t>(n));
    this->head_.append(reinterpret_cast<const char *>(this->chunk_), static_cast<size_t>(n));
    return this->take_head_();
  }

  // The head, once it is whole; the picture's first bytes come behind it in the same chunk.
  Step take_head_() {
    const char *name = this->slot_.name;
    this->answer_ = parse_head(this->head_.data(), this->head_.size());
    if (!this->answer_.complete) {
      if (this->head_.size() <= HEAD_MAX) return Step::MORE;
      ESP_LOGW(TAG, "%s: no picture in the answer", name);
      return Step::FAILED;
    }
    this->slot_.status = this->answer_.status;
    if (this->answer_.status == 304) {
      this->slot_.cached = this->slot_.ok = true;
      return Step::ENDED;
    }
    if (this->answer_.status != 200) {
      ESP_LOGW(TAG, "%s: HTTP %d", name, this->answer_.status);
      return Step::FAILED;
    }
    this->slot_.fresh_etag = this->answer_.etag;
    return this->take_(reinterpret_cast<const uint8_t *>(this->head_.data()) + this->answer_.length,
                       this->head_.size() - this->answer_.length);
  }

  // `size` bytes of the picture itself.
  Step take_(const uint8_t *data, size_t size) {
    this->received_ += size;
    if (size && this->body_ == Body::UNKNOWN && !this->begin_(data, size)) return Step::FAILED;
    if (this->body_ == Body::JPEG) {
      this->jpeg_.feed(data, size);
      return this->jpeg_.done() ? Step::ENDED : Step::MORE;
    }
    if (size && !this->decoder_.feed(data, size)) {
      ESP_LOGW(TAG, "%s: not a picture this screen shows", this->slot_.name);
      return Step::FAILED;
    }
    const bool whole = this->answer_.has_length && this->received_ >= this->answer_.content_length;
    return this->decoder_.done() || whole ? Step::ENDED : Step::MORE;
  }

  bool begin_(const uint8_t *data, size_t size) {
    this->body_ = picture_engine::JPEG && picture_jpeg::is_jpeg(data, size) ? Body::JPEG : Body::BMP;
    if (this->body_ == Body::BMP ||
        this->jpeg_.start(this->answer_.has_length, this->answer_.content_length, picture_engine::input))
      return true;
    ESP_LOGW(TAG, "%s: a JPEG of %u bytes this screen cannot take", this->slot_.name,
             (unsigned) this->answer_.content_length);
    return false;
  }

  // What came is a picture, or it ended early.
  void finish_() {
    if (this->body_ == Body::JPEG) {
      if (this->jpeg_.done()) this->decode_jpeg_();
      else if (!this->cancelled_())
        ESP_LOGW(TAG, "%s: the JPEG ended early (%u of %u bytes)", this->slot_.name, (unsigned) this->jpeg_.have,
                 (unsigned) this->jpeg_.want);
    } else if (this->decoder_.done()) {
      this->slot_.ok = true;
    } else if (!this->cancelled_()) {
      ESP_LOGW(TAG, "%s: the picture ended early (%d of %d rows)", this->slot_.name, this->decoder_.rows(),
               this->decoder_.bmp().height);
    }
  }

  // The whole JPEG at once, in hardware (picture_engine::decode), into a buffer of its own.
  void decode_jpeg_() {
    picture_engine::Still still;
    uint8_t *pixels = picture_engine::decode(this->jpeg_.buffer, this->jpeg_.have, still);
    this->slot_.decoded_ms = this->since_();
    this->slot_.waited_ms = still.waited_ms;
    this->slot_.held_ms = still.held_ms;
    if (!pixels) {
      ESP_LOGW(TAG, "%s: the JPEG could not be decoded", this->slot_.name);
      return;
    }
    auto *shown = reinterpret_cast<uint16_t *>(pixels);
    // Shown at its own size (the rows and columns past it, made to fill whole MCUs, lie unseen in the stride), with
    // its places' corners exact again (jpeg_notes).
    picture_jpeg::JpegNotes notes;
    if (picture_jpeg::jpeg_notes(this->jpeg_.buffer, this->jpeg_.have, notes)) {
      if (notes.width <= still.w && notes.height <= still.h) {
        still.w = notes.width;
        still.h = notes.height;
      }
      for (const auto &corner : notes.corners)
        picture_jpeg::mask_corners(shown, still.stride, still.w, still.h, corner);
    }
    hand_in(this->slot_, shown, still.bytes, still.w, still.h, still.stride);
    this->slot_.ok = true;
  }

  Slot &slot_;
  int fd_ = -1;
  uint8_t *chunk_ = nullptr;
  roomy::Text head_;
  Head answer_;
  size_t received_ = 0;  // of the picture itself
  Body body_ = Body::UNKNOWN;
  Decoder decoder_;
  Gather jpeg_;
};

static void task_main(void *arg) {
  auto &slot = *static_cast<Slot *>(arg);
  Download(slot).run();
#ifdef USE_ESP32
  // The least of the stack any download left unused, logged as it falls: the margin STACK_BYTES really has.
  static std::atomic<unsigned> least{~0u};
  const unsigned stack_left = uxTaskGetStackHighWaterMark(nullptr);
  unsigned was = least.load(std::memory_order_relaxed);
  while (stack_left < was && !least.compare_exchange_weak(was, stack_left, std::memory_order_relaxed)) {}
  if (stack_left < was && stack_left < 2048)
    ESP_LOGW(TAG, "%s: a download left %u of the task's %u bytes of stack unused, the least so far", slot.name,
             stack_left, (unsigned) STACK_BYTES);
  else if (stack_left < was)
    ESP_LOGI(TAG, "%s: a download left %u of the task's %u bytes of stack unused, the least so far", slot.name,
             stack_left, (unsigned) STACK_BYTES);
#endif
#ifdef USE_ESP32
  const bool in_psram = psram_task::in_psram(slot.task);  // read before DONE: the slot's next download follows it
#endif
  slot.state.store(DONE, std::memory_order_release);
#ifdef USE_ESP32
  psram_task::finish(in_psram);
#endif
}

static void start(Slot &slot) {
  slot.cancel.store(false);
  slot.free_after = false;
  slot.ok = slot.cached = false;
  slot.status = 0;
  slot.received = 0;
  slot.connected_ms = slot.first_ms = slot.body_ms = slot.decoded_ms = slot.waited_ms = slot.held_ms = 0;
  slot.fresh = nullptr;
  slot.fresh_bytes = 0;
  slot.fresh_w = slot.fresh_h = slot.fresh_stride = 0;
  slot.fresh_etag.clear();
  slot.task_url = slot.url;
  slot.task_etag = slot.etag;
  slot.started = esphome::millis();
  slot.state.store(LOADING, std::memory_order_release);
#ifdef USE_ESP32
  if (!psram_task::start(slot.task, task_main, "picture", STACK_BYTES, &slot, 1, tskNO_AFFINITY)) {
    ESP_LOGW(TAG, "%s: no task for the download", slot.name);
    slot.state.store(DONE, std::memory_order_release);  // tick reports the failure
  }
#else
  std::thread(task_main, &slot).detach();
#endif
}

// ---- the main loop's side ----
void bind(Slot &slot, Done done) { slot.done = std::move(done); }
bool loading(const Slot &slot) { return slot.state.load(std::memory_order_acquire) != IDLE; }

static void load_with(Slot &slot, const std::string &url, const std::string *etag) {
  if (slot.state.load(std::memory_order_acquire) != IDLE) {
    // One at a time: this one follows the one on its way (a cancelled one ends at its next chunk).
    slot.pending = url;
    slot.has_pending = true;
    slot.pending_has_etag = etag != nullptr;
    slot.pending_etag = etag ? *etag : std::string();
    return;
  }
  // A new link: the ETag was the old one's, unless the owner names the one of a picture it has.
  if (url != slot.url) {
    slot.url = url;
    slot.etag = etag ? *etag : std::string();
  } else if (etag && !etag->empty()) slot.etag = *etag;
  if (picture_engine::JPEG) picture_engine::ready();  // the decoder for a JPEG, made on the main loop
  ESP_LOGD(TAG, "%s: loading %s", slot.name, url.c_str());
  start(slot);
}

void load(Slot &slot, const std::string &url) { load_with(slot, url, nullptr); }
void load(Slot &slot, const std::string &url, const std::string &etag) { load_with(slot, url, &etag); }
std::string etag(const Slot &slot) { return slot.etag; }

static void forget_picture(Slot &slot) {
  if (slot.pixels) roomy::release(slot.pixels);
  slot.pixels = nullptr;
  slot.bytes = 0;
  slot.dsc.data = nullptr;
  slot.dsc.data_size = 0;
  slot.dsc.header.w = slot.dsc.header.h = 0;
  slot.etag.clear();  // without the picture, "unchanged" would be an answer without one
}

void release(Slot &slot) {
  if (slot.state.load(std::memory_order_acquire) != IDLE) {
    slot.cancel.store(true);
    slot.free_after = true;
    slot.has_pending = false;
    return;
  }
  forget_picture(slot);
}

void hand_over(Slot &slot) {
  slot.pixels = nullptr;
  slot.bytes = 0;
  slot.dsc.data = nullptr;
  slot.dsc.data_size = 0;
  slot.dsc.header.w = slot.dsc.header.h = 0;
}

lv_image_dsc_t *source(Slot &slot) { return &slot.dsc; }

static void take_over(Slot &slot) {
  const bool cancelled = slot.cancel.load();
  if (slot.fresh && !slot.ok) {
    // A picture that did not come whole: the one on the glass stays.
    roomy::release(slot.fresh);
    slot.fresh = nullptr;
  }
  if (slot.fresh) {
    if (slot.pixels) roomy::release(slot.pixels);
    slot.pixels = slot.fresh;
    slot.bytes = slot.fresh_bytes;
    slot.fresh = nullptr;
    slot.dsc.header.w = static_cast<uint32_t>(slot.fresh_w);
    slot.dsc.header.h = static_cast<uint32_t>(slot.fresh_h);
    slot.dsc.header.stride = static_cast<uint32_t>(slot.fresh_stride) * 2;
    slot.dsc.header.cf = LV_COLOR_FORMAT_RGB565;
#ifdef LV_IMAGE_HEADER_MAGIC
    slot.dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
#endif
    slot.dsc.data_size = slot.bytes;
    slot.dsc.data = reinterpret_cast<const uint8_t *>(slot.pixels);
  }
  if (slot.ok && !slot.cached) slot.etag = slot.fresh_etag;
  const uint32_t took = esphome::millis() - slot.started;
  // A JPEG is decoded once it is all here (a BMP row by row as it comes): its decode is what lies past the body.
  if (slot.ok && slot.decoded_ms > slot.body_ms)
    ESP_LOGI(TAG, "%s: loaded, %u bytes in %u ms, of which %u decoding a JPEG of %dx%d%s", slot.name,
             (unsigned) slot.received, (unsigned) took, (unsigned) (slot.decoded_ms - slot.body_ms), slot.fresh_w,
             slot.fresh_h, cancelled ? " (no longer wanted)" : "");
  else if (slot.ok)
    ESP_LOGI(TAG, "%s: %s, %u bytes in %u ms%s", slot.name, slot.cached ? "unchanged" : "loaded",
             (unsigned) slot.received, (unsigned) took, cancelled ? " (no longer wanted)" : "");
  if (took > SLOW_MS)
    ESP_LOGW(TAG,
             "%s: %u ms: connected after %u, its first bytes after %u, all of it after %u, decoded after %u (%u ms "
             "waiting for the glass, %u ms holding it)",
             slot.name, (unsigned) took, (unsigned) slot.connected_ms, (unsigned) slot.first_ms,
             (unsigned) slot.body_ms, (unsigned) slot.decoded_ms, (unsigned) slot.waited_ms, (unsigned) slot.held_ms);
  slot.state.store(IDLE, std::memory_order_release);
  if (cancelled) {
    slot.cancel.store(false);
    if (slot.free_after) forget_picture(slot);
    slot.free_after = false;
  } else if (slot.done) {
    slot.done(slot.ok, slot.cached);
  }
  if (slot.has_pending && slot.state.load() == IDLE) {
    slot.has_pending = false;
    load_with(slot, slot.pending, slot.pending_has_etag ? &slot.pending_etag : nullptr);
  }
}

void tick() {
  for (auto &slot : slots)
    if (slot.state.load(std::memory_order_acquire) == DONE) {
#ifdef USE_ESP32
      psram_task::reap(slot.task);  // its task deleted (a stack in PSRAM) before the slot's next download makes one
#endif
      take_over(slot);
    }
}
}  // namespace picture_fetch
#endif
