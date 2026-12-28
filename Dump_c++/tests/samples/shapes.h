// Classes of every form that changes the layout of a virtual table.
#pragma once

namespace shapes {

struct Plain {  // one class, no destructor
    virtual void first();
    virtual int second(int) const;
    virtual void third() volatile;
};

struct Child : Plain {  // one base class; the pure virtual function is at the end
    int second(int) const override;
    virtual void last() = 0;
};

struct Middle {  // pure virtual in the middle
    virtual void a();
    virtual void b() = 0;
    virtual void c();
    long data;
};

struct Front {  // pure virtual in front
    virtual void open() = 0;
    virtual void close();
};

struct Both : Middle, Front {
    void b() override;
    void open() override;
    virtual void extra();
};

struct Top {
    virtual ~Top();
    virtual void top();
    long data;
};
struct Left : virtual Top {
    void top() override;
    virtual void left();
    long data;
};
struct Right : virtual Top {
    virtual void right();
    long data;
};
struct Bottom : Left, Right {  // diamond
    ~Bottom() override;
    void right() override;
    virtual void bottom();
    long data;
};

struct TwiceLeft : Middle {
    void b() override;
    long more;
};
struct TwiceRight : Middle {
    void b() override;
    virtual void only();
};
struct Twice : TwiceLeft, TwiceRight {  // the same base class two times
    void c() override;
};

struct Cloneable {
    virtual Cloneable *clone();
    virtual ~Cloneable();
};
struct Offset {
    virtual void offset();
    long data;
};
struct Clone : Offset, Cloneable {  // the returned type changes, so there is a thunk for the result
    Clone *clone() override;
};

struct Hides : private Plain, protected Offset {  // base classes that are not public
    void first() override;
};

struct Gone {
    virtual void here();
    virtual void gone() = delete;
    virtual void there();
};

struct Final final : Plain {
    void first() override;
    virtual void more();
};

struct Operators {
    virtual bool operator==(const Operators &) const;
    virtual explicit operator bool() const;
    virtual Operators &operator+=(int);
    virtual int operator()(int, ...);
    virtual void *operator[](const char *);
};

template <typename T>
struct Box {
    virtual T get(const T &value);
    virtual ~Box();
    T content;
};
template <typename T>
T Box<T>::get(const T &value) {
    return value;
}
template <typename T>
Box<T>::~Box() {}
template struct Box<int>;
template struct Box<Box<char *> *>;

struct [[gnu::abi_tag("v2")]] Tagged {
    virtual ~Tagged();
    virtual void act();
};

struct Outer {
    struct Inner {
        virtual void act();
    };
};

#define EIGHT(name) \
    virtual void name##0(); virtual void name##1(); virtual void name##2(); virtual void name##3(); \
    virtual void name##4(); virtual void name##5(); virtual void name##6(); virtual void name##7();
struct Large {  // more than 128 functions
    EIGHT(a0) EIGHT(a1) EIGHT(a2) EIGHT(a3) EIGHT(a4) EIGHT(a5) EIGHT(a6) EIGHT(a7) EIGHT(a8)
    EIGHT(b0) EIGHT(b1) EIGHT(b2) EIGHT(b3) EIGHT(b4) EIGHT(b5) EIGHT(b6) EIGHT(b7) EIGHT(b8)
};

void *make_hidden(int which);

}  // namespace shapes
