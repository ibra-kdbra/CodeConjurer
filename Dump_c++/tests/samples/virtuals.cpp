// Classes that share their virtual table with a virtual base class. A virtual base class without data can lie at the start of the
// object, and then its functions have the first slots of the table and offsets for calls in front of them.
volatile int virtuals_counter;
#define BODY { virtuals_counter = virtuals_counter + __LINE__; }

namespace virtuals {

struct Plain {
    virtual void plain();
    long data;
};
void Plain::plain() BODY

struct Small {  // no data
    virtual void one();
    virtual void two();
};
void Small::one() BODY
void Small::two() BODY

struct Shares : virtual Small {  // lies at the same place as Small
    void two() override;
    virtual void three();
};
void Shares::two() BODY
void Shares::three() BODY

struct SharesTwice : virtual Shares {
    void one() override;
    virtual void four();
    long data;
};
void SharesTwice::one() BODY
void SharesTwice::four() BODY

struct Second : Plain, Shares {  // zeros between the slots of the first part and the second one: offsets, not slots
    virtual void five();
};
void Second::five() BODY

struct Other : virtual Small {
    virtual void six();
};
void Other::six() BODY

struct Loses : Shares, Other {  // only one of them can have Small at its start; the slots of the other are not used
    void one() override;
};
void Loses::one() BODY

struct LosesMore : Plain, virtual SharesTwice, Other {
    void two() override;
};
void LosesMore::two() BODY

struct Abstract : virtual Small {
    virtual ~Abstract();
    virtual void open() = 0;
    long data;
};
Abstract::~Abstract() BODY

struct Concrete : Plain, virtual Abstract {
    ~Concrete() override;
    void open() override;
};
Concrete::~Concrete() BODY
void Concrete::open() BODY

struct Copies : virtual Small {  // a second slot for the other type of the result
    virtual Copies *copy();
};
Copies *Copies::copy() { return this; }
struct CopiesMore : Plain, virtual Copies {
    CopiesMore *copy() override;
    virtual void last();
};
CopiesMore *CopiesMore::copy() { virtuals_counter = 7; return this; }
void CopiesMore::last() BODY

}  // namespace virtuals

#ifdef WITH_MAIN
int main() {
    virtuals::Second a;
    virtuals::LosesMore b;
    virtuals::Concrete c;
    virtuals::CopiesMore d;
    a.five();
    b.two();
    c.open();
    d.last();
}
#endif
