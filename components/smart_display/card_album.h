#pragma once
// The photo album on the SD card as the screensaver shows it (docs/SCREENSAVER.md, "Photos from the SD card"): one
// photo after the other, each for as long as the person chose, shuffled without a repeat or by name.
//
// The screen walks the album itself, so the photos go on while the app, Home Assistant or the network is away. What
// stands stays on the glass until the next photo is read, and one photo is read at a time. A photo that cannot be read
// is left out; a moment without memory is waited for.
//
// What it knows: the questions of the SD card (sd_files.h) and the rules of the walk. What it does not: LVGL, the store
// of pictures, the dissolve: those are its Glass (card_photos_lvgl.h binds them). On the main loop.
//
// It never keeps the card awake: between two photos it asks the slot nothing.
//
// Proven by tests/test_card_album.cpp.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include "roomy.h"
#include "sd_files.h"

namespace card_album {

// The folder the app keeps the person's photos in (photo_album.py, docs/STORAGE.md).
constexpr char FOLDER[] = "/Tessera/photos";
// After a moment without memory, or a folder that could not be read, it waits this long; a photo that met no memory
// this often in a row is passed over for now.
constexpr uint32_t AGAIN_MS = 10000;
constexpr int SHORT_MOST = 3;

enum class Fit : uint8_t { AUTO, FILL, WHOLE };
// What the person chose (the app's `x.sd`); `every` 0 is no album at all.
struct Choice {
  uint16_t every = 0;  // seconds a photo stands
  bool shuffled = true;
  Fit fit = Fit::AUTO;
  bool on() const { return this->every != 0; }
  bool operator==(const Choice &o) const {
    return this->every == o.every && this->shuffled == o.shuffled && this->fit == o.fit;
  }
};

// Where the photos stand.
class Glass {
 public:
  virtual ~Glass() = default;
  virtual bool has(const std::string &key) = 0;  // the store holds this picture
  virtual bool keep(const std::string &key,
                    sd_files::Job &job) = 0;        // takes the pixels over (job.data), false without room
  virtual void lay(const std::string &key) = 0;     // on the glass now
  virtual void retire(const std::string &key) = 0;  // nobody shows it any more
  virtual uint32_t random() = 0;
};

class Album {
 public:
  // Each round of the pictures, while the album is on the glass. `width` x `height`: the photo's size, `ground` behind
  // one that stands whole.
  void round(const Choice &choice, int width, int height, uint32_t ground, uint32_t now, Glass &glass) {
    if (!sd_files::slot || !choice.on() || width <= 0 || height <= 0) return;
    if (!(choice == this->choice_)) {
      this->choice_ = choice;
      this->drop_();
      this->listed_ = false;
      this->wait_ = false;
    }
    this->width_ = width;
    this->height_ = height;
    this->ground_ = ground;
    if (!this->looked_) {
      this->looked_ = true;
      sd_files::slot->look();
    }
    // Without a card what stands stays: the app soon gives the glass to the next step.
    if (sd_files::slot->seen() != sd_files::State::READY) return;
    if (this->listed_ && sd_files::slot->mounts() != this->mounts_) {
      this->drop_();
      this->listed_ = false;
    }
    if (this->wait_ && now - this->waited_ < AGAIN_MS) return;
    this->wait_ = false;
    if (!this->listed_) return this->list_(now, glass);
    if (this->order_.empty()) {
      if (sd_files::slot->changes() != this->changes_) this->listed_ = false;
      return;
    }
    const std::string key = this->key_();
    if (key == this->standing_) {
      if (now - this->since_ >= static_cast<uint32_t>(choice.every) * 1000) this->next_(now, glass);
      return;
    }
    if (glass.has(key)) {
      const std::string before = std::exchange(this->standing_, key);
      this->standing_name_ = this->name_();
      this->since_ = now;
      this->short_ = 0;
      glass.lay(key);
      if (!before.empty()) glass.retire(before);
      return;
    }
    if (!this->job_) this->ask_(key, now, glass);
  }
  // The album leaves the glass: every question, the list and the photo go.
  void end(Glass &glass) {
    this->drop_();
    if (!this->standing_.empty()) glass.retire(this->standing_);
    *this = Album();
  }
  bool empty() const { return this->standing_.empty() && !this->folder_ && !this->job_; }
  size_t count() const { return this->order_.size(); }
  const std::string &standing() const { return this->standing_; }

  Album() = default;
  ~Album() { this->drop_(); }
  Album(const Album &) = delete;

 private:
  Album &operator=(Album &&) = default;

  void drop_() {
    if (this->job_) this->job_->dropped = true;
    this->job_.reset();
    this->folder_.reset();
  }
  void pause_(uint32_t now) {
    this->wait_ = true;
    this->waited_ = now;
  }
  void list_(uint32_t now, Glass &glass) {
    if (this->folder_ && this->folder_->busy()) return;
    this->mounts_ = sd_files::slot->mounts();
    this->changes_ = sd_files::slot->changes();
    this->order_.clear();
    this->folder_ = std::make_unique<sd_files::Folder>();
    if (!this->folder_->open(FOLDER, {"jpg", "jpeg"}, true, [this, &glass](bool ok) {
          this->listed_ = true;  // also without the folder: there is nothing to show until something changes
          this->at_ = 0;
          if (ok)
            for (size_t i = 0; i < this->folder_->entries().size(); ++i)
              this->order_.push_back(static_cast<uint16_t>(i));
          this->deal_(glass);
        }))
      this->pause_(now);
  }
  // Every photo once before any comes again, and the one that stands never first.
  void deal_(Glass &glass) {
    const size_t n = this->order_.size();
    if (this->choice_.shuffled)
      for (size_t i = n; i > 1; --i) std::swap(this->order_[i - 1], this->order_[glass.random() % i]);
    if (n < 2) return;
    if (this->choice_.shuffled) {
      if (this->name_() == this->standing_name_) std::swap(this->order_[0], this->order_[1 + glass.random() % (n - 1)]);
      return;
    }
    // By name: on with the one after the photo that stands, also when the folder was read anew meanwhile.
    for (size_t i = 0; i < n && !this->standing_name_.empty(); ++i)
      if (roomy::plain(this->folder_->entries()[this->order_[i]].name) > this->standing_name_) {
        this->at_ = i;
        return;
      }
  }
  void next_(uint32_t now, Glass &glass) {
    // A photo came or went: the folder is read again, between two photos and not for each of a hundred on their way.
    if (sd_files::slot->changes() != this->changes_) {
      this->listed_ = false;
      return;
    }
    if (this->order_.size() < 2) {
      this->since_ = now;
      return;
    }
    if (++this->at_ >= this->order_.size()) {
      this->at_ = 0;
      if (this->choice_.shuffled) this->deal_(glass);
    }
  }
  std::string name_() const { return roomy::plain(this->folder_->entries()[this->order_[this->at_]].name); }
  std::string path_() const { return std::string(FOLDER) + "/" + this->name_(); }
  std::string key_() const {
    char look[40];
    std::snprintf(look, sizeof look, "sd|%dx%d|%d|", this->width_, this->height_, static_cast<int>(this->choice_.fit));
    return look + this->path_();
  }
  void ask_(const std::string &key, uint32_t now, Glass &glass) {
    auto job = std::make_shared<sd_files::Job>();
    job->kind = sd_files::Kind::PHOTO;
    job->path = this->path_();
    job->box.width = this->width_;
    job->box.height = this->height_;
    job->box.contain = this->choice_.fit == Fit::WHOLE;
    job->box.by_shape = this->choice_.fit == Fit::AUTO;
    job->box.ground = this->ground_;
    job->done = [this, key, now, &glass](sd_files::Job &j) {
      this->job_.reset();
      if (j.outcome == sd_files::Outcome::DONE && j.data && glass.keep(key, j)) return;  // the next round lays it
      const bool memory = j.outcome == sd_files::Outcome::SHORT || j.outcome == sd_files::Outcome::DONE;
      if (memory && ++this->short_ < SHORT_MOST) return this->pause_(now);
      this->short_ = 0;
      if (memory) return this->pass_(now, glass);
      if (sd_files::slot->seen() == sd_files::State::READY)
        this->leave_out_(glass);  // else the card went, not the photo
    };
    this->job_ = job;
    sd_files::slot->submit(std::move(job));
  }
  void pass_(uint32_t now, Glass &glass) {
    if (this->order_.size() < 2) return this->pause_(now);
    if (++this->at_ >= this->order_.size()) {
      this->at_ = 0;
      this->deal_(glass);
    }
  }
  void leave_out_(Glass &glass) {
    this->order_.erase(this->order_.begin() + static_cast<long>(this->at_));
    if (this->at_ < this->order_.size() || this->order_.empty()) return;
    this->at_ = 0;
    if (this->choice_.shuffled) this->deal_(glass);
  }

  Choice choice_;
  int width_ = 0, height_ = 0;
  uint32_t ground_ = 0;
  bool looked_ = false, listed_ = false, wait_ = false;
  uint32_t mounts_ = 0, changes_ = 0, since_ = 0, waited_ = 0;
  int short_ = 0;
  std::unique_ptr<sd_files::Folder> folder_;  // goes with the album: an answer on its way is then never heard
  roomy::List<uint16_t> order_;
  size_t at_ = 0;
  std::shared_ptr<sd_files::Job> job_;
  std::string standing_, standing_name_;  // the key of the photo on the glass, and its name in the folder
};

}  // namespace card_album
