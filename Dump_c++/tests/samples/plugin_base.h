// The interface of a library that other libraries derive from.
#pragma once

struct Plugin {
    virtual ~Plugin();
    virtual int start();
    virtual int stop() const;
    long state = 0;
};
struct Shared : virtual Plugin {
    virtual void share();
    int stop() const override;
};
