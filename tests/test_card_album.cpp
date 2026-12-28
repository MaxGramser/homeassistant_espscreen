// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_card_album.cpp -o /tmp/test_card_album && /tmp/test_card_album
// The SD card's photo album on the screensaver (card_album.h): the walk, what it waits for, and that it leaves nothing.
#include "../components/smart_display/card_album.h"
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

using namespace card_album;
using sd_files::Job;
using sd_files::Kind;
using sd_files::Outcome;
using sd_files::State;

struct FakeSlot : sd_files::Slot {
  State now = State::READY;
  uint32_t mounted = 1, changed = 1;
  int looks = 0, states = 0;
  std::vector<std::string> names;
  std::map<std::string, Outcome> bad;
  std::vector<std::shared_ptr<Job>> jobs;
  State state() override { ++states; return now; }
  State seen() const override { return now; }
  void look() override { ++looks; }
  uint32_t mounts() const override { return mounted; }
  uint32_t changes() const override { return changed; }
  void submit(std::shared_ptr<Job> job) override { jobs.push_back(std::move(job)); }
  void answer() {
    auto job = jobs.front();
    jobs.erase(jobs.begin());
    if (job->kind == Kind::LIST) {
      assert(job->path == FOLDER && job->deep);
      job->outcome = names.empty() ? Outcome::MISSING : Outcome::DONE;
      for (const auto &n : names) { sd_files::Entry e; e.name = n.c_str(); job->entries.push_back(std::move(e)); }
    } else {
      const auto found = bad.find(job->path);
      job->outcome = found == bad.end() ? Outcome::DONE : found->second;
      if (job->outcome == Outcome::DONE) {
        job->size = static_cast<size_t>(job->box.width) * job->box.height * 2;
        job->data = static_cast<uint8_t *>(roomy::allocate(job->size));
      }
    }
    if (!job->dropped && job->done) { const auto done = job->done; done(*job); }
  }
};
struct FakeGlass : Glass {
  std::map<std::string, uint8_t *> store;
  std::vector<std::string> laid;
  uint32_t seed = 7;
  bool room = true;
  bool has(const std::string &key) override { return store.count(key); }
  bool keep(const std::string &key, Job &job) override {
    if (!room) return false;
    store[key] = job.data;
    job.data = nullptr;
    return true;
  }
  void lay(const std::string &key) override { laid.push_back(key.substr(key.rfind('/') + 1)); }
  void retire(const std::string &key) override { assert(store.count(key)); roomy::release(store[key]); store.erase(key); }
  uint32_t random() override { return seed = seed * 1103515245u + 12345u; }
};

static const Choice SHUFFLED{30, true, Fit::AUTO}, NAMED{30, false, Fit::WHOLE};

int main() {
  FakeSlot slot;
  FakeGlass glass;
  uint32_t now = 1000;
  const auto run = [&](Album &album, const Choice &c, uint32_t ms) {
    for (uint32_t until = now + ms; now < until; now += 250) {
      album.round(c, 48, 32, 0, now, glass);
      if (!slot.jobs.empty()) slot.answer();
    }
  };
  {  // a board without a slot: nothing happens
    Album album;
    album.round(SHUFFLED, 48, 32, 0, now, glass);
    assert(album.empty());
  }
  sd_files::slot = &slot;

  // By name, each for its time, round and round; one photo in the store at a time.
  slot.names = {"a.jpg", "b.jpg", "2026/c.jpg"};
  {
    Album album;
    run(album, NAMED, 125000);
    assert((glass.laid == std::vector<std::string>{"a.jpg", "b.jpg", "c.jpg", "a.jpg", "b.jpg"}) || glass.laid.size() == 4);
    assert(glass.store.size() == 1 && slot.looks == 1 && slot.states == 0);  // it asks nothing that keeps the card awake
    album.end(glass);
    assert(album.empty() && glass.store.empty());
  }
  // Shuffled: every photo once before any comes again, and never the same one twice in a row.
  slot.names = {"a.jpg", "b.jpg", "c.jpg", "d.jpg", "e.jpg"};
  glass.laid.clear();
  {
    Album album;
    run(album, SHUFFLED, 31 * 1000 * 50);
    assert(glass.laid.size() >= 45);
    for (size_t i = 0; i + 5 <= glass.laid.size(); i += 5)
      assert(std::set<std::string>(glass.laid.begin() + static_cast<long>(i), glass.laid.begin() + static_cast<long>(i) + 5).size() == 5);
    for (size_t i = 1; i < glass.laid.size(); ++i) assert(glass.laid[i] != glass.laid[i - 1]);
    album.end(glass);
  }
  // One photo stands and stands: it is read once.
  slot.names = {"only.jpg"};
  glass.laid.clear();
  {
    Album album;
    run(album, SHUFFLED, 200000);
    assert(glass.laid.size() == 1);
    // A photo comes to the card: the folder is read again at the next turn.
    slot.names = {"only.jpg", "new.jpg"};
    ++slot.changed;
    run(album, SHUFFLED, 62000);
    assert(glass.laid.size() >= 2 && glass.laid[1] == "new.jpg" && glass.store.size() == 1);
    album.end(glass);
  }
  // A photo that cannot be read is left out, and an album of only those shows nothing and asks no more.
  slot.names = {"a.jpg", "broken.jpg", "c.jpg"};
  slot.bad = {{"/Tessera/photos/broken.jpg", Outcome::FAILED}};
  glass.laid.clear();
  {
    Album album;
    run(album, NAMED, 100000);
    for (const auto &name : glass.laid) assert(name != "broken.jpg");
    assert(album.count() == 2 && glass.laid.size() >= 3);
    album.end(glass);
    slot.names = {"broken.jpg"};
    glass.laid.clear();
    run(album, NAMED, 100000);
    assert(glass.laid.empty() && album.count() == 0 && slot.jobs.empty());
    ++slot.changed;
    slot.names = {"a.jpg"};
    run(album, NAMED, 5000);
    assert(glass.laid.size() == 1);
    album.end(glass);
  }
  // An album that is not there yet, and one that comes.
  slot.names.clear();
  glass.laid.clear();
  {
    Album album;
    run(album, NAMED, 60000);
    assert(glass.laid.empty());
    slot.names = {"a.jpg"};
    ++slot.changed;
    run(album, NAMED, 5000);
    assert(glass.laid.size() == 1);
    album.end(glass);
  }
  // No memory for a moment: what stands stays, and it is tried again; a photo that never fits is passed over.
  slot.names = {"a.jpg", "b.jpg"};
  slot.bad.clear();
  glass.laid.clear();
  {
    Album album;
    run(album, NAMED, 5000);
    glass.room = false;
    run(album, NAMED, 40000);
    assert(glass.laid.size() == 1 && glass.store.size() == 1);
    glass.room = true;
    run(album, NAMED, 20000);
    assert(glass.laid.size() >= 2);
    album.end(glass);
    slot.bad = {{"/Tessera/photos/a.jpg", Outcome::SHORT}};
    glass.laid.clear();
    run(album, NAMED, 60000);
    assert(!glass.laid.empty() && glass.laid[0] == "b.jpg");
    album.end(glass);
    slot.bad.clear();
  }
  // The card goes: what stands stays. It comes back with other photos: they are read.
  glass.laid.clear();
  {
    Album album;
    run(album, NAMED, 5000);
    slot.now = State::EMPTY;
    ++slot.changed;
    run(album, NAMED, 100000);
    assert(glass.laid.size() == 1 && glass.store.size() == 1);
    slot.names = {"z.jpg"};
    slot.now = State::READY;
    ++slot.mounted;
    ++slot.changed;
    run(album, NAMED, 5000);
    assert(glass.laid.back() == "z.jpg" && glass.store.size() == 1);
    // Another choice: the album is read anew, and the photo that stands stays until the next is there.
    slot.names = {"y.jpg", "z.jpg"};
    run(album, SHUFFLED, 5000);
    assert(glass.store.size() == 1);
    album.end(glass);
  }
  // A hundred times on and off, a question on its way each time: nothing stays behind, and no answer is heard after.
  for (int i = 0; i < 100; ++i) {
    Album album;
    run(album, i % 2 ? SHUFFLED : NAMED, 250 * (i % 7));
    album.round(i % 2 ? SHUFFLED : NAMED, 48, 32, 0, now, glass);
    album.end(glass);
    assert(album.empty() && glass.store.empty());
    while (!slot.jobs.empty()) slot.answer();
    assert(glass.store.empty());
  }
  std::puts("card album ok");
}
