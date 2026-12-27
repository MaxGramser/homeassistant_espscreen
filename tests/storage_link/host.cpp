// The screen's side of the SD card (components/smart_display/storage_link.cpp) as a program on a PC: the real link, over
// real sockets, with a folder of this computer as the card. tests/test_storage_link.py builds it, gives it lines and runs
// the app's own service against it.
//
//   storage_link <folder> <mb>
//   in:  knock <url> | pull | insert | unreadable | extra <mb> | counting <ms> | bump | worn | nameless | swap <folder> | swap_after <files> <folder> | pull_at <bytes> | hold | go | record | memory | quit
//   out: event <state> <n>, and for `record` one line: record <state> <n> <fs> <mb> <free_mb>, or record none;
//        memory <bytes in use> <open files and sockets>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <iostream>
#include <mutex>
#include <poll.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif
#include <thread>
#include <unistd.h>
#include <utility>
#include "../../components/smart_display/sd_files.h"
#include "../../components/smart_display/storage_link.h"

namespace esphome {
// From the start of the program, as a screen's clock starts at its boot: a computer that has been up for 25 days has a
// steady clock past 2^31 ms, and a time "not set" (0) would then lie ahead of it.
uint32_t millis() {
  using namespace std::chrono;
  static const steady_clock::time_point start = steady_clock::now();
  return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now() - start).count());
}
uint32_t random_uint32() { return 0x5EED0000u ^ static_cast<uint32_t>(::getpid()); }  // another one each time it starts
}  // namespace esphome

using storage::Did;

static uint32_t fat_time(time_t at) {
  const tm *t = localtime(&at);
  return (static_cast<uint32_t>((t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday) << 16) |
         static_cast<uint32_t>(t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2);
}

// What this program holds: its heap (not in a build with a sanitizer, which has its own) and its file descriptors.
static size_t heap_in_use() {
#ifdef __APPLE__
  malloc_statistics_t all;
  malloc_zone_statistics(nullptr, &all);
  return all.size_in_use;
#else
  return mallinfo2().uordblks;
#endif
}
static int open_files() {
  int n = 0;
  for (int fd = 0; fd < 256; ++fd) {
    struct ::stat s;
    if (::fstat(fd, &s) == 0) ++n;
  }
  return n;
}

// A card as FatFs gives one, on a folder: every call fails as GONE once it was pulled, also for what was open.
struct FolderCard : storage::Volume, sd_files::Slot {
  std::string root;
  std::mutex one;  // the slot's task does one thing at a time
  std::atomic<sd_files::State> now{sd_files::State::READY};
  std::atomic<uint32_t> count{1}, came{1}, mb{0}, free_mb{0}, extra{0}, counting_until{0};
  bool worn = false, pulled = false;
  std::atomic<bool> held{false};  // a file's bytes wait, as on a card that is busy with a photo
  long pull_at = -1;
  FILE *file = nullptr;
  DIR *folder = nullptr;
  std::string folder_path;

  std::string real(const std::string &path) const { return path == "/" ? this->root : this->root + path; }
  Did gone() const { return this->pulled ? Did::GONE : Did::OK; }
  static Did why() { return errno == ENOENT || errno == ENOTDIR ? Did::MISSING : errno == EEXIST ? Did::EXISTS : Did::FAILED; }

  Did stat(const std::string &path, storage::Info &info) override {
    if (this->pulled) return Did::GONE;
    struct ::stat s;
    if (::stat(this->real(path).c_str(), &s) != 0) return why();
    info.folder = S_ISDIR(s.st_mode);
    info.size = info.folder ? 0 : static_cast<uint64_t>(s.st_size);
    info.time = fat_time(s.st_mtime);
    return Did::OK;
  }
  Did open(const std::string &path, bool write) override {
    this->close();
    if (this->pulled) return Did::GONE;
    this->file = std::fopen(this->real(path).c_str(), write ? "wxb" : "rb");
    this->worn_here = this->worn && path.find("/.part/") != std::string::npos && !write;
    return this->file ? Did::OK : why();
  }
  bool worn_here = false;
  Did read(uint8_t *to, size_t most, size_t &got) override {
    got = 0;
    if (this->pulled) return Did::GONE;
    if (!this->file) return Did::FAILED;
    got = std::fread(to, 1, most, this->file);
    if (this->worn_here && got) to[0] ^= 1;
    return std::ferror(this->file) ? Did::FAILED : Did::OK;
  }
  Did write(const uint8_t *from, size_t size) override {
    if (this->pulled) return Did::GONE;
    if (!this->file) return Did::FAILED;
    while (this->held) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (this->pull_at >= 0 && (this->pull_at -= static_cast<long>(size)) < 0) { this->pull_at = -1; this->pull(); return Did::GONE; }
    return std::fwrite(from, 1, size, this->file) == size ? Did::OK : Did::FULL;
  }
  Did close() override {
    const bool good = !this->file || std::fclose(this->file) == 0;
    this->file = nullptr;
    return this->pulled ? Did::GONE : good ? Did::OK : Did::FAILED;
  }
  Did open_folder(const std::string &path) override {
    this->close_folder();
    if (this->pulled) return Did::GONE;
    this->folder = ::opendir(this->real(path).c_str());
    this->folder_path = path;
    return this->folder ? Did::OK : why();
  }
  Did next(std::string &name, storage::Info &info) override {
    if (this->pulled) return Did::GONE;
    if (!this->folder) return Did::FAILED;
    while (const dirent *entry = ::readdir(this->folder)) {
      name = entry->d_name;
      if (name == "." || name == "..") continue;
      return this->stat((this->folder_path == "/" ? "" : this->folder_path) + "/" + name, info);
    }
    return Did::MISSING;
  }
  void close_folder() override {
    if (this->folder) ::closedir(this->folder);
    this->folder = nullptr;
  }
  Did make_folder(const std::string &path) override {
    if (this->pulled) return Did::GONE;
    if (::mkdir(this->real(path).c_str(), 0755) == 0 || errno == EEXIST) return Did::OK;
    return why();
  }
  Did rename(const std::string &from, const std::string &to) override {
    if (this->pulled) return Did::GONE;
    struct ::stat s;
    if (::stat(this->real(to).c_str(), &s) == 0) return Did::EXISTS;
    return std::rename(this->real(from).c_str(), this->real(to).c_str()) == 0 ? Did::OK : why();
  }
  Did remove(const std::string &path) override {
    if (this->pulled) return Did::GONE;
    if (this->nameless && path.find("nameless") != std::string::npos) return Did::MISSING;
    if (std::remove(this->real(path).c_str()) != 0) return why();
    if (this->swap_after > 0 && !--this->swap_after) this->swap_due = true;
    return Did::OK;
  }
  // Another card in the slot, between two pieces of work, as when a person is quick: the slot never said it was empty.
  void swap(const std::string &folder) {
    this->close();
    this->close_folder();
    this->root = folder;
    this->insert();
  }
  std::string other;  // the folder of the card that comes
  int swap_after = 0;  // after so many files that were removed
  bool swap_due = false, nameless = false;
  void changed() override {
    if (this->pulled) return;
    ++this->count;
    this->measure();
  }

  static uint64_t weigh(const std::string &path) {
    uint64_t all = 0;
    if (DIR *d = ::opendir(path.c_str())) {
      while (const dirent *entry = ::readdir(d)) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        struct ::stat s;
        if (::stat((path + "/" + name).c_str(), &s) != 0) continue;
        all += S_ISDIR(s.st_mode) ? weigh(path + "/" + name) : static_cast<uint64_t>(s.st_size);
      }
      ::closedir(d);
    }
    return all;
  }
  void measure() {
    const uint64_t used = this->extra + weigh(this->root) / 1048576;
    this->free_mb = used > this->mb ? 0 : static_cast<uint32_t>(this->mb - used);
  }
  void pull() {
    this->pulled = true;
    this->now = sd_files::State::EMPTY;
    ++this->count;
  }
  void insert() {
    this->pulled = false;
    ++this->came;
    ++this->count;
    this->measure();
    this->now = sd_files::State::READY;
  }

  // ---- the slot ----
  sd_files::State state() override { return this->now; }
  sd_files::State seen() const override { return this->now; }
  uint32_t mounts() const override { return this->came; }
  uint32_t changes() const override { return this->count; }
  void submit(std::shared_ptr<sd_files::Job>) override {}
  // Empty while the slot still counts the room, as after a card comes up.
  storage::Space space() const override {
    if (static_cast<int32_t>(this->counting_until - esphome::millis()) > 0) return {};
    return {this->mb, this->free_mb, true};
  }
  bool with(const std::function<void(storage::Volume &)> &work) override {
    std::lock_guard<std::mutex> hold(this->one);
    if (this->now != sd_files::State::READY) return false;
    work(*this);
    if (std::exchange(this->swap_due, false)) this->swap(this->other);
    return true;
  }
};

// The end of the program, with nothing taken apart: the link's task may still be at a job, as on a screen that loses its
// power, and the card it reads would be gone under it (a return from main destroys the statics first).
[[noreturn]] static void leave() { std::_Exit(0); }

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  static FolderCard card;
  card.root = argv[1];
  card.mb = static_cast<uint32_t>(std::stoul(argv[2]));
  card.measure();
  sd_files::slot = &card;
  storage_link::report = [](const char *state, uint32_t n) { std::cout << "event " << state << " " << n << std::endl; };
  std::string typed;
  for (;;) {
    storage_link::tick();
    pollfd in{0, POLLIN, 0};
    if (::poll(&in, 1, 2) <= 0) continue;
    char part[512];
    const auto n = ::read(0, part, sizeof part);
    if (n <= 0) leave();
    typed.append(part, static_cast<size_t>(n));
    for (size_t end; (end = typed.find('\n')) != std::string::npos; typed.erase(0, end + 1)) {
      const std::string line = typed.substr(0, end);
      const size_t space = line.find(' ');
      const std::string word = line.substr(0, space), rest = space == std::string::npos ? "" : line.substr(space + 1);
      if (word == "quit") leave();
      if (word == "knock") { storage_link::knock(rest); continue; }
      if (word == "record") {
        storage_link::Record r;
        if (!storage_link::record(r)) std::cout << "record none" << std::endl;
        else std::cout << "record " << r.state << " " << r.n << " " << (r.exfat ? "exfat" : "fat") << " " << r.mb << " " << r.free_mb << std::endl;
        continue;
      }
      if (word == "memory") { std::cout << "memory " << heap_in_use() << " " << open_files() << std::endl; continue; }
      if (word == "hold" || word == "go") { card.held = word == "hold"; continue; }
      std::lock_guard<std::mutex> hold(card.one);
      if (word == "pull") card.pull();
      else if (word == "insert") card.insert();
      else if (word == "unreadable") { card.pull(); card.now = sd_files::State::UNREADABLE; }
      else if (word == "extra") { card.extra = static_cast<uint32_t>(std::stoul(rest)); card.measure(); }
      else if (word == "bump") { ++card.count; card.measure(); }
      else if (word == "counting") { card.counting_until = esphome::millis() + static_cast<uint32_t>(std::stoul(rest)); ++card.came; ++card.count; }
      else if (word == "worn") card.worn = true;
      else if (word == "nameless") card.nameless = true;
      else if (word == "swap") card.swap(rest);
      else if (word == "swap_after") { card.swap_after = std::stoi(rest); card.other = rest.substr(rest.find(' ') + 1); }
      else if (word == "pull_at") card.pull_at = std::stol(rest);
      else return 3;
    }
  }
}
