#pragma once

#include <atomic>
#include <functional>
#include <iosfwd>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "position.hpp"
#include "search.hpp"

namespace Chess
{

/*
  The Universal Chess Interface, the text protocol used by graphical interfaces
  to talk to engines: https://www.chessprogramming.org/UCI

  Nothing that is sent to it can crash the engine. What can't be understood is
  reported with "info string error: ...". Each "go" is answered by exactly one
  "bestmove" (except "go perft"), which is "bestmove 0000" if the command or the
  last position can't be used.
*/
class Uci {
public:
   // Receives lines without the final '\n'. Called from two threads, but never at the same time.
   using Output = std::function<void(const std::string&)>;

   explicit Uci(Output output);
   ~Uci();

   //! Execute a command, @return false if it was "quit".
   bool execute(const std::string& line);
   //! Read commands until "quit" or the end of the stream, then finish what is running.
   void loop(std::istream& in);
   /*!
      Wait for the search to end by itself, or stop it if it never would:
      `echo "go depth 10" | chess_uci` gives a result.
   */
   void finish();
   //! Was anything refused since the beginning?
   bool had_errors() const { return had_errors_; }

private:
   using Tokens = std::vector<std::string>;

   void print(const std::string& line);
   void print_error(const std::string& message);

   void identify();
   void set_option(const Tokens& tokens);
   void set_position(const Tokens& tokens);
   void go(const Tokens& tokens);
   void start_perft(int depth);
   void bench(const Tokens& tokens);
   void show();
   void new_game();
   void stop();
   bool is_busy() const { return engine_.is_searching() || perft_running_; }

   std::mutex output_mutex_;
   Output output_;
   Engine engine_;
   Position pos_;
   bool valid_position_ = true;
   bool had_errors_ = false;
   // The current search can only be ended by "stop", or it can't be ended by the
   // clock before "ponderhit"
   bool endless_ = false;
   bool pondering_ = false;

   std::thread perft_thread_;
   std::atomic<bool> perft_stop_{ false };
   std::atomic<bool> perft_running_{ false };
};

//! Search a fixed set of positions, to measure the speed and to detect changes.
struct BenchResult {
   uint64_t nodes = 0;
   int64_t time_ms = 0;
};
BenchResult run_bench(int depth, const std::function<void(const std::string&)>& output = {});

} // namespace Chess
