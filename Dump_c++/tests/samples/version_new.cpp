// The second version: a function removed, one inserted, one appended, one exchanged, a base class moved, an array grown.
namespace net {

struct Stream {
    virtual ~Stream();
    virtual int read(char *, int);
    virtual void open(const char *);
    virtual void close();
};
struct Logger {
    virtual void log(const char *);
};
struct Socket : Logger, Stream {
    int read(char *, int) override;
    void log(const char *) override;
    virtual void bind(int port);
};
struct Base {
    virtual void run();
};
struct Task : Base {
    void run() override;
    virtual void cancel();
    virtual void pause();
};

Stream::~Stream() {}
int Stream::read(char *, int) { return 0; }
void Stream::open(const char *) {}
void Stream::close() {}
void Logger::log(const char *) {}
int Socket::read(char *, int) { return 1; }
void Socket::log(const char *) {}
void Socket::bind(int) {}
void Base::run() {}
void Task::run() {}
void Task::cancel() {}
void Task::pause() {}

int limits[6] = {1, 2, 3, 4};
void connect(const char *, int) {}
void disconnect() {}

}  // namespace net
