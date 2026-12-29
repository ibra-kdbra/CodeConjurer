#pragma once

#include "ofMain.h"
#include "ofxAsync.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Everything that draw() uses is changed in the main thread only, with one exception: the progress, which is atomic.
class ofApp : public ofBaseApp {
public:
    void setup() override;
    void draw() override;
    void keyPressed(int key) override;

private:
    static constexpr int columns = 8;
    static constexpr int rows = 6;

    void startCounting();
    void startFailing();
    void startGrid();

    // Shared with the task, so that both can end first.
    std::shared_ptr<std::atomic<float>> progress = std::make_shared<std::atomic<float>>(0.0f);
    ofxAsync::Handle<int> counting;
    std::string message = "press a key";
    std::vector<std::optional<ofColor>> cells;
};
