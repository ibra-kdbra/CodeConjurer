#include "common/errors.hpp"
#include "structural/lessons.hpp"
#include "structural/proxy.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <limits>
#include <thread>

namespace {

using namespace patterns::proxy;
using patterns::InputError;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "proxy"});
    return support::run({patterns::structural_lessons()}, arguments);
}

/// Calculates like the usual one and counts how often.
TableOnDemand::Calculator counting(std::atomic<int>& calls) {
    return [&calls](const Recipe& recipe) {
        ++calls;
        return TableOnDemand::calculate(recipe);
    };
}

TEST(ProxyTest, TheValues) {
    const CalculatedTable primes({"", Rule::primes, 1000});
    EXPECT_EQ(primes.value(1), 2);
    EXPECT_EQ(primes.value(10), 29);
    EXPECT_EQ(primes.value(1000), 7919);
    // All numbers in between that are missing have a divisor.
    for (int row = 2; row <= 1000; ++row) {
        for (long long number = primes.value(row - 1) + 1; number <= primes.value(row); ++number) {
            bool divided = false;
            for (long long divisor = 2; divisor < number && !divided; ++divisor) divided = number % divisor == 0;
            ASSERT_EQ(divided, number != primes.value(row)) << number;
        }
    }
    const CalculatedTable powers({"", Rule::powers, 39});
    EXPECT_EQ(powers.value(1), 3);
    EXPECT_EQ(powers.value(4), 81);
    EXPECT_EQ(powers.value(39), 4'052'555'153'018'976'267);
    EXPECT_THROW(CalculatedTable({"", Rule::powers, 40}), std::overflow_error);
    const CalculatedTable triangles({"", Rule::triangles, 100'000});
    for (int row = 1; row <= 100'000; ++row)
        ASSERT_EQ(triangles.value(row), static_cast<long long>(row) * (row + 1) / 2);
    for (const int rows : {0, -1, 100'001})
        EXPECT_THROW(CalculatedTable({"", Rule::primes, rows}), std::invalid_argument);
}

TEST(ProxyTest, CalculatedAtTheFirstUseAndOnlyOnce) {
    std::atomic<int> calls{0};
    const TableOnDemand table({"numbers", Rule::triangles, 7}, counting(calls));
    const Table& as_table = table;
    EXPECT_EQ(as_table.title(), "numbers");
    EXPECT_EQ(as_table.rows(), 7);
    EXPECT_FALSE(table.calculated());
    EXPECT_EQ(as_table.value(7), 28);
    EXPECT_EQ(as_table.value(1), 1);
    EXPECT_TRUE(table.calculated());
    EXPECT_EQ(calls, 1);
}

TEST(ProxyTest, RowsThatDoNotExist) {
    std::atomic<int> calls{0};
    const TableOnDemand table({"numbers", Rule::triangles, 7}, counting(calls));
    for (const int row : {0, 8, -1, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()}) {
        EXPECT_THROW(table.value(row), std::out_of_range) << row;
    }
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(message_of<std::out_of_range>([&] { table.value(8); }), "there is no row 8 in \"numbers\"; it has 7");
    EXPECT_EQ(message_of<std::out_of_range>([] { CalculatedTable({"numbers", Rule::primes, 1}).value(2); }),
              "there is no row 2 in \"numbers\"; it has 1");
}

TEST(ProxyTest, AFailureIsNotKept) {
    int calls = 0;
    const TableOnDemand table({"numbers", Rule::primes, 3},
                              [&calls](const Recipe& recipe) -> std::shared_ptr<const Table> {
                                  ++calls;
                                  if (calls == 1) throw std::runtime_error("no paper");
                                  if (calls == 2) return nullptr;
                                  return TableOnDemand::calculate(recipe);
                              });
    EXPECT_THROW(table.value(1), std::runtime_error);
    EXPECT_THROW(table.value(1), std::logic_error);
    EXPECT_FALSE(table.calculated());
    EXPECT_EQ(table.value(1), 2);
    EXPECT_EQ(calls, 3);

    const TableOnDemand too_large({"large", Rule::powers, 40});
    EXPECT_EQ(too_large.rows(), 40);  // nobody has noticed yet
    for (int attempt = 0; attempt < 2; ++attempt) {
        EXPECT_EQ(message_of<std::overflow_error>([&] { too_large.value(1); }),
                  "row 40 of the powers of 3 does not fit into 64 bits");
    }
    EXPECT_FALSE(too_large.calculated());
}

TEST(ProxyTest, AProxyCanPointToAnotherTable) {
    TableOnDemand table({"primes", Rule::primes, 10});
    EXPECT_EQ(table.value(10), 29);
    table.point_to({"powers", Rule::powers, 5});
    EXPECT_FALSE(table.calculated());
    EXPECT_EQ(table.title(), "powers");
    EXPECT_EQ(table.rows(), 5);
    EXPECT_THROW(table.value(10), std::out_of_range);
    EXPECT_EQ(table.value(5), 243);
}

TEST(ProxyTest, SeveralThreadsCalculateOnce) {
    std::atomic<int> calls{0};
    const TableOnDemand table({"numbers", Rule::primes, 1000}, counting(calls));
    std::atomic<bool> go{false};
    std::vector<long long> found(8);
    std::vector<std::thread> threads;
    for (std::size_t t = 0; t < found.size(); ++t) {
        threads.emplace_back([&, t] {
            while (!go) std::this_thread::yield();
            found[t] = table.value(1000);
        });
    }
    go = true;
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(found, std::vector<long long>(8, 7919));
}

TEST(ProxyTest, ReadingWhileTheTableChanges) {
    TableOnDemand table({"primes", Rule::primes, 10});
    std::atomic<bool> done{false};
    std::thread reader([&] {
        while (!done) {
            const long long value = table.value(4);
            EXPECT_TRUE(value == 7 || value == 81) << value;
            EXPECT_FALSE(table.title().empty());
        }
    });
    for (int i = 0; i < 500; ++i) {
        table.point_to({"powers", Rule::powers, 5});
        table.point_to({"primes", Rule::primes, 10});
    }
    done = true;
    reader.join();
}

TEST(ProxyTest, ThePermissionIsAskedForEachTime) {
    const auto table = std::make_shared<TableOnDemand>(Recipe{"secret", Rule::primes, 5});
    bool allowed = false;
    const GuardedTable guarded(table, [&allowed] { return allowed; });
    EXPECT_EQ(guarded.title(), "secret");
    EXPECT_EQ(guarded.rows(), 5);
    EXPECT_THROW(guarded.value(1), GuardedTable::NoPermission);
    EXPECT_THROW(guarded.value(99), GuardedTable::NoPermission);
    EXPECT_FALSE(table->calculated());  // a refusal costs nothing
    allowed = true;
    EXPECT_EQ(guarded.value(5), 11);
    EXPECT_THROW(guarded.value(6), std::out_of_range);
    allowed = false;
    EXPECT_THROW(guarded.value(5), GuardedTable::NoPermission);
    EXPECT_THROW(GuardedTable(nullptr, [] { return true; }), std::invalid_argument);
    EXPECT_THROW(GuardedTable(table, nullptr), std::invalid_argument);
}

TEST(ProxyTest, ABookAsText) {
    Book book;
    const std::vector<std::string> titles = {"plain",
                                             "",
                                             "two words",
                                             "say \"hello\"",
                                             "C:\\tables\\",
                                             "two\nlines \t",
                                             std::string(5000, 'x') + " \" \\ " + std::string(5000, 'y'),
                                             "\xc3\xa9"};
    for (const std::string& title : titles) book.add({title, Rule::powers, 40});  // this could not even be calculated
    book.add({"last", Rule::triangles, 100'000});
    const std::string text = book.to_text();
    const Book copy = Book::from_text(text);
    ASSERT_EQ(copy.tables().size(), titles.size() + 1);
    for (std::size_t i = 0; i < titles.size(); ++i) {
        EXPECT_EQ(copy.tables()[i]->title(), titles[i]);
        EXPECT_EQ(copy.tables()[i]->rows(), 40);
    }
    EXPECT_EQ(copy.to_text(), text);
    EXPECT_EQ(copy.summary(), "9 tables, 0 calculated");
    EXPECT_EQ(book.summary(), "9 tables, 0 calculated");
    EXPECT_EQ(copy.tables().back()->value(3), 6);
    EXPECT_EQ(Book::from_text("").tables().size(), 0U);
    EXPECT_EQ(Book::from_text(" \n").tables().size(), 0U);
}

TEST(ProxyTest, DamagedBooks) {
    const auto mistake = [](const std::string& text) {
        return message_of<InputError>([&text] { Book::from_text("\"first\" primes 1\n" + text); });
    };
    EXPECT_EQ(mistake("title primes 1"), "table 2: a title in quotation marks is missing");
    EXPECT_EQ(mistake("\"title primes 1"), "table 2: a title in quotation marks is missing");
    EXPECT_EQ(mistake("\"title\" squares 1"), "table 2: unknown rule \"squares\"; known are primes, powers, triangles");
    EXPECT_EQ(mistake("\"title\""), "table 2: unknown rule \"\"; known are primes, powers, triangles");
    for (const std::string rows : {"0", "-1", "100001", "x", "1.5", "99999999999999999999"}) {
        EXPECT_EQ(mistake("\"title\" primes " + rows),
                  "table 2: \"" + rows + "\" is not a number of rows from 1 to 100000");
    }
    EXPECT_EQ(mistake("\"title\" primes"), "table 2: \"\" is not a number of rows from 1 to 100000");
}

TEST(ProxyTest, Options) {
    EXPECT_EQ(run({}).out, run({"--ask", "primes:10"}).out);
    EXPECT_EQ(run({"--ask", "primes:10"}).out,
              "The first prime numbers, 1000 rows\n"
              "Powers of 3, 39 rows\n"
              "Triangular numbers, 1000 rows\n"
              "3 tables, 0 calculated\n"
              "primes, row 10: 29\n"
              "3 tables, 1 calculated\n"
              "a copy, written and read: 3 tables, 0 calculated\n"
              "guarded: you have no permission to read values in \"Triangular numbers\"\n");
    EXPECT_TRUE(contains(
        run({"--ask", "powers:39", "--ask", "triangles:4", "--ask", "powers:2"}).out,
        "powers, row 39: 4052555153018976267\ntriangles, row 4: 10\npowers, row 2: 9\n3 tables, 2 calculated\n"));
    for (const char* wrong : {"powers:40", "primes:1001", "squares:1", ":1"}) {
        const auto result = run({"--ask", wrong});
        EXPECT_EQ(result.status, 1) << wrong;
        EXPECT_EQ(result.out, "") << wrong;
    }
    for (const char* wrong :
         {"primes", "", "primes:", "primes:0", "primes:-1", "primes:x", "primes:1:2", "primes:100001"}) {
        const auto result = run({"--ask", wrong});
        EXPECT_EQ(result.status, 2) << wrong;
        EXPECT_TRUE(contains(result.err, "option --ask")) << result.err;
    }
}

}  // namespace
