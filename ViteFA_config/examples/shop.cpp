// Reads the settings of the environment "shop" from the shared memory of this machine and waits for changes.
// Usage: example_shop [ENVIRONMENT [SECONDS]]
#include <vitefa/reader.hpp>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  const std::string environment = argc > 1 ? argv[1] : "shop";
  const int seconds = argc > 2 ? std::atoi(argv[2]) : 0;
  try {
    const vitefa::Reader settings(environment);

    // Single values: always the newest one, with a default if there is none.
    std::cout << "title: " << settings.get("title", "(no title)") << "\n";
    std::cout << "workers: " << settings.get_int("workers", 4) << "\n";

    // A snapshot: all values belong to the same revision, whatever happens meanwhile.
    vitefa::ReadSnapshot all = settings.snapshot();
    std::cout << "revision " << all.revision() << " has " << all.size() << " settings\n";

    while (seconds > 0 && settings.wait(all.revision(), std::chrono::seconds(seconds))) {
      all = settings.snapshot();
      std::cout << "revision " << all.revision() << ", title: " << all.get("title").value_or("(no title)") << std::endl;
    }
  } catch (const vitefa::ReadError& error) {
    std::cerr << "shop: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
