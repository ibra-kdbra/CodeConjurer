#include "ofMain.h"

#include <cstdio>

namespace {

struct Log {
    std::mutex mutex;
    std::vector<std::string> lines;
};
// Not destroyed, because the last messages can come from the destructors of static objects.
Log& theLog() {
    static Log* const instance = new Log;
    return *instance;
}

ofColor currentColor;

}  // namespace

ofCoreEvents& ofEvents() {
    static ofCoreEvents* const events = new ofCoreEvents;
    return *events;
}

ofLog::~ofLog() {
    Log& log = theLog();
    const std::lock_guard<std::mutex> lock(log.mutex);
    log.lines.push_back(text_);
    std::fprintf(stderr, "[%s]\n", text_.c_str());
}

void ofSetWindowTitle(const std::string&) {}
void ofBackground(int) {}
void ofSetColor(const ofColor& color) { currentColor = color; }
void ofSetColor(int gray) { currentColor = ofColor(static_cast<float>(gray)); }
void ofSetColor(int red, int green, int blue) {
    currentColor = ofColor(static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue));
}
void ofDrawBitmapString(const std::string& text, float, float) { standin::texts.push_back(text); }
void ofDrawRectangle(float x, float y, float width, float height) {
    standin::rectangles.push_back({currentColor, x, y, width, height});
}

namespace standin {

std::vector<std::string> texts;
std::vector<Rectangle> rectangles;

std::vector<std::string> log() {
    Log& log = theLog();
    const std::lock_guard<std::mutex> lock(log.mutex);
    return log.lines;
}

void frame(ofBaseApp* app) {
    texts.clear();
    rectangles.clear();
    if (app) app->update();
    ofEventArgs arguments;
    ofEvents().update.notify(arguments);
    if (app) app->draw();
}

void exit(ofBaseApp* app) {
    if (app) app->exit();
    ofEventArgs arguments;
    ofEvents().exit.notify(arguments);
}

}  // namespace standin
