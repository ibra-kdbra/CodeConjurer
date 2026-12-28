#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "verlet/random.hpp"
#include "verlet/world.hpp"

namespace verlet {

enum class SceneKind {
    jet,    ///< discs shoot in from the right wall, just below the ceiling, until the number is reached
    block,  ///< a dense block hangs in the middle, falls and collapses
    rain,   ///< discs drop from random places below the ceiling until the number is reached
    gas,    ///< no gravity and no drag, discs all over the box fly in random directions
};

constexpr SceneKind all_scenes[] = {SceneKind::jet, SceneKind::block, SceneKind::rain, SceneKind::gas};

const char* name_of(SceneKind kind);
std::optional<SceneKind> scene_from_name(std::string_view name);

struct SceneOptions {
    SceneKind kind = SceneKind::jet;
    std::size_t discs = 4000;  ///< 1 to World::max_discs
    std::uint64_t seed = 1;
    Settings settings;  ///< the box and the physics; scene_defaults() sets what suits the scene
};

/// The defaults of a scene: a box of 120 x 80 and, for gas, no gravity.
SceneOptions scene_defaults(SceneKind kind);

/// A world together with the rule by which discs enter it. The same options give the same bits, whatever the pool.
class Scene {
public:
    /// Throws std::invalid_argument for settings that World refuses and for more discs than the scene can place:
    /// more than World::crowded_fraction of the box, or more than the regular pattern of block and gas has room for.
    Scene(const SceneOptions& options, TaskPool& pool);

    /// Lets new discs in, unless paused_adding, then moves everything by one frame.
    void advance_frame();

    World& world() { return world_; }
    const World& world() const { return world_; }
    const SceneOptions& options() const { return options_; }

    std::uint64_t frames_done() const { return frames_done_; }
    bool complete() const { return world_.size() >= options_.discs; }  ///< every disc has entered

    bool paused_adding = false;

private:
    void fill_block();
    void fill_gas();
    void add_jet();
    void add_rain();
    bool room_left() const { return world_.size() < options_.discs; }

    SceneOptions options_;
    World world_;
    Random random_;
    std::uint64_t frames_done_ = 0;
};

}  // namespace verlet
