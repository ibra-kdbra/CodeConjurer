#pragma once

namespace verlet::viewer {

/// Finds out whether a window with OpenGL can be opened. SFML ends the whole process if there is no display, so the
/// attempt is made in a child process where the system has them. Must be created before any other thread exists.
///
/// The child stays connected to the display until this object is destroyed. An X server without a window manager starts
/// anew when its last program leaves, and would refuse a connection that comes at that moment.
class DisplayCheck {
public:
    DisplayCheck();
    ~DisplayCheck();
    DisplayCheck(const DisplayCheck&) = delete;
    DisplayCheck& operator=(const DisplayCheck&) = delete;

    bool works() const { return works_; }

private:
    bool works_ = true;
    int child_ = -1;
    int release_ = -1;  // the child leaves when this end of a pipe is closed
};

}  // namespace verlet::viewer
