#pragma once

#include <string>
#include <vector>

/// The commands themselves. Each gets the words after its name.
namespace ai2048 {

using Words = std::vector<std::string>;

int play_command(const Words& words);
int watch_command(const Words& words);
int move_command(const Words& words);
int replay_command(const Words& words);
int list_command(const Words& words);

int evaluate_command(const Words& words);
int collate_command(const Words& words);
int bench_command(const Words& words);

int train_command(const Words& words);
int model_command(const Words& words);

} // namespace ai2048
