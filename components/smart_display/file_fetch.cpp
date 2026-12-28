// A file downloaded beside the main loop: the queue, the task and its socket (file_fetch.h says why and what).
//
// One download at a time. The main loop starts it (tick) and hands its answer over (tick); the task only reads the
// socket into a buffer in PSRAM, and writes `state` DONE last (release/acquire), so everything the main loop reads it
// reads after that, and everything the task reads was written before the task was made.
#include "file_fetch.h"
#ifdef SCREEN_PICTURES
#include <atomic>
#include <cerrno>
#include <cstring>
#include <deque>
#include <sys/socket.h>
#include <unistd.h>
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "http_get.h"
#include "roomy.h"
#ifdef USE_ESP32
#include "psram_task.h"
#else
#include <thread>
#endif

namespace file_fetch {

static const char *const TAG = "file";
constexpr uint32_t RECV_MS = 4000;    // a chunk that does not come in this long ends the download
constexpr uint32_t WHOLE_MS = 10000;  // and a file that takes longer than this altogether
constexpr size_t CHUNK = 4096;
constexpr size_t HEAD_MAX = 4096;
constexpr uint32_t STACK_BYTES = 6144;  // a socket and a chunk; the body goes to PSRAM

enum State : int { IDLE = 0, LOADING = 1, DONE = 2 };

struct Job {
  std::string url;
  size_t most = 0;
  Done done;
};

static std::deque<Job> waiting;  // the main loop's alone
static Job running;
static std::atomic<int> state{IDLE};
// Written by the task before DONE.
static uint8_t *result = nullptr;
static size_t result_size = 0;
static bool result_ok = false;
static uint32_t started = 0;
#ifdef USE_ESP32
static psram_task::Task task;
#endif

// The file as it comes: the head first, then its bytes into a room of their own. What it is not given back as (`done`)
// goes again with it.
class Body {
 public:
  explicit Body(const char *path) : path_(path) {}
  ~Body() {
    if (this->data) roomy::release(this->data);
  }
  // The next bytes of the answer. False where the file cannot be taken.
  bool take(const uint8_t *data, size_t size);
  // Every byte is here: as many as the head said, or, where it said nothing, at the end of the answer.
  bool whole(bool ended) const {
    return this->answer_.complete && (this->answer_.has_length ? this->size == this->answer_.content_length : ended);
  }
  bool begun() const { return this->answer_.complete; }
  uint8_t *data = nullptr;
  size_t size = 0;

 protected:
  bool begin_();
  bool add_(const uint8_t *data, size_t size);
  const char *path_;
  roomy::Text head_;
  http_get::Head answer_;
  size_t room_ = 0;
};

bool Body::take(const uint8_t *data, size_t size) {
  if (this->answer_.complete) return this->add_(data, size);
  this->head_.append(reinterpret_cast<const char *>(data), size);
  this->answer_ = http_get::parse_head(this->head_.data(), this->head_.size());
  if (!this->answer_.complete) {
    if (this->head_.size() <= HEAD_MAX) return true;
    ESP_LOGW(TAG, "no file in the answer");
    return false;
  }
  if (!this->begin_()) return false;
  return this->add_(reinterpret_cast<const uint8_t *>(this->head_.data()) + this->answer_.length,
                    this->head_.size() - this->answer_.length);
}

// The head is whole: what it promises, and the room for it.
bool Body::begin_() {
  const auto &a = this->answer_;
  if (a.status != 200) {
    ESP_LOGW(TAG, "HTTP %d for %s", a.status, this->path_);
    return false;
  }
  if (a.has_length && a.content_length > running.most) {
    ESP_LOGW(TAG, "%s is %u bytes, more than the %u allowed", this->path_, (unsigned) a.content_length,
             (unsigned) running.most);
    return false;
  }
  this->room_ = a.has_length ? a.content_length : running.most;
  this->data = static_cast<uint8_t *>(roomy::allocate(this->room_ ? this->room_ : 1));
  if (!this->data) ESP_LOGW(TAG, "no memory for %u bytes", (unsigned) this->room_);
  return this->data != nullptr;
}

bool Body::add_(const uint8_t *data, size_t size) {
  if (this->size + size > this->room_) {
    ESP_LOGW(TAG, "%s is larger than the %u allowed", this->path_, (unsigned) this->room_);
    return false;
  }
  std::memcpy(this->data + this->size, data, size);
  this->size += size;
  return true;
}

// Reads the answer into `body`, to its last byte or the end of the connection. False where it cannot be had.
static bool read_body(int fd, uint8_t *chunk, Body &body) {
  while (!body.whole(false)) {
    if (esphome::millis() - started > WHOLE_MS) {
      ESP_LOGW(TAG, "took too long");
      return false;
    }
    const auto n = recv(fd, chunk, CHUNK, 0);
    if (n == 0) break;
    if (n < 0) {
      if (errno == EINTR) continue;
      ESP_LOGW(TAG, "the download stopped (%d)", errno);
      return false;
    }
    if (!body.take(chunk, static_cast<size_t>(n))) return false;
  }
  return true;
}

static void download() {
  const http_get::Address a = http_get::split(running.url);
  if (!a.ok) {
    ESP_LOGW(TAG, "not a link: %s", running.url.c_str());
    return;
  }
  const int fd = http_get::connect_to(a, RECV_MS);
  if (fd < 0) {
    ESP_LOGW(TAG, "no connection to %s:%u", a.host.c_str(), a.port);
    return;
  }
  const char *const path = a.path.c_str();
  Body body(path);
  auto *chunk = static_cast<uint8_t *>(roomy::allocate(CHUNK));
  bool read = false;
  if (!chunk) ESP_LOGW(TAG, "no memory for the download");
  else if (!http_get::send_all(fd, "GET " + a.path + " HTTP/1.1\r\nHost: " + a.host + ":" + std::to_string(a.port) +
                                       "\r\nConnection: close\r\n\r\n"))
    ESP_LOGW(TAG, "the request did not go out");
  else read = read_body(fd, chunk, body);
  close(fd);
  if (chunk) roomy::release(chunk);
  if (!read) return;
  if (!body.whole(true)) {
    if (body.begun()) ESP_LOGW(TAG, "%s broke off at %u bytes", path, (unsigned) body.size);
    return;
  }
  result = body.data;
  result_size = body.size;
  result_ok = true;
  body.data = nullptr;  // the main loop's now
  ESP_LOGI(TAG, "%s: %u bytes in %u ms", path, (unsigned) result_size, (unsigned) (esphome::millis() - started));
}

static void task_main(void *) {
  download();
#ifdef USE_ESP32
  const bool in_psram = psram_task::in_psram(task);
#endif
  state.store(DONE, std::memory_order_release);
#ifdef USE_ESP32
  psram_task::finish(in_psram);
#endif
}

static void start_next() {
  if (waiting.empty() || state.load(std::memory_order_acquire) != IDLE) return;
  running = std::move(waiting.front());
  waiting.pop_front();
  result = nullptr;
  result_size = 0;
  result_ok = false;
  started = esphome::millis();
  state.store(LOADING, std::memory_order_release);
#ifdef USE_ESP32
  if (!psram_task::start(task, task_main, "file", STACK_BYTES, nullptr, 1, tskNO_AFFINITY)) {
    ESP_LOGW(TAG, "no task for the download");
    state.store(DONE, std::memory_order_release);  // tick reports the failure
  }
#else
  std::thread(task_main, nullptr).detach();
#endif
}

bool get(const std::string &url, size_t most, Done done) {
  if (!http_get::split(url).ok || most == 0) return false;
  waiting.push_back(Job{url, most, std::move(done)});
  start_next();
  return true;
}

void tick() {
  if (state.load(std::memory_order_acquire) == DONE) {
#ifdef USE_ESP32
    psram_task::reap(task);
#endif
    Job job = std::move(running);
    uint8_t *data = result;
    const size_t size = result_size;
    const bool ok = result_ok;
    result = nullptr;
    state.store(IDLE, std::memory_order_release);
    if (job.done) job.done(ok, ok ? data : nullptr, ok ? size : 0);
    else if (data) roomy::release(data);
  }
  start_next();
}

}  // namespace file_fetch

#else
namespace file_fetch {
bool get(const std::string &, size_t, Done) { return false; }
void tick() {}
}  // namespace file_fetch
#endif
