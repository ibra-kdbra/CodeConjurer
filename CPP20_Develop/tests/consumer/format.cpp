#include <kit/format.hpp>
#include <kit/text.hpp>
int main()
{
#ifdef KIT_HAS_STD_FORMAT
    return std::format("{}", kit::text_view("a")) == "a" ? 0 : 1;
#endif
}
