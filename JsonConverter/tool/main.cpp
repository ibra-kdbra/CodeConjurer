#include "arguments.hpp"
#include "commands.hpp"
#include "standard_streams.hpp"

#include <jsonconverter/error.hpp>
#include <jsonconverter/version.hpp>

#include <exception>
#include <new>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace jsonconv;
    try {
        use_binary_streams();
        const Arguments arguments = parse_arguments({argv + (argc > 0 ? 1 : 0), argv + argc});
        if (arguments.help) {
            write_standard_output(help_text());
            return success;
        }
        if (arguments.version) {
            write_standard_output("jsonconv " + std::string(jsonconverter::version()) + "\n");
            return success;
        }
        return run(arguments);
    } catch (const UsageError& error) {
        print_message(std::string("jsonconv: ") + error.what() + "\nTry \"jsonconv --help\".");
        return wrong_use;
    } catch (const ClosedPipe&) {
        return file_failed;
    } catch (const jsonconverter::Error& error) {
        print_message(std::string("jsonconv: ") + error.what());
        return file_failed;
    } catch (const std::bad_alloc&) {
        print_message("jsonconv: not enough memory");
        return file_failed;
    } catch (const std::exception& error) {
        // Nothing is known to get here, but a message is better than the end by std::terminate.
        print_message(std::string("jsonconv: ") + error.what());
        return file_failed;
    }
}
