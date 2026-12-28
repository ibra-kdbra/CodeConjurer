// Two functions with the same code, which the optimizer joins.
struct Folded {
    virtual int first(int);
    virtual int second(int);
};
int Folded::first(int x) { return x * 12345 + 6789; }
int Folded::second(int x) { return x * 12345 + 6789; }
