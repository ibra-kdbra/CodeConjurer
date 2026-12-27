#include <cerrno>
#include <csignal>
#include <cstdio>

#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

namespace
{

// The engine running in another process, with a pipe in each direction
class Program {
public:
   // @param max_memory: limit in bytes, 0 for none
   explicit Program(rlim_t max_memory = 0) {
      int input[2];
      int output[2];
      if (pipe(input) != 0 || pipe(output) != 0) return;
      pid = fork();
      if (pid == 0) {
         dup2(input[0], STDIN_FILENO);
         dup2(output[1], STDOUT_FILENO);
         for (const int fd: { input[0], input[1], output[0], output[1] }) close(fd);
         const rlimit limit{ max_memory, max_memory };
         if (max_memory && setrlimit(RLIMIT_AS, &limit) != 0) _exit(126);
         execl(CHESS_UCI_PROGRAM, CHESS_UCI_PROGRAM, static_cast<char*>(nullptr));
         _exit(127);
      }
      close(input[0]);
      close(output[1]);
      to_engine = fdopen(input[1], "w");
      from_engine = fdopen(output[0], "r");
   }
   ~Program() {
      if (to_engine) fclose(to_engine);
      if (from_engine) fclose(from_engine);
   }

   void send(const std::string& line) {
      fprintf(to_engine, "%s\n", line.c_str());
      fflush(to_engine);
   }

   std::string read_line() {
      std::string line;
      for (int c; (c = fgetc(from_engine)) != EOF && c != '\n'; ) line += char(c);
      return line;
   }

   // Skip lines until one starts with a prefix, empty if the program ended
   std::string wait_for(const std::string& prefix) {
      while (true) {
         const std::string line = read_line();
         if (line.empty() || line.compare(0, prefix.size(), prefix) == 0) return line;
      }
   }

   int exit_code() {
      int status = -1;
      while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
      return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
   }

   pid_t pid = -1;
   FILE* to_engine = nullptr;
   FILE* from_engine = nullptr;
};

} // namespace

/*
  Answer to each move as quickly as possible: the next command arrives while
  the search thread is still finishing to write the previous answer. If both
  threads touch the output, a line can be sent twice, and the interface believes
  that the engine wants to play its last move again.
*/
TEST(UciProcess, EachSearchHasItsOwnAnswer) {
   Program engine;
   ASSERT_TRUE(engine.to_engine && engine.from_engine);
   engine.send("setoption name Hash value 1");
   std::mt19937 random{ 7 };
   for (int game = 0; game < 5; ++game) {
      engine.send("ucinewgame");
      Position pos;
      std::string moves;
      for (int ply = 0; ply < 120 && !legal_moves(pos).empty(); ++ply) {
         engine.send("position startpos" + (moves.empty() ? "" : " moves" + moves));
         engine.send("go nodes " + std::to_string(50 + random() % 1000));
         const std::string answer = engine.wait_for("bestmove ");
         ASSERT_GE(answer.size(), 13u);
         const std::string best = answer.substr(9, answer.find(' ', 9) - 9);
         const Move m = move_from_string(pos, best);
         ASSERT_TRUE(m) << answer << " in " << pos.fen();
         pos.make(m);
         moves += " " + best;
      }
   }
   engine.send("quit");
   EXPECT_EQ(engine.read_line(), "");
   EXPECT_EQ(engine.exit_code(), 0);
}

TEST(UciProcess, EndsWithItsInput) {
   Program engine;
   ASSERT_TRUE(engine.to_engine && engine.from_engine);
   engine.send("go infinite");
   EXPECT_NE(engine.wait_for("info depth 1 "), "");
   fclose(engine.to_engine);
   engine.to_engine = nullptr;
   EXPECT_NE(engine.wait_for("bestmove "), "");
   EXPECT_EQ(engine.exit_code(), 0);
}

// The sanitizers reserve far more memory than any limit
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define WITH_SANITIZER
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define WITH_SANITIZER
#endif
#endif

#if defined(__linux__) && !defined(WITH_SANITIZER)
TEST(UciProcess, AsksForMoreMemoryThanAllowed) {
   for (const rlim_t megabytes: { 100, 300, 600 }) {
      Program engine{ megabytes << 20 };
      ASSERT_TRUE(engine.to_engine && engine.from_engine);
      engine.send("setoption name Hash value 16384");
      EXPECT_NE(engine.wait_for("info string not enough memory, the hash table uses "), "") << megabytes;
      engine.send("setoption name Threads value 128");
      engine.send("go depth 5");
      const std::string answer = engine.wait_for("bestmove ");
      ASSERT_GE(answer.size(), 13u) << megabytes;
      EXPECT_TRUE(move_from_string(Position{}, answer.substr(9, 4))) << answer;
      engine.send("quit");
      EXPECT_EQ(engine.exit_code(), 0) << megabytes;
   }
}
#endif
