#include <patternkit/history.hpp>

#include <iostream>
#include <string>

int main() {
    std::string text = "tea";
    patternkit::History<std::string> history(text, 100);
    const auto append = [&history](const std::string& more) {
        history.run([more](std::string& t) { t += more; },
                    [more](std::string& t) { t.resize(t.size() - more.size()); });
    };

    append(" and");
    {
        patternkit::History<std::string>::Macro macro(history);
        append(" some");
        append(" cake");
        macro.commit();  // without this line both changes would be taken back here
    }
    std::cout << text << '\n';
    history.undo();  // one step: the whole macro
    std::cout << text << '\n';
    history.redo();
    history.mark_saved();
    history.undo();
    std::cout << text << (history.is_saved() ? "" : " (not saved)") << '\n';
}
