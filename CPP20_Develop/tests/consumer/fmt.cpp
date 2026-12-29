#include <kit/fmt.hpp>
#include <kit/text.hpp>
int main() { return fmt::format("{}", kit::text_view("a")) == "a" ? 0 : 1; }
