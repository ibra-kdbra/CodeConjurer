#pragma once

#include "common/lesson.hpp"
#include "train.hpp"

#include <functional>
#include <iosfwd>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/// Factory Method: a train is published, and which format is created for that is decided in four ways.
namespace patterns::factory_method {

using train::Train;

/// Role: product.
class TrainFormat {
public:
    virtual ~TrainFormat() = default;
    virtual std::string name() const = 0;
    virtual void write(const Train& train, std::ostream& out) const = 0;
};

/// Role: concrete product. The train drawn with characters.
class DrawnFormat : public TrainFormat {
public:
    std::string name() const override { return "text"; }
    void write(const Train& train, std::ostream& out) const override { train.draw(out); }
};

/// Role: concrete product. One line of comma-separated values for each vehicle.
class TableFormat : public TrainFormat {
public:
    std::string name() const override { return "csv"; }
    void write(const Train& train, std::ostream& out) const override;
};

/// Role: concrete product. Seen from the side; one unit is one metre.
class SvgFormat : public TrainFormat {
public:
    std::string name() const override { return "svg"; }
    void write(const Train& train, std::ostream& out) const override;
};

/// Role: creator. Knows when a format is needed, but not which one.
class Publisher {
public:
    virtual ~Publisher() = default;
    void publish(const Train& train, std::ostream& out);
    int created() const { return created_; }  ///< how many formats this publisher has created

private:
    /// Role: factory method.
    virtual std::unique_ptr<const TrainFormat> make_format() const = 0;

    int created_ = 0;
};

/// First way: a subclass decides.
class TablePublisher : public Publisher {
    std::unique_ptr<const TrainFormat> make_format() const override { return std::make_unique<TableFormat>(); }
};

/// Second way: a parameter decides. Derived classes override both virtual functions to add or replace formats, and
/// ask this class for all others.
class NamedPublisher : public Publisher {
public:
    explicit NamedPublisher(std::string name) : name_(std::move(name)) {}
    virtual std::vector<std::string> known() const { return {"text", "csv", "svg"}; }

protected:
    /// Throws InputError with the known names for any other one.
    virtual std::unique_ptr<const TrainFormat> make(const std::string& name) const;

private:
    std::unique_ptr<const TrainFormat> make_format() const final { return make(name_); }

    std::string name_;
};

/// Third way: a template argument decides, so that nobody has to write a subclass.
template <class Format>
class PublisherOf : public Publisher {
    std::unique_ptr<const TrainFormat> make_format() const override { return std::make_unique<Format>(); }
};

/// Fourth way: a function decides, and it is asked only once, when the first train is published. If it throws, it is
/// asked again for the next train.
class ThriftyPublisher {
public:
    using Maker = std::function<std::unique_ptr<const TrainFormat>()>;

    explicit ThriftyPublisher(Maker maker) : maker_(std::move(maker)) {}
    void publish(const Train& train, std::ostream& out);
    int created() const { return format_ == nullptr ? 0 : 1; }

private:
    Maker maker_;
    std::unique_ptr<const TrainFormat> format_;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::factory_method
