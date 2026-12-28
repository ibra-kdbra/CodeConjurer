// The first version of a library.
namespace net {

struct Stream {
    virtual ~Stream();
    virtual int read(char *, int);
    virtual void close();
    virtual void flush();
};
struct Logger {
    virtual void log(const char *);
};
struct Socket : Stream, Logger {
    int read(char *, int) override;
    void log(const char *) override;
    virtual void bind(int port);
};
struct Task {
    virtual void run();
    virtual void cancel();
};

Stream::~Stream() {}
int Stream::read(char *, int) { return 0; }
void Stream::close() {}
void Stream::flush() {}
void Logger::log(const char *) {}
int Socket::read(char *, int) { return 1; }
void Socket::log(const char *) {}
void Socket::bind(int) {}
void Task::run() {}
void Task::cancel() {}

int limits[4] = {1, 2, 3, 4};
void connect(const char *) {}
void disconnect() {}

}  // namespace net
