#include "ofApp.h"

#include <chrono>
#include <complex>
#include <stdexcept>

namespace {

// Counts prime numbers. Slow on purpose, and it looks at the token in every round.
int countPrimes(int limit, std::atomic<float>& progress, const ofxAsync::Token& token) {
    int count = 0;
    for (int n = 2; n < limit; ++n) {
        token.throwIfStopRequested();
        bool isPrime = true;
        for (int divisor = 2; divisor < n && isPrime; ++divisor) isPrime = n % divisor != 0;
        count += isPrime ? 1 : 0;
        progress = static_cast<float>(n + 1) / static_cast<float>(limit);
    }
    return count;
}

// One cell of a rough picture of the Mandelbrot set.
ofColor cellColor(float x, float y) {
    const std::complex<float> c(x, y);
    std::complex<float> z = 0;
    int steps = 0;
    while (steps < 60 && std::norm(z) < 4) {
        z = z * z + c;
        ++steps;
    }
    return ofColor(steps * 4, steps * 3, 90);
}

}  // namespace

void ofApp::setup() {
    ofSetWindowTitle("ofxAsync");
    ofBackground(30);
    startGrid();
}

void ofApp::startCounting() {
    if (counting && !counting.isFinished()) return;
    message = "counting";
    counting = ofxAsync::submit([progress = progress](ofxAsync::Token token) { return countPrimes(30000, *progress, token); },
                                "counting");
    counting.onSuccess([this](int count) { message = "there are " + ofToString(count) + " prime numbers below 30000"; })
        .onCancel([this] { message = "cancelled"; });
}

void ofApp::startFailing() {
    ofxAsync::submit([] { throw std::runtime_error("the file does not exist"); }, "failing")
        .onFailure([this](std::exception_ptr error) { message = "failed: " + ofxAsync::messageOf(error); });
}

void ofApp::startGrid() {
    cells.assign(columns * rows, std::nullopt);
    for (int i = 0; i < columns * rows; ++i) {
        const float x = -2.1f + 2.8f * (i % columns) / (columns - 1);
        const float y = -1.1f + 2.2f * (i / columns) / (rows - 1);
        ofxAsync::submit([x, y](ofxAsync::Token token) {
            token.sleepFor(std::chrono::milliseconds(25));  // as if it was much work
            return cellColor(x, y);
        }).onSuccess([this, i](const ofColor& color) { cells[i] = color; });
    }
}

void ofApp::draw() {
    ofSetColor(255);
    ofDrawBitmapString("s start counting   c cancel it   f task that fails   g grid", 20, 30);
    ofDrawBitmapString(message, 20, 55);

    ofSetColor(70);
    ofDrawRectangle(20, 70, 620, 14);
    ofSetColor(90, 200, 120);
    ofDrawRectangle(20, 70, 620 * *progress, 14);

    for (int i = 0; i < columns * rows; ++i) {
        ofSetColor(cells[i] ? *cells[i] : ofColor(45));
        ofDrawRectangle(20 + 78 * (i % columns), 100 + 50 * (i / columns), 74, 46);
    }
}

void ofApp::keyPressed(int key) {
    if (key == 's') startCounting();
    if (key == 'c' && counting) counting.cancel();
    if (key == 'f') startFailing();
    if (key == 'g') startGrid();
}
