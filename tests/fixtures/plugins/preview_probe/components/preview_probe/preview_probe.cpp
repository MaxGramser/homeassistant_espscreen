#include "preview_probe.h"
#include <string>
#include <vector>

namespace esphome::preview_probe {
namespace {

// "<hello in the screen's language> <the tile's word> <the value of its data>", and under it the ticks it counted.
class NoteTile : public tessera::Tile {
 public:
  explicit NoteTile(const tessera::Plugin *plugin) : plugin_(plugin) {}
  void create(const tessera::TileContext &context) override {
    tile_ = context.tile;
    word_ = context.options["word"] | "";
    line_ = tessera::ui::label(context.parent, tessera::Font::TITLE);
    lv_obj_set_width(line_, context.width);
    count_ = tessera::ui::label(context.parent, tessera::Font::BODY, theme::MUTED);
    lv_obj_set_width(count_, context.width);
    lv_obj_set_y(count_, tessera::ui::line_height(tessera::Font::TITLE));
    said();
  }
  void on_state(JsonObjectConst data) override {
    value_ = data["value"] | "";
    said();
  }
  void on_tick(uint32_t) override {
    ticks_ += 1;
    tessera::ui::set_text(count_, tessera::format(plugin_->text("ticks"), ticks_));
  }
  void on_tap() override { tessera::open_card(plugin_->plugin_id(), "more", "", tile_); }

 private:
  void said() { tessera::ui::set_text(line_, std::string(plugin_->text("hello")) + " " + word_ + " " + value_); }
  const tessera::Plugin *plugin_;
  lv_obj_t *line_ = nullptr, *count_ = nullptr;
  std::string word_, value_;
  int tile_ = -1;
  long ticks_ = 0;
};

// What the plugin is wired to: its entities' values and the answer to its question, a label each.
class WiredTile : public tessera::Tile {
 public:
  explicit WiredTile(PreviewProbe *plugin) : plugin_(plugin) {}
  void create(const tessera::TileContext &context) override {
    parent_ = context.parent;
    said();
    plugin_->ask();
  }
  // As plugins read their own entities: once a second, since no state of the tile tells of them.
  void on_tick(uint32_t) override { said(); }

 private:
  void said() {
    size_t i = 0;
    for (const auto &text : plugin_->held()) {
      if (i == lines_.size()) lines_.push_back(tessera::ui::label(parent_, tessera::Font::BODY));
      tessera::ui::set_text(lines_[i++], text);
    }
  }
  PreviewProbe *plugin_;
  lv_obj_t *parent_ = nullptr;
  std::vector<lv_obj_t *> lines_;
};

// A tile that takes the page over (0.38): bands of the colours in its option over its whole backdrop, and there, against
// the rules, a part that would take a finger. In its own room a word, and the taps that reached it.
class OverTile : public tessera::Tile {
 public:
  void create(const tessera::TileContext &context) override {
    count_ = tessera::ui::label(context.parent, tessera::Font::TITLE);
    said();
    if (!context.backdrop) return;
    const std::string colors = context.options["ground"] | "";
    const int bands = static_cast<int>(colors.size() + 1) / 7, all = 12;
    for (int i = 0; bands && i < all; ++i) {
      auto *band = tessera::ui::block(context.backdrop.room, theme::CARD);
      const int left = i * context.backdrop.width / all, right = (i + 1) * context.backdrop.width / all;
      lv_obj_set_pos(band, left, 0);
      lv_obj_set_size(band, right - left, context.backdrop.height);
      lv_obj_set_style_radius(band, 0, 0);
      lv_obj_set_style_bg_color(band, lv_color_hex(std::stoul(colors.substr(i % bands * 7, 6), nullptr, 16)), 0);
      tessera::ui::takes_taps(band);
    }
  }
  void on_tap() override {
    taps_ += 1;
    said();
  }

 private:
  void said() { tessera::ui::set_text(count_, tessera::format("{n} taps", taps_)); }
  lv_obj_t *count_ = nullptr;
  long taps_ = 0;
};

class MoreCard : public tessera::Card {
 public:
  explicit MoreCard(const tessera::Plugin *plugin) : plugin_(plugin) {}
  void open(const tessera::CardContext &context) override {
    lv_obj_t *line = tessera::ui::label(context.parent, tessera::Font::TITLE);
    lv_obj_set_width(line, context.width);
    tessera::ui::set_text(line, plugin_->text("more"));
  }

 private:
  const tessera::Plugin *plugin_;
};

}  // namespace

void PreviewProbe::setup() {
  add_tile("note", [this]() -> tessera::Tile * { return new NoteTile(this); });
  add_tile("wired", [this]() -> tessera::Tile * { return new WiredTile(this); });
  add_tile("over", []() -> tessera::Tile * { return new OverTile(); });
  // A callback of an entity, as a plugin follows its own setting; and one it fills itself.
  bar_->add_on_state_callback([this](bool) { tessera::refresh(); });
  said_->publish_state("set up");
  add_card("more", [this]() -> tessera::Card * { return new MoreCard(this); });
}

std::vector<std::string> PreviewProbe::held() const {
  const auto color = color_->active_index();
  const auto number = [](float value) { return tessera::format("{n}", static_cast<long>(value)); };
  return {"calendar " + calendar_,
          "message " + (message_->has_state() ? message_->state : "none"),
          "days " + (days_->has_state() ? number(days_->state) : "none"),
          std::string("door ") + (!open_->has_state() ? "none" : open_->state ? "open" : "closed"),
          std::string("bar ") + (bar_->state ? "yes" : "no"),
          "ahead " + number(ahead_->state),
          std::string("color ") + (color ? color_->option_at(*color) : "none"),
          "said " + said_->state,
          "answer " + answer_};
}

void PreviewProbe::ask() {
  ESP_LOGV("preview_probe", "asks");
  JsonDocument request;
  request["ask"] = "call_service:calendar.get_events";
  request["data"]["entity_id"] = calendar_;
  question_ = tessera::send(this, request.as<JsonObjectConst>());
}

void PreviewProbe::on_message(JsonObjectConst message) {
  if ((message["re"] | 0u) != question_) return;
  answer_ = message["ok"] | false ? message["result"]["first"] | "" : "refused";
  tessera::refresh();
}

}  // namespace esphome::preview_probe
