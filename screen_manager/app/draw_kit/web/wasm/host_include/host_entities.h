#pragma once
// The ESPHome entities a plugin can be handed, for its module in the preview (docs/EMULATOR_ARCHITECTURE.md, "What a
// plugin is wired to"): the same names, fields and calls as ESPHome's own, and no ESPHome behind them. What a plugin reads is
// what the app sends (host_value, from Home Assistant, screen_manager/app/plugin_reads.py); what it sets stays in this
// preview, where nothing reaches Home Assistant. Only a plugin's module includes this, never the preview itself, so it is no
// part of the number the two share (toolchain.plugin_abi). A kind of entity more is a class here and a line in
// web/wasm/plugin_wiring.py KINDS.
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <strings.h>
#include <utility>
#include <vector>

namespace esphome {

using std::nullopt;
using std::optional;

class EntityBase {
 public:
  virtual ~EntityBase() = default;
  bool has_state() const { return has_state_; }
  // A value as Home Assistant has it: its state or attribute as text. Null is no value any more: the entity is as it was
  // when the screen started. Nothing changes for a text this kind cannot read, as on a screen.
  virtual void host_value(const char *text) = 0;

 protected:
  bool has_state_ = false;
};

// The callbacks of a state, as every kind has them.
template <typename... Values> class HostCallbacks {
 public:
  template <typename F> void add(F &&callback) { all_.emplace_back(std::forward<F>(callback)); }
  void call(Values... values) const { for (const auto &one : all_) one(values...); }

 private:
  std::vector<std::function<void(Values...)>> all_;
};

inline optional<bool> host_on_off(const char *text) {
  if (!text) return {};
  for (const char *on : {"on", "true", "open", "home", "yes", "1"}) if (!strcasecmp(text, on)) return true;
  for (const char *off : {"off", "false", "closed", "not_home", "no", "0"}) if (!strcasecmp(text, off)) return false;
  return {};
}
inline optional<float> host_number(const char *text) {
  if (!text || !*text) return {};
  char *end = nullptr;
  const float value = std::strtof(text, &end);
  return end && !*end ? optional<float>(value) : optional<float>();
}

namespace sensor {
class Sensor : public EntityBase {
 public:
  float state = NAN, raw_state = NAN;
  float get_state() const { return state; }
  float get_raw_state() const { return raw_state; }
  void publish_state(float value) { state = raw_state = value; has_state_ = true; callbacks_.call(value); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  // A sensor of Home Assistant that says no number ("unavailable") has the state "no number", as ESPHome publishes it.
  void host_value(const char *text) override {
    if (text || has_state_) publish_state(host_number(text).value_or(NAN));
    if (!text) has_state_ = false;
  }

 private:
  HostCallbacks<float> callbacks_;
};
}  // namespace sensor

namespace text_sensor {
class TextSensor : public EntityBase {
 public:
  std::string state, raw_state;
  const std::string &get_state() const { return state; }
  const std::string &get_raw_state() const { return raw_state; }
  void publish_state(const std::string &value) { state = raw_state = value; has_state_ = true; callbacks_.call(state); }
  void publish_state(const char *value) { publish_state(std::string(value ? value : "")); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_value(const char *text) override {
    if (text || has_state_) publish_state(text);
    if (!text) has_state_ = false;
  }

 private:
  HostCallbacks<const std::string &> callbacks_;
};
}  // namespace text_sensor

namespace binary_sensor {
class BinarySensor : public EntityBase {
 public:
  bool state = false;
  void publish_state(bool value) { state = value; has_state_ = true; callbacks_.call(value); }
  void publish_initial_state(bool value) { publish_state(value); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_value(const char *text) override {
    if (const auto on = host_on_off(text)) publish_state(*on);
    if (!text) state = has_state_ = false;
  }

 private:
  HostCallbacks<bool> callbacks_;
};
}  // namespace binary_sensor

namespace switch_ {
class Switch : public EntityBase {
 public:
  bool state = false;
  void turn_on() { publish_state(true); }
  void turn_off() { publish_state(false); }
  void toggle() { publish_state(!state); }
  void publish_state(bool value) { state = value; has_state_ = true; callbacks_.call(value); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_start(bool value) { start_ = state = value; has_state_ = true; }
  void host_value(const char *text) override {
    if (const auto on = text ? host_on_off(text) : optional<bool>(start_); on && *on != state) publish_state(*on);
  }

 private:
  bool start_ = false;
  HostCallbacks<bool> callbacks_;
};
}  // namespace switch_

namespace number {
class NumberTraits {
 public:
  float get_min_value() const { return min_; }
  float get_max_value() const { return max_; }
  float get_step() const { return step_; }
  void set_min_value(float value) { min_ = value; }
  void set_max_value(float value) { max_ = value; }
  void set_step(float value) { step_ = value; }

 private:
  float min_ = 0, max_ = 100, step_ = 1;
};
class Number;
class NumberCall {
 public:
  explicit NumberCall(Number *parent) : parent_(parent) {}
  NumberCall &set_value(float value) { value_ = value; return *this; }
  void perform();

 private:
  Number *parent_;
  optional<float> value_;
};
class Number : public EntityBase {
 public:
  float state = NAN;
  NumberTraits traits;
  NumberCall make_call() { return NumberCall(this); }
  void publish_state(float value) { state = value; has_state_ = true; callbacks_.call(value); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_limits(float low, float high, float step) { traits.set_min_value(low); traits.set_max_value(high); traits.set_step(step); }
  void host_start(float value) { start_ = state = value; has_state_ = true; }
  void host_value(const char *text) override {
    if (const auto value = text ? host_number(text) : optional<float>(start_); value && *value != state) publish_state(*value);
  }

 private:
  float start_ = NAN;
  HostCallbacks<float> callbacks_;
};
inline void NumberCall::perform() {
  if (value_ && *value_ >= parent_->traits.get_min_value() && *value_ <= parent_->traits.get_max_value()) parent_->publish_state(*value_);
}
}  // namespace number

namespace select {
class SelectTraits {
 public:
  const std::vector<std::string> &get_options() const { return options_; }
  void set_options(std::vector<std::string> options) { options_ = std::move(options); }

 private:
  std::vector<std::string> options_;
};
class Select;
class SelectCall {
 public:
  explicit SelectCall(Select *parent) : parent_(parent) {}
  SelectCall &set_option(const std::string &option);
  SelectCall &set_index(size_t index) { index_ = index; return *this; }
  void perform();

 private:
  Select *parent_;
  optional<size_t> index_;
};
class Select : public EntityBase {
 public:
  SelectTraits traits;
  SelectCall make_call() { return SelectCall(this); }
  size_t size() const { return traits.get_options().size(); }
  bool has_index(size_t index) const { return index < size(); }
  bool has_option(const std::string &option) const { return index_of(option).has_value(); }
  optional<size_t> index_of(const std::string &option) const {
    for (size_t i = 0; i < size(); ++i) if (traits.get_options()[i] == option) return i;
    return {};
  }
  optional<size_t> active_index() const { return has_state_ ? optional<size_t>(active_) : optional<size_t>(); }
  optional<std::string> at(size_t index) const { return has_index(index) ? optional<std::string>(traits.get_options()[index]) : optional<std::string>(); }
  const char *option_at(size_t index) const { return has_index(index) ? traits.get_options()[index].c_str() : nullptr; }
  const char *current_option() const { return has_state_ ? option_at(active_) : ""; }
  void publish_state(size_t index) { if (has_index(index)) { active_ = index; has_state_ = true; callbacks_.call(index); } }
  void publish_state(const std::string &option) { if (const auto index = index_of(option)) publish_state(*index); }
  template <typename F> void add_on_state_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_options(std::vector<std::string> options) { traits.set_options(std::move(options)); }
  void host_start(const char *option) { if (const auto index = index_of(option)) { start_ = active_ = *index; has_state_ = true; } }
  void host_value(const char *text) override {
    if (const auto index = text ? index_of(text) : optional<size_t>(start_); index && !(has_state_ && *index == active_)) publish_state(*index);
  }

 private:
  size_t active_ = 0, start_ = 0;
  HostCallbacks<size_t> callbacks_;
};
inline SelectCall &SelectCall::set_option(const std::string &option) { index_ = parent_->index_of(option); return *this; }
inline void SelectCall::perform() { if (index_) parent_->publish_state(*index_); }
}  // namespace select

namespace button {
// Pressed in Home Assistant or by the plugin; in the preview a press goes nowhere but to whoever listens here.
class Button : public EntityBase {
 public:
  void press() { callbacks_.call(); }
  template <typename F> void add_on_press_callback(F &&callback) { callbacks_.add(std::forward<F>(callback)); }
  void host_value(const char *) override {}

 private:
  HostCallbacks<> callbacks_;
};
}  // namespace button

}  // namespace esphome
