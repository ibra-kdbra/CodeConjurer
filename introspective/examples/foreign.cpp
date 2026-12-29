// Classes that cannot be changed, other names and descriptions, private members.
#include <introspective.h>

#include <iostream>
#include <string>

namespace geometry {  // from another library

struct Shape {
    std::string name = "shape";
};
struct Rectangle : Shape {
    double width = 2, height = 3;
    void resize(double factor) { width *= factor, height *= factor; }
    void resize(double w, double h) { width = w, height = h; }
    double area() const { return width * height; }
};

}  // namespace geometry

INTROSPECT(geometry::Shape, name);
INTROSPECT((geometry::Rectangle, geometry::Shape),                        // the class and its base class
           (width, introspective::Doc<"in metres">),                      // with a remark
           height,
           (resize, void(double)),                                        // one of several functions
           (resize, void(double, double), introspective::As<"set_size">), // this one has another name for scripts
           (area, introspective::Getter));                                // looks like a variable for scripts

class Account : public introspective::Introspective<Account> {
    MemDeclReadwrite(pin, int) = 1234;  // private: a script cannot see it

    INTROSPECTIVE_NOTE(introspective::Offered, introspective::Doc<"in cents">);
    MemDeclReadonly(balance, long) = 500;  // private, but a script can read it

public:
    INTROSPECTIVE_NOTE(introspective::NotOffered);
    FnDecl(audit, () const -> bool) { return balance >= 0; }  // public, but nothing for scripts
};

template <class Class>
void print()
{
    std::cout << introspective::TypeName<Class>() << '\n';
    introspective::for_each<Class, introspective::All>([](auto member) {
        std::cout << "    " << member.ScriptName;
        if (!member.IsOffered)
            std::cout << ", not for scripts";
        if (member.Access != introspective::MemberAccess::Public)
            std::cout << ", private";
        if (!member.Help.empty())
            std::cout << ", " << member.Help;
        std::cout << '\n';
    });
}

int main()
{
    print<geometry::Rectangle>();
    print<Account>();
    std::cout << "Account has " << introspective::count<Account> << " public member(s) and "
              << introspective::count<Account, introspective::All> << " in total\n";

    geometry::Rectangle rectangle;
    introspective::member_named<geometry::Rectangle, "resize", void(double)>().call(rectangle, 2);
    std::cout << "area " << introspective::member_named<geometry::Rectangle, "area">().call(rectangle) << '\n';
}
