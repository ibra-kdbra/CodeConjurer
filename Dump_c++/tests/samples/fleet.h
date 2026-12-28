// A small hierarchy with two base classes and a pure virtual function.
#pragma once

struct Vehicle {
    virtual ~Vehicle();
    virtual int wheels() const = 0;
    virtual const char *name() const;
    int id = 0;
};
struct Radio {
    virtual ~Radio();
    virtual void tune(double frequency);
    double value = 0;
};
struct Car : Vehicle, Radio {
    ~Car();
    int wheels() const override;
    void tune(double frequency) override;
    virtual void open(int door, bool wide);
};
