// The example for openFrameworks, without a window: keys are pressed, and what it draws is looked at.
#include "ofApp.h"
#include "support.h"

using namespace testing_support;

namespace {

bool isShown(const std::string& text) {
    return std::find(standin::texts.begin(), standin::texts.end(), text) != standin::texts.end();
}

// Draws frames until the condition holds.
template <typename Condition>
bool framesUntil(ofApp& app, Condition condition) {
    const auto end = std::chrono::steady_clock::now() + patience;
    do {
        standin::frame(&app);
        if (condition()) return true;
        std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < end);
    return false;
}

int unfilledCells() {
    int count = 0;
    // The first two rectangles are the progress bar.
    for (std::size_t i = 2; i < standin::rectangles.size(); ++i) {
        const ofColor& color = standin::rectangles[i].color;
        count += color.r == 45 && color.g == 45 && color.b == 45 ? 1 : 0;
    }
    return count;
}

TEST(Example, DoesWhatItsKeysPromise) {
    ofApp app;
    app.setup();
    standin::frame(&app);
    ASSERT_EQ(standin::rectangles.size(), 50u);
    EXPECT_TRUE(isShown("press a key"));

    EXPECT_TRUE(framesUntil(app, [] { return unfilledCells() == 0; }));
    app.keyPressed('g');
    standin::rectangles.clear();
    app.draw();  // without a frame between, in which results could arrive
    EXPECT_EQ(unfilledCells(), 48);

    app.keyPressed('f');
    EXPECT_TRUE(framesUntil(app, [] { return isShown("failed: the file does not exist"); }));

    app.keyPressed('c');  // nothing to cancel yet
    app.keyPressed('s');
    app.keyPressed('s');
    EXPECT_TRUE(framesUntil(app, [] { return isShown("counting") && standin::rectangles[1].width > 0; }));
    EXPECT_LE(standin::rectangles[1].width, standin::rectangles[0].width);
    app.keyPressed('c');
    EXPECT_TRUE(framesUntil(app, [] { return isShown("cancelled"); }));
    app.keyPressed('c');

    // The right number, by the sieve of Eratosthenes.
    std::vector<bool> isComposite(30000);
    int primes = 0;
    for (std::size_t n = 2; n < isComposite.size(); ++n) {
        if (isComposite[n]) continue;
        ++primes;
        for (std::size_t multiple = n * n; multiple < isComposite.size(); multiple += n) isComposite[multiple] = true;
    }
    app.keyPressed('s');
    EXPECT_TRUE(framesUntil(app, [&] { return isShown("there are " + std::to_string(primes) + " prime numbers below 30000"); }));
    EXPECT_FLOAT_EQ(standin::rectangles[1].width, standin::rectangles[0].width);

    app.keyPressed('s');
    standin::exit(&app);
    EXPECT_EQ(standin::log(), std::vector<std::string>());
}

}  // namespace
