// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_sd_files.cpp -o /tmp/test_sd_files && /tmp/test_sd_files
// The SD card as the screen's code asks for it (sd_files.h): paths and names, and a question that goes with its owner.
#include "../components/smart_display/sd_files.h"
#include <cassert>
#include <cstring>

using namespace sd_files;

struct FakeSlot : Slot {
  State now = State::READY;
  std::vector<std::shared_ptr<Job>> jobs;
  State state() override { return now; }
  uint32_t mounts() const override { return 1; }
  void submit(std::shared_ptr<Job> job) override { jobs.push_back(std::move(job)); }
  // As the slot's loop does: never for a question that was dropped.
  void answer(Outcome outcome) {
    auto job = jobs.front();
    jobs.erase(jobs.begin());
    job->outcome = outcome;
    if (!job->dropped && job->done) { const auto done = job->done; done(*job); }
  }
};

int main() {
  assert(path_ok("/") && path_ok("/photos") && path_ok("/photos/a b (1).JPG") && path_ok("/été/día.jpg"));
  for (const char *bad : {"", "photos", "/../x", "/a/../b", "/a/./b", "/a//b", "//a", "/a\\b", "/a:b", "/a\nb", "/a*"}) assert(!path_ok(bad));
  assert(!path_ok("/" + std::string(255, 'a')) && path_ok("/" + std::string(254, 'a')));
  assert(address("/a.jpg") == "sd:/a.jpg" && is_address("sd:/a.jpg") && !is_address("https://a/sd:/x") && !is_address("sd"));
  assert(path_of("sd:/a.jpg") == "/a.jpg" && path_of("cover:x").empty());
  assert(hidden("._IMG_1.jpg") && hidden(".Trashes") && !hidden("IMG_1.jpg"));
  assert(ends_with("A.JPG", {"jpg"}) && ends_with("a.jpeg", {"jpg", ".JPEG"}) && ends_with("x", {}) && !ends_with("jpg", {"jpg"}));
  assert(!ends_with("a.jpg.txt", {"jpg"}) && !ends_with("a.jp", {"jpg"}));

  // A board without a slot: refused at once, nothing is kept waiting.
  int heard = 0;
  {
    Folder folder;
    assert(state() == State::NO_SLOT && !folder.open("/", {}, false, [&](bool) { ++heard; }) && !folder.busy());
  }
  FakeSlot fake;
  slot = &fake;
  assert(state() == State::READY);
  {
    Folder folder;
    assert(!folder.open("no path", {}, false, [&](bool) { ++heard; }) && fake.jobs.empty());
    bool ok = false;
    assert(folder.open("/photos", {"jpg"}, true, [&](bool o) { ok = o; ++heard; }) && folder.busy());
    fake.jobs[0]->entries.push_back({roomy::Text("a.jpg"), 5, false});
    fake.answer(Outcome::DONE);
    assert(ok && heard == 1 && !folder.busy() && folder.entries().size() == 1);
    // Asked again before the answer: only the last one is heard.
    folder.open("/one", {}, false, [&](bool) { heard += 100; });
    folder.open("/two", {}, false, [&](bool) { ++heard; });
    fake.answer(Outcome::DONE);
    fake.answer(Outcome::MISSING);
    assert(heard == 2 && folder.entries().empty());
  }
  // Its owner went while it was on its way: nobody is called.
  {
    auto folder = std::make_unique<Folder>();
    folder->open("/photos", {}, false, [&](bool) { heard += 100; });
    folder.reset();
    assert(fake.jobs[0]->dropped);
    fake.answer(Outcome::DONE);
    assert(heard == 2);
  }
  // The owner goes in its own call.
  {
    auto *folder = new Folder();
    folder->open("/photos", {}, false, [&](bool) { delete folder; ++heard; });
    fake.answer(Outcome::DONE);
    assert(heard == 3);
  }
  {
    File file;
    assert(file.read("/list.txt", [&](bool ok) { assert(ok); ++heard; }, size_t(50) << 20));
    assert(fake.jobs[0]->most == READ_MAX);
    fake.jobs[0]->data = static_cast<uint8_t *>(roomy::allocate(3));
    std::memcpy(fake.jobs[0]->data, "ab", 3);
    fake.jobs[0]->size = 2;
    fake.answer(Outcome::DONE);
    assert(heard == 4 && file.size() == 2 && !std::memcmp(file.data(), "ab", 2));
    file.read("/gone", [&](bool ok) { assert(!ok); ++heard; });
    fake.answer(Outcome::MISSING);
    assert(heard == 5 && !file.data() && file.size() == 0);
  }
  // What did not come is not asked for again, until another card is in, or a minute later when only the memory was short.
  {
    Missed<int> missed;
    missed.add("broken", 1, 7, false, 1000);
    missed.add("short", 1, 8, true, 1000);
    assert(*missed.find("broken", 1, 900000) == 7 && !missed.find("broken", 2, 1001) && !missed.find("other", 1, 1001));
    assert(*missed.find("short", 1, 1000 + Missed<int>::AGAIN_MS - 1) == 8 && !missed.find("short", 1, 1000 + Missed<int>::AGAIN_MS));
    missed.add("short", 1, 9, false, 70000);  // and now it is broken
    assert(*missed.find("short", 1, 900000) == 9 && missed.size() == 2);
    missed.forget("short");
    assert(!missed.find("short", 1, 70001) && missed.size() == 1);
    missed.add("late", 1, 5, true, UINT32_MAX - 10);  // the clock starts over in between
    assert(missed.find("late", 1, 5) && !missed.find("late", 1, Missed<int>::AGAIN_MS));
    for (int i = 0; i < 100; ++i) missed.add(std::to_string(i), 1, i, false, 0);
    assert(missed.size() == Missed<int>::MOST && !missed.find("broken", 1, 1) && *missed.find("99", 1, 1) == 99);
  }
  return 0;
}
