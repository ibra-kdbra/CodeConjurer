// This is not openFrameworks. It is a stand-in for the tests, with the few declarations that the addon and its example
// use, and with just enough behaviour to check them without a window.
#pragma once

#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

class ofEventArgs {};

enum ofEventOrder { OF_EVENT_ORDER_BEFORE_APP = 0, OF_EVENT_ORDER_APP = 100, OF_EVENT_ORDER_AFTER_APP = 200 };

template <typename T>
class ofEvent {
public:
    void add(std::function<void(T&)> listener, int order) { listeners_.emplace(order, std::move(listener)); }
    void notify(T& argument) {
        const auto listeners = listeners_;
        for (const auto& [order, listener] : listeners) listener(argument);
    }
    std::size_t size() const { return listeners_.size(); }

private:
    std::multimap<int, std::function<void(T&)>> listeners_;
};

class ofCoreEvents {
public:
    ofEvent<ofEventArgs> update, exit;
};
ofCoreEvents& ofEvents();

template <typename EventType, typename ArgumentsType>
void ofAddListener(EventType& event, void (*listenerFunction)(ArgumentsType&), int prio = OF_EVENT_ORDER_AFTER_APP) {
    event.add(listenerFunction, prio);
}

// Every message ends in standin::log as "level module: text".
class ofLog {
public:
    ofLog(std::string level, std::string module) : text_(std::move(level) + " " + std::move(module) + ": ") {}
    ofLog(const ofLog&) = delete;
    ofLog& operator=(const ofLog&) = delete;
    ~ofLog();
    template <typename T>
    ofLog& operator<<(const T& value) {
        std::ostringstream stream;
        stream << value;
        text_ += stream.str();
        return *this;
    }

private:
    std::string text_;
};
class ofLogWarning : public ofLog {
public:
    explicit ofLogWarning(const std::string& module) : ofLog("warning", module) {}
};
class ofLogError : public ofLog {
public:
    explicit ofLogError(const std::string& module) : ofLog("error", module) {}
};

template <typename T>
std::string ofToString(const T& value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

struct ofColor {
    ofColor() = default;
    ofColor(float gray) : r(byte(gray)), g(byte(gray)), b(byte(gray)) {}
    ofColor(float red, float green, float blue) : r(byte(red)), g(byte(green)), b(byte(blue)) {}
    static unsigned char byte(float value) { return static_cast<unsigned char>(value); }
    unsigned char r = 255, g = 255, b = 255;
};

class ofBaseApp {
public:
    virtual ~ofBaseApp() = default;
    virtual void setup() {}
    virtual void update() {}
    virtual void draw() {}
    virtual void exit() {}
    virtual void keyPressed(int) {}
};

void ofSetWindowTitle(const std::string& title);
void ofBackground(int gray);
void ofSetColor(const ofColor& color);
void ofSetColor(int gray);
void ofSetColor(int red, int green, int blue);
void ofDrawBitmapString(const std::string& text, float x, float y);
void ofDrawRectangle(float x, float y, float width, float height);

namespace standin {

struct Rectangle {
    ofColor color;
    float x, y, width, height;
};

// What the program has drawn since the last frame() and written to the log.
extern std::vector<std::string> texts;
extern std::vector<Rectangle> rectangles;
std::vector<std::string> log();

// One round of the main loop: update of the app, events, draw.
void frame(ofBaseApp* app = nullptr);
// The end of the main loop. The events come after the function of the app, as in openFrameworks.
void exit(ofBaseApp* app = nullptr);

}  // namespace standin
