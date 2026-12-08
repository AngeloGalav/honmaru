#include "app/arcade_screen.h"

#include <cstdlib>
#include <memory>

#include "app/engine.h"
#include "app/fight_screen.h"
#include "app/framebuffer.h"

namespace t4r {

namespace {
// Stage candidates per ladder slot (fn 0x001E7240, modes.md §5.2); slot 7 is stage 11.
const int kCand[7][4] = {{0, 2, 5}, {3, 4}, {3, 4, 8}, {0, 2, 5}, {1, 6}, {3, 8, 7}, {1, 6}};
const int kCandN[7] = {3, 2, 3, 3, 2, 3, 2};
constexpr int kHeihachiFile = 52; // file 52/53, costume 0 (the fixed slot-7 entry, mask 1)
} // namespace

bool ArcadeScreen::init(Engine& eng, std::string& err) {
    return select_.init(eng, sel_, err);
}

void ArcadeScreen::build_ladder() {
    int used[8] = {};
    int opp_slots[8] = {};
    for (int i = 0; i < 7; i++) {
        int s;
        int guard = 0;
        do {
            s = std::rand() % 19; // never 19/20 (menus.md §8: the shared-list slots)
        } while ((s == sel_.slot || used[s]) && ++guard < 100);
        used[s] = 1;
        opp_slots[i] = s;
        opp_file_[i] = select_.file_at(s);
    }
    opp_file_[7] = kHeihachiFile; // slot 7: HEIHACHI, always
    bool stage_used[12] = {};
    for (int i = 0; i < 7; i++) {
        // Draw from the slot's candidates in random order, take the first unused one (stage 9 is
        // never used; if all candidates are used, take one anyway).
        int n = kCandN[i], order[4], pick = -1;
        for (int k = 0; k < n; k++)
            order[k] = k;
        for (int k = 1; k < n; k++)
            std::swap(order[k], order[std::rand() % (k + 1)]);
        for (int k = 0; k < n; k++) {
            int c = kCand[i][order[k]];
            if (c != 9 && !stage_used[c]) {
                pick = c;
                break;
            }
        }
        if (pick < 0)
            pick = kCand[i][order[0]];
        stage_used[pick] = true;
        stage_[i] = pick;
    }
    stage_[7] = 11; // HON-MARU, the arcade's last stage
}

void ArcadeScreen::push_fight(Engine& eng) {
    Engine::Options& o = eng.options_mut();
    o.file0 = sel_.file;
    o.file1 = opp_file_[slot_];
    o.stage = stage_[slot_];
    fight_result_ = 0;
    auto s = std::make_unique<FightScreen>();
    std::string err;
    if (!s->init(eng, err)) {
        err_ = err;
        std::fprintf(stderr, "arcade: fight init failed: %s\n", err.c_str());
        quit_requested = true;
        return;
    }
    s->set_end_result(&fight_result_);
    eng.push_screen(std::move(s));
    phase_ = FIGHTING;
    std::fprintf(stderr, "arcade: fight %d/8 file %d vs %d stage %d\n", slot_ + 1, sel_.file,
                 opp_file_[slot_], stage_[slot_]);
}

void ArcadeScreen::draw(Engine& eng, Framebuffer& fb) {
    switch (phase_) {
    case SELECT:
        select_.draw(eng, fb);
        if (select_.quit_requested) {
            if (sel_.decided) {
                build_ladder();
                push_fight(eng);
            } else
                quit_requested = true; // cancelled
        }
        break;
    case FIGHTING:
        // The fight screen sits above us; this runs again once it pops.
        if (fight_result_ == 1) {
            wins_++;
            if (++slot_ >= 8) {
                phase_ = DONE; // the ending movie is open
                quit_requested = true;
            } else
                push_fight(eng);
        } else {
            phase_ = DONE; // lost or drawn: CONTINUE? is open
            quit_requested = true;
        }
        break;
    case DONE:
        quit_requested = true;
        break;
    }
    if (!err_.empty())
        fb.text(8, 8, "arcade: " + err_, rgba(255, 80, 80));
}

void ArcadeScreen::on_pad(Engine& eng, uint32_t pressed) {
    if (phase_ == SELECT)
        select_.on_pad(eng, pressed);
}

} // namespace t4r
