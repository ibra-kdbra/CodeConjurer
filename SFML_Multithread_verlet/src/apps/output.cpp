#include "output.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <system_error>

namespace verlet::apps {

std::string number_text(double value) {
    std::array<char, 40> text;
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);
    return {text.data(), result.ptr};
}

std::string rounded_text(double value, int digits) {
    std::array<char, 400> text;  // enough for the largest double written out in full
    const auto result =
        std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed, digits);
    return result.ec == std::errc() ? std::string(text.data(), result.ptr) : number_text(value);
}

std::string checksum_text(std::uint64_t checksum) {
    std::string text(16, '0');
    for (std::size_t i = 16; i-- > 0; checksum >>= 4) text[i] = "0123456789abcdef"[checksum & 15];
    return text;
}

OutputFile::OutputFile(const std::string& name) : name_(name) {
    if (is_standard_output()) return;
    file_.open(name, std::ios::binary | std::ios::trunc);
    if (!file_) throw std::runtime_error("cannot write to '" + name + "'");
}

std::ostream& OutputFile::stream() {
    if (is_standard_output()) return std::cout;
    return file_;
}

void OutputFile::finish() {
    if (is_standard_output()) {
        if (!std::cout.flush()) throw std::runtime_error("cannot write to standard output");
        return;
    }
    file_.close();  // some systems only report now that a disk is full
    if (!file_) throw std::runtime_error("cannot write to '" + name_ + "'");
}

void write_state(std::ostream& out, const World& world) {
    out << "id,x,y,vx,vy\n";
    for (World::Id id = 0; id < world.size() && out; ++id) {
        const Vec2 position = world.position(id);
        const Vec2 velocity = world.velocity(id);
        out << std::to_string(id);
        for (const double value : {position.x, position.y, velocity.x, velocity.y}) out << ',' << number_text(value);
        out << '\n';
    }
}

void write_stats_header(std::ostream& out) {
    out << "t,discs,kinetic,potential,max_overlap,mean_overlap,max_speed,contacts\n";
}

void write_stats_row(std::ostream& out, const World& world) {
    const Energy energy = world.energy();
    const ContactSummary contacts = world.contacts();
    out << number_text(world.seconds()) << ',' << std::to_string(world.size()) << ',' << number_text(energy.kinetic)
        << ',' << number_text(energy.potential) << ',' << number_text(contacts.max_overlap) << ','
        << number_text(contacts.mean_overlap) << ',' << number_text(world.max_disc_speed()) << ','
        << std::to_string(contacts.pairs) << '\n';
}

void write_report(std::ostream& out, const Scene& scene, unsigned threads) {
    const World& world = scene.world();
    const Settings& s = world.settings();
    const Energy energy = world.energy();
    const ContactSummary contacts = world.contacts();
    out << "scene            " << name_of(scene.options().kind) << ", seed " << std::to_string(scene.options().seed)
        << ", box " << number_text(s.width) << " x " << number_text(s.height) << ", disc radius "
        << number_text(s.radius) << '\n'
        << "discs            " << std::to_string(world.size()) << " of " << std::to_string(scene.options().discs)
        << ", " << rounded_text(100 * world.covered_fraction(), 1) << " % of the box\n"
        << "simulated time   " << rounded_text(world.seconds(), 3) << " s in " << std::to_string(world.steps_done())
        << " steps\n"
        << "threads          " << std::to_string(threads) << '\n'
        << "kinetic energy   " << rounded_text(energy.kinetic, 3) << '\n'
        << "potential energy " << rounded_text(energy.potential, 3) << '\n'
        << "overlap          largest " << rounded_text(contacts.max_overlap, 5) << ", average "
        << rounded_text(contacts.mean_overlap, 5) << " diameters in " << std::to_string(contacts.pairs) << " pairs\n"
        << "largest speed    " << rounded_text(world.max_disc_speed(), 3) << '\n'
        << "checksum         " << checksum_text(world.checksum()) << '\n';
}

std::string speed_warning(const World& world) {
    const double move = world.longest_move();
    if (move <= World::safe_move) return "";
    std::string text = "warning: a disc went " + rounded_text(move, 2) +
                       " diameters in one step. Above " + rounded_text(World::safe_move, 1) +
                       ", discs can fly through each other";
    const double enough = std::ceil(world.settings().steps_per_frame * move / World::safe_move);
    if (enough <= 1000) text += "; try --steps " + rounded_text(enough, 0);
    return text;
}

}  // namespace verlet::apps
