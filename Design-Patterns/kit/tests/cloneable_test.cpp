#include <patternkit/cloneable.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using patternkit::Cloneable;

struct Animal {
    Animal() { ++alive; }
    Animal(const Animal&) { ++alive; }
    virtual ~Animal() { --alive; }
    virtual std::string says() const { return "nothing"; }
    static int alive;
};
int Animal::alive = 0;

struct Dog : Animal {
    explicit Dog(std::string name_ = "Rex") : name(std::move(name_)) {}
    std::string says() const override { return name + " barks"; }
    std::string name;
};
struct Puppy : Dog {
    std::string says() const override { return name + " whines"; }
};

TEST(CloneableTest, CopiesTheWholeObject) {
    Cloneable<Animal> a = Dog("Bella");
    const Cloneable<Animal> b = a;
    EXPECT_EQ(b->says(), "Bella barks");
    EXPECT_NE(dynamic_cast<const Dog*>(&*b), nullptr);
    dynamic_cast<Dog&>(*a).name = "Rex";
    EXPECT_EQ(a->says(), "Rex barks");
    EXPECT_EQ(b->says(), "Bella barks");
    const Cloneable<Animal> copy_of_a_copy = Cloneable<Animal>(b);
    EXPECT_EQ(copy_of_a_copy->says(), "Bella barks");
    EXPECT_EQ(Cloneable<Animal>(Animal())->says(), "nothing");  // the base class itself
}

TEST(CloneableTest, MakesObjectsInPlace) {
    const auto dog = Cloneable<Animal>::make<Dog>("Luna");
    EXPECT_EQ(dog->says(), "Luna barks");
}

TEST(CloneableTest, RefusesToCutAnObject) {
    const Puppy puppy;
    const Dog& seen_as_a_dog = puppy;
    EXPECT_THROW(Cloneable<Animal>{seen_as_a_dog}, std::invalid_argument);
    EXPECT_EQ(Cloneable<Animal>(puppy)->says(), "Rex whines");
}

TEST(CloneableTest, EmptyValues) {
    Cloneable<Animal> nothing;
    EXPECT_FALSE(nothing);
    EXPECT_THROW(*nothing, std::logic_error);
    EXPECT_THROW(nothing->says(), std::logic_error);
    const Cloneable<Animal> copy = nothing;
    EXPECT_FALSE(copy.has_value());
    Cloneable<Animal> dog = Dog();
    const Cloneable<Animal> moved = std::move(dog);
    EXPECT_TRUE(moved);
    EXPECT_FALSE(dog.has_value());  // NOLINT: a moved value is defined to be empty
    dog = moved;
    EXPECT_EQ(dog->says(), "Rex barks");
    dog = nothing;
    EXPECT_FALSE(dog);
}

TEST(CloneableTest, AssignmentToItself) {
    Cloneable<Animal> dog = Dog("Bella");
    const Cloneable<Animal>& same = dog;
    dog = same;
    EXPECT_EQ(dog->says(), "Bella barks");
    Cloneable<Animal>& also_the_same = dog;
    dog = std::move(also_the_same);  // as in v[i] = std::move(v[j]) with i == j
    EXPECT_EQ(dog->says(), "Bella barks");
    Cloneable<Animal> nothing;
    Cloneable<Animal>& also_nothing = nothing;
    nothing = std::move(also_nothing);
    EXPECT_FALSE(nothing);
}

struct Node {
    int number = 0;
    std::vector<Cloneable<Node>> inner;
};

TEST(CloneableTest, AValueMayTakeAPartOfItself) {
    Node root{1, {}};
    root.inner.emplace_back(Node{2, {}});
    root.inner.front()->inner.emplace_back(Node{3, {}});
    Cloneable<Node> value = root;
    value = Cloneable<Node>(value->inner.front());
    EXPECT_EQ(value->number, 2);
    value = std::move(value->inner.front());
    EXPECT_EQ(value->number, 3);
    EXPECT_TRUE(value->inner.empty());
    EXPECT_EQ(root.inner.size(), 1U);
}

struct Plain {
    int x = 1;
};
struct Derived : Plain {
    std::string text = "a text that is too long to be stored without extra memory";
};

TEST(CloneableTest, NeedsNoVirtualFunctions) {
    // The right destructor runs although the base has no virtual one; the sanitizers would notice it.
    const Cloneable<Plain> value = Derived();
    const Cloneable<Plain> copy = value;
    EXPECT_EQ(static_cast<const Derived&>(*copy).text.size(), Derived().text.size());
}

struct FailsToCopy : Animal {
    FailsToCopy() = default;
    FailsToCopy(const FailsToCopy& other) : Animal(other), copies(other.copies + 1) {
        if (copies > 1) throw std::runtime_error("no more copies");
    }
    int copies = 0;
};

TEST(CloneableTest, AFailedCopyChangesNothing) {
    {
        Cloneable<Animal> dog = Dog("Bella");
        const Cloneable<Animal> difficult = FailsToCopy();
        EXPECT_THROW(dog = difficult, std::runtime_error);
        EXPECT_EQ(dog->says(), "Bella barks");
    }
    EXPECT_EQ(Animal::alive, 0);
}

}  // namespace
