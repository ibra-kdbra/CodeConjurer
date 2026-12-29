// Keys of an example. An example binds keys to its own variables; the list for --keys, the check of
// --mode and the line at the lower edge of the window all come from these bindings.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace kit {

// Printable keys are their capital letter or character, the others follow above.
using Key = int;
enum : Key { Space = ' ', Left = 256, Right, Up, Down, PageUp, PageDown, Home, Shift, F1, F2, F3, F5, F12, Escape };

std::string keyName(Key key);

class Controls {
 public:
  struct Entry {
    Key key;
    std::string label;
  };

  // One of several: every key selects its entry, `value` is the index.
  void choice(int& value, std::string title, std::vector<Entry> entries);
  // Two keys for on and off.
  void onOff(bool& value, std::string title, Entry on, Entry off);
  // One key that changes between on and off.
  void toggle(bool& value, std::string title, Key key, std::string onLabel, std::string offLabel);
  // Two keys that change a number while they are held, `rate` steps per second after a short wait.
  struct Range {
    float least, most, step;
  };
  void dial(float& value, std::string title, Entry less, Entry more, Range range, std::function<std::string()> label);
  void action(Key key, std::string title, std::string label, std::function<void()> run);

  bool knows(Key key) const;
  bool press(Key key);  // false if no binding has this key
  void release(Key key);
  void releaseAll();
  void step(double seconds);  // moves the dials whose key is held

  std::string status() const;  // for example "PCF 7x7, light 2 (moving)"
  std::string list() const;    // the part of --keys that belongs to the example

  // Splits the value of --mode. Throws UsageError for a key that no binding has.
  std::vector<Key> parseMode(const std::string& text) const;

 private:
  struct Binding {
    std::string title;
    std::vector<Entry> entries;
    std::function<void(size_t)> press;
    std::function<std::string()> status;
    std::function<int()> current;  // index of the active entry, -1 if there is none
    bool repeats = false;
    int held = -1;
    double wait = 0;
  };
  std::vector<Binding> bindings_;
};

}  // namespace kit
