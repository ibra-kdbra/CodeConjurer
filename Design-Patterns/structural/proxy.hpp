#pragma once

#include "common/lesson.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

/// Proxy: the tables of a book are only calculated when somebody wants to read a value.
namespace patterns::proxy {

/// Role: subject. Stands for the table and for everything that behaves like it.
class Table {
public:
    virtual ~Table() = default;
    virtual std::string title() const = 0;
    virtual int rows() const = 0;
    /// The value in a row, counted from 1. Throws std::out_of_range if there is no such row.
    virtual long long value(int row) const = 0;
};

/// How a table is calculated.
enum class Rule { primes, powers, triangles };  ///< the prime numbers, the powers of 3, 1 + 2 + ... + n

struct Recipe {
    static constexpr int most_rows = 100'000;

    std::string title;
    Rule rule;
    int rows;
};

/// Role: real subject. Calculates all its rows when it is created.
class CalculatedTable : public Table {
public:
    /// Throws std::invalid_argument unless there are 1 to `most_rows` rows, and std::overflow_error if a value does
    /// not fit into 64 bits.
    explicit CalculatedTable(const Recipe& recipe);
    std::string title() const override { return title_; }
    int rows() const override { return static_cast<int>(values_.size()); }
    long long value(int row) const override;

private:
    std::string title_;
    std::vector<long long> values_;
};

/// Role: proxy (virtual proxy). Title and number of rows come from the recipe; the table is calculated when a value is
/// wanted for the first time. If that fails, the caller gets the exception and the next use tries again.
/// All functions may be called by several threads: one calculates, the others wait for it.
class TableOnDemand : public Table {
public:
    /// Must not use the proxy that calls it, because that one is locked.
    using Calculator = std::function<std::shared_ptr<const Table>(const Recipe&)>;

    explicit TableOnDemand(Recipe recipe, Calculator calculator = calculate);

    std::string title() const override { return recipe().title; }
    int rows() const override { return recipe().rows; }
    long long value(int row) const override;

    Recipe recipe() const;
    void point_to(Recipe recipe);  ///< forgets the old table
    bool calculated() const;

    static std::shared_ptr<const Table> calculate(const Recipe& recipe);

private:
    Calculator calculator_;
    mutable std::mutex mutex_;
    Recipe recipe_;
    // When the table is calculated does not change what it contains, so this may happen in a const function.
    mutable std::shared_ptr<const Table> table_;
};

/// Role: proxy (protection proxy). Everybody may see which table it is, but the values need a permission, which is
/// asked for each time.
class GuardedTable : public Table {
public:
    struct NoPermission : std::runtime_error {
        using std::runtime_error::runtime_error;
    };

    /// Throws std::invalid_argument for a table or a permission that is empty.
    GuardedTable(std::shared_ptr<const Table> table, std::function<bool()> may_read);
    std::string title() const override { return table_->title(); }
    int rows() const override { return table_->rows(); }
    long long value(int row) const override;  ///< throws NoPermission

private:
    std::shared_ptr<const Table> table_;
    std::function<bool()> may_read_;
};

/// Role: client. Uses all its tables in the same way, whether they exist already or not.
class Book {
public:
    void add(Recipe recipe) { tables_.push_back(std::make_shared<TableOnDemand>(std::move(recipe))); }
    const std::vector<std::shared_ptr<TableOnDemand>>& tables() const { return tables_; }
    std::string summary() const;  ///< "3 tables, 1 calculated"

    /// One line for each table: the title in quotation marks, the rule and the number of rows.
    std::string to_text() const;
    /// Reads what to_text() writes. Throws InputError with the number of the table. Neither of them calculates a table.
    static Book from_text(const std::string& text);

private:
    std::vector<std::shared_ptr<TableOnDemand>> tables_;
};

/// 1000 prime numbers, 39 powers of 3 (more do not fit into 64 bits) and 1000 triangular numbers
Book example_book();

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::proxy
