#include "plugin_base.h"

struct Player : Plugin {
    int start() override;
    virtual void play(const char *);
};
int Player::start() { return 4; }
void Player::play(const char *) { state = 5; }

struct Mixer : Shared {
    void share() override;
    virtual void mix(double);
};
void Mixer::share() { state = 6; }
void Mixer::mix(double) { state = 7; }

#ifdef WITH_MAIN
int main() {
    Player player;
    Mixer mixer;
    Shared shared;
    mixer.share();
    return player.start() - 4;
}
#endif
