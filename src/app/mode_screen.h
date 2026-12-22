#pragma once

// The game-kind screens reached from the main menu (menus.md §2, modes.md §5): Arcade (kind 0),
// Story Battle (2), VS Battle (3), Survival (6), Practice (7) and Training (8). All of them are
// select-then-fight: Arcade and Story run a ladder (random slots plus the fixed rival entries,
// modes.md §5.2/§5.3), Survival keeps random fights coming until a loss, VS takes two selects
// and fights once, Practice/Training one random opponent once. Win -> next fight; a loss or the
// ladder ending runs the ending placeholder and results (the MPEG-2 movie itself is open, D14); a
// loss offers CONTINUE?.

#include <string>
#include <utility>
#include <vector>

#include "app/screen.h"
#include "app/select_screen.h"

namespace t4r {

class ModeScreen : public Screen {
public:
    bool init(Engine&, int kind, std::string& err);
    // The picks of the ported select (menus.md §8): each player's slot and files.
    struct Picks {
        int slot0 = -1, file0 = -1, slot1 = -1, file1 = -1;
        std::vector<int> team0, team1;
        int stage = -1; // the stage picked on the select, or -1
        std::vector<std::pair<int, int>> fights; // the game's own ladder {opponent file, stage}; empty = built here
    };
    // Starts after the select: the kind's ladder and fights with these picks (its own select skipped).
    bool init_preselected(Engine&, int kind, const Picks&, std::string& err);
    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;

private:
    enum Phase { SELECT_P1, SELECT_P2, PRESELECTED, FIGHTING, CONTINUE, ENDING, RESULTS, DONE };

    void build_ladder(Engine&);
    void build_arcade();
    void build_story(Engine&);
    int random_opponent(); // random unlocked slot's file, never the player's or a used one
    int random_stage();    // random arcade stage (0..8)
    void push_fight(Engine&, int opp_file, int stage);
    void push_team_fight(Engine&); // Team Battle: team1_[team_i1_] vs team2_[team_i2_]
    void on_clear(Engine&); // ladder cleared: the unlock chain (fn 0x1EC248, saves.md §5.2.2)
    void record_survival(Engine&); // survival run over: insert the win count (fn 0x1EA330)

    int kind_ = 0;
    Phase phase_ = SELECT_P1;
    SelectScreen select1_, select2_;
    SelectScreen::Out sel1_, sel2_;
    std::vector<std::pair<int, int>> fights_; // {opponent file, stage}, built per kind
    std::vector<int> team1_, team2_; // Team Battle: three picks each (kind 4)
    int team_i1_ = 0, team_i2_ = 0;  // Team Battle: the fighters currently on stage
    int slot_ = 0; // ladder slot being fought
    int cur_opp_ = 0, cur_stage_ = 0; // the fight just shown (CONTINUE? retries it)
    int cont_timer_ = 0; // CONTINUE? countdown frames (the game's is stage 16, modes.md §5.1)
    bool cont_yes_ = true;
    int end_timer_ = 0;    // ending placeholder frames (the MPEG-2 movie itself is open, D14)
    std::string clear_name_; // the clearing character's short name (ENDING/RESULTS text)
    TextPrinter text_; // CONTINUE? screen text
    int fight_result_ = 0; // written by the fight screen: 0 not over, 1 P0 won, 2 P1 won, 3 tie
    int used_[22] = {};    // select slots already fought (ladders do not repeat opponents)
    int excluded_[22] = {}; // story ladder excluded slots (modes.md §5.3)
    std::vector<std::pair<int, int>> own_ladder_; // init_preselected's fights
    int pick_stage_ = -1; // the ported select's stage pick (init_preselected)
    std::string err_;
};

} // namespace t4r
