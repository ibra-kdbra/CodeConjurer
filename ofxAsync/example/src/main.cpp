#include "ofApp.h"

int main() {
    ofSetupOpenGL(660, 420, OF_WINDOW);
    ofRunApp(std::make_shared<ofApp>());
}
