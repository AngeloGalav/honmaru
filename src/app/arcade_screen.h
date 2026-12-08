#pragma once

// Arcade mode (kind 0, modes.md §3 / §5.2): character select, then the 8-fight ladder. The ladder
// rules are the game's (fn 0x001E8950 / 0x001E76B8 / 0x001E7240): slot 7 is always HEIHACHI on
// stage 11 (HON-MARU), the other opponents are random unlocked slots (never 19/20, never the
// player's, never repeated), and each stage is drawn from its candidate list skipping used stages
// and stage 9. Win -> next fight; lose or the ladder ends -> back to the menu (the ending movie
// and CONTINUE? screen are open).

#include <string>

#include "app/screen.h"
#include "app/select_screen.h"

namespace t4r {

class ArcadeScreen : public Screen {
public:
    bool init(Engine&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;

private:
    enum Phase { SELECT, FIGHTING, DONE };
    void build_ladder();
    void push_fight(Engine&);

    Phase phase_ = SELECT;
    SelectScreen select_;
    SelectScreen::Out sel_;
    int opp_file_[8] = {};
    int stage_[8] = {};
    int slot_ = 0; // ladder slot being fought
    int wins_ = 0;
    int fight_result_ = 0; // written by the fight screen: 0 not over, 1 P0 won, 2 P1 won, 3 tie
    std::string err_;
};

} // namespace t4r
