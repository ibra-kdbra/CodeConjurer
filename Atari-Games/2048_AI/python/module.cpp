// The Python module "players": computer players for 2048.
#include "failure.h"
#include "player_text.h"
#include "search.h"

#include <pybind11/pybind11.h>

#include <cmath>
#include <memory>
#include <mutex>

namespace py = pybind11;

namespace {

/// A player with a lock: the interpreter lock is released while it calculates, so two threads could use it at once.
class PythonPlayer {
public:
    explicit PythonPlayer(std::unique_ptr<ai2048::Player> player) : player_(std::move(player)) {}
    virtual ~PythonPlayer() = default;

    py::object pick_move(const py::object& board)
    {
        const ai2048::Board cells = board_of(board);
        std::optional<ai2048::Move> move;
        {
            const py::gil_scoped_release release;
            const std::lock_guard<std::mutex> lock(mutex_);
            move = player_->choose(cells);
        }
        return move ? py::object(py::int_(static_cast<int>(*move))) : py::object(py::none());
    }

    void seed(const py::object& number)
    {
        const std::uint64_t value = unsigned_number(number, "the seed must be 0 to 2**64 - 1");
        const std::lock_guard<std::mutex> lock(mutex_);
        player_->begin_game(value);
    }

    std::string name() const { return player_->name(); }

private:
    static std::uint64_t unsigned_number(const py::object& object, const char* message)
    {
        const py::object number = py::reinterpret_steal<py::object>(PyNumber_Index(object.ptr()));
        if (!number)
            throw py::error_already_set(); // TypeError
        const unsigned long long value = PyLong_AsUnsignedLongLong(number.ptr());
        if (PyErr_Occurred() != nullptr) {
            PyErr_Clear();
            throw py::value_error(message);
        }
        return value;
    }
    static ai2048::Board board_of(const py::object& board)
    {
        return unsigned_number(board, "a board must be 0 to 2**64 - 1, four bits for each cell");
    }

    std::unique_ptr<ai2048::Player> player_;
    std::mutex mutex_;
};

/// One Python class for each player of the program.
template <typename Type>
class Made : public PythonPlayer {
public:
    template <typename... Arguments>
    explicit Made(Arguments... arguments) : PythonPlayer(std::make_unique<Type>(arguments...))
    {
    }
};

/// Any whole number is accepted here; the player itself checks the range, so numbers that do not fit into an int are
/// replaced by one that is outside of every range.
int whole(const py::object& object)
{
    const py::object number = py::reinterpret_steal<py::object>(PyNumber_Index(object.ptr()));
    if (!number)
        throw py::error_already_set();
    int overflow = 0;
    const long value = PyLong_AsLongAndOverflow(number.ptr(), &overflow);
    if (overflow != 0 || value > 2000000000 || value < -2000000000)
        return overflow > 0 || value > 0 ? 2000000000 : -2000000000;
    return static_cast<int>(value);
}

ai2048::RatingKind rating(const py::object& object)
{
    const int number = whole(object);
    if (number < 0 || number >= ai2048::rating_count)
        throw py::value_error("the heuristic must be 0 to " + std::to_string(ai2048::rating_count - 1));
    return static_cast<ai2048::RatingKind>(number);
}

template <typename Type>
void add_simple(py::module_& module, const char* name, const char* text)
{
    py::class_<Made<Type>, PythonPlayer>(module, name, text).def(py::init<>());
}

} // namespace

PYBIND11_MODULE(players, module)
{
    module.doc() = "Computer players for 2048.\n\n"
                   "A board is a number with four bits for each cell, the highest four for the upper left one, then row\n"
                   "by row: 0 for a free cell, else the power of two on the tile. Moves are 0 left, 1 up, 2 right, 3 down.";

    // Messages of the program become ValueError or OSError.
    py::register_exception_translator([](std::exception_ptr pointer) {
        try {
            if (pointer)
                std::rethrow_exception(pointer);
        } catch (const ai2048::FileFailure& error) {
            PyErr_SetString(PyExc_OSError, error.what());
        } catch (const ai2048::Failure& error) {
            PyErr_SetString(PyExc_ValueError, error.what());
        }
    });

    py::class_<PythonPlayer>(module, "Player", "What all players have in common.")
        .def("pick_move", &PythonPlayer::pick_move, py::arg("board"),
             "The number of the best move, or None if no move is possible.")
        .def("seed", &PythonPlayer::seed, py::arg("number"), "Starts the random numbers of the player again.")
        .def_property_readonly("name", &PythonPlayer::name, "The name in the tables of the program ai2048.");

    add_simple<ai2048::OrderedPlayer>(module, "OrderedPlayer", "The first possible move of left, up, right, down.");
    add_simple<ai2048::RandomPlayer>(module, "RandomPlayer", "Any possible move.");
    add_simple<ai2048::RotatingPlayer>(module, "RotatingPlayer", "Up, right, down, left in turn.");
    add_simple<ai2048::SpamCornerPlayer>(module, "SpamCornerPlayer", "Left or up at random, the others only if needed.");

    using MonteCarlo = Made<ai2048::MonteCarloPlayer>;
    py::class_<MonteCarlo, PythonPlayer>(module, "MonteCarloPlayer", "The best average of random games after each move.")
        .def(py::init([](const py::object& trials) { return std::make_unique<MonteCarlo>(whole(trials)); }),
             py::arg("trials"));

    using RandomTrials = Made<ai2048::RandomTrialsPlayer>;
    py::class_<RandomTrials, PythonPlayer>(module, "RandomTrialsStrategy", "Looks ahead with some random new tiles.")
        .def(py::init([](const py::object& depth, const py::object& trials, const py::object& heuristic) {
                 return std::make_unique<RandomTrials>(whole(depth), whole(trials), rating(heuristic));
             }),
             py::arg("depth"), py::arg("trials"), py::arg("heuristic"));

    using Minimax = Made<ai2048::MinimaxPlayer>;
    py::class_<Minimax, PythonPlayer>(module, "MinimaxStrategy", "Expects the worst new tile.")
        .def(py::init([](const py::object& depth, const py::object& heuristic) {
                 return std::make_unique<Minimax>(whole(depth), rating(heuristic));
             }),
             py::arg("depth"), py::arg("heuristic"));

    using Expectimax = Made<ai2048::ExpectimaxPlayer>;
    py::class_<Expectimax, PythonPlayer>(module, "ExpectimaxDepthStrategy", "The average over all new tiles.")
        .def(py::init([](const py::object& depth, const py::object& heuristic) {
                 return std::make_unique<Expectimax>(whole(depth), rating(heuristic));
             }),
             py::arg("depth"), py::arg("heuristic"));

    using Likely = Made<ai2048::LikelyExpectimaxPlayer>;
    py::class_<Likely, PythonPlayer>(module, "ExpectimaxProbabilityStrategy",
                                     "The same, but positions less likely than the limit are not looked at further.")
        .def(py::init([](double probability, const py::object& heuristic) {
                 return std::make_unique<Likely>(probability, rating(heuristic));
             }),
             py::arg("probability"), py::arg("heuristic"));

    module.def(
        "from_text",
        [](const std::string& text) { return std::make_unique<PythonPlayer>(ai2048::choose_player(text).make()); },
        py::arg("text"), "A player from a text as in the program ai2048, for example \"expectimax:depth=3,rating=corner\".");

    py::tuple names(ai2048::rating_count);
    for (int number = 0; number < ai2048::rating_count; ++number)
        names[static_cast<std::size_t>(number)] = ai2048::name_of(static_cast<ai2048::RatingKind>(number));
    module.attr("HEURISTICS") = names;
}
