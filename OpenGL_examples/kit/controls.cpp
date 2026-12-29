#include "kit/controls.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

#include "kit/error.h"

namespace kit {
namespace {

// A held key of a dial repeats like the key of a keyboard, but in the time of the scene.
constexpr double kFirstRepeat = 0.3;
constexpr double kNextRepeat = 0.1;

}  // namespace

std::string keyName(Key key) {
  switch (key) {
    case Space: return "Space";
    case Left: return "Left";
    case Right: return "Right";
    case Up: return "Up";
    case Down: return "Down";
    case PageUp: return "PageUp";
    case PageDown: return "PageDown";
    case Home: return "Home";
    case Shift: return "Shift";
    case F1: return "F1";
    case F2: return "F2";
    case F3: return "F3";
    case F5: return "F5";
    case F12: return "F12";
    case Escape: return "Escape";
    default: return std::string(1, char(key));
  }
}

void Controls::choice(int& value, std::string title, std::vector<Entry> entries) {
  Binding binding;
  binding.title = std::move(title);
  binding.entries = entries;
  binding.press = [&value](size_t index) { value = int(index); };
  binding.status = [&value, entries] { return entries[size_t(value)].label; };
  binding.current = [&value] { return value; };
  bindings_.push_back(std::move(binding));
}

void Controls::onOff(bool& value, std::string title, Entry on, Entry off) {
  Binding binding;
  binding.title = std::move(title);
  binding.entries = {on, off};
  binding.press = [&value](size_t index) { value = index == 0; };
  binding.status = [&value, on, off] { return value ? on.label : off.label; };
  binding.current = [&value] { return value ? 0 : 1; };
  bindings_.push_back(std::move(binding));
}

void Controls::toggle(bool& value, std::string title, Key key, std::string onLabel, std::string offLabel) {
  Binding binding;
  binding.title = std::move(title);
  binding.entries = {{key, offLabel + " / " + onLabel}};
  binding.press = [&value](size_t) { value = !value; };
  binding.status = [&value, onLabel, offLabel] { return value ? onLabel : offLabel; };
  binding.current = [] { return -1; };
  bindings_.push_back(std::move(binding));
}

void Controls::dial(float& value, std::string title, Entry less, Entry more, Range range,
                    std::function<std::string()> label) {
  Binding binding;
  binding.title = std::move(title);
  binding.entries = {less, more};
  binding.press = [&value, range](size_t index) {
    // Whole steps from the lower limit, so that going up and down leads back to the same value.
    const float steps = std::round((value - range.least) / range.step) + (index == 0 ? -1.0f : 1.0f);
    value = std::clamp(range.least + steps * range.step, range.least, range.most);
  };
  binding.status = std::move(label);
  binding.current = [] { return -1; };
  binding.repeats = true;
  bindings_.push_back(std::move(binding));
}

void Controls::action(Key key, std::string title, std::string label, std::function<void()> run) {
  Binding binding;
  binding.title = std::move(title);
  binding.entries = {{key, std::move(label)}};
  binding.press = [run = std::move(run)](size_t) { run(); };
  binding.status = [] { return std::string(); };
  binding.current = [] { return -1; };
  bindings_.push_back(std::move(binding));
}

bool Controls::knows(Key key) const {
  for (const Binding& binding : bindings_)
    for (const Entry& entry : binding.entries)
      if (entry.key == key) return true;
  return false;
}

bool Controls::press(Key key) {
  for (Binding& binding : bindings_)
    for (size_t i = 0; i < binding.entries.size(); ++i) {
      if (binding.entries[i].key != key) continue;
      binding.press(i);
      binding.held = int(i);
      binding.wait = kFirstRepeat;
      return true;
    }
  return false;
}

void Controls::release(Key key) {
  for (Binding& binding : bindings_)
    if (binding.held >= 0 && binding.entries[size_t(binding.held)].key == key) binding.held = -1;
}

void Controls::releaseAll() {
  for (Binding& binding : bindings_) binding.held = -1;
}

void Controls::step(double seconds) {
  for (Binding& binding : bindings_) {
    if (!binding.repeats || binding.held < 0) continue;
    // The tolerance keeps sums such as 36 * (1/120) from missing their moment by a rounding error.
    for (binding.wait -= seconds; binding.wait <= 1e-9; binding.wait += kNextRepeat) binding.press(size_t(binding.held));
  }
}

std::string Controls::status() const {
  std::string line;
  for (const Binding& binding : bindings_) {
    const std::string part = binding.status();
    if (!part.empty()) line += (line.empty() ? "" : ", ") + part;
  }
  return line;
}

std::string Controls::list() const {
  std::ostringstream out;
  std::string title;
  for (const Binding& binding : bindings_) {
    if (binding.title != title) out << binding.title << "\n";
    title = binding.title;
    for (size_t i = 0; i < binding.entries.size(); ++i) {
      std::string name = keyName(binding.entries[i].key);
      name.resize(std::max<size_t>(name.size() + 2, 10), ' ');
      out << "  " << name << binding.entries[i].label << (binding.current() == int(i) ? " (at the start)" : "") << "\n";
    }
  }
  return out.str();
}

std::vector<Key> Controls::parseMode(const std::string& text) const {
  std::vector<Key> keys;
  std::istringstream words(text);
  for (std::string word; words >> word;) {
    if (word == "Space") {
      keys.push_back(Space);
      continue;
    }
    for (const char c : word) {
      const Key key = std::toupper(static_cast<unsigned char>(c));
      if (!knows(key)) throw UsageError("--mode: this example has no key '" + std::string(1, c) + "'; --keys lists them");
      keys.push_back(key);
    }
  }
  return keys;
}

}  // namespace kit
