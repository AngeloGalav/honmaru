#include "app/mode_screen.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "app/engine.h"
#include "app/fight_screen.h"
#include "app/framebuffer.h"
#include "disc/elf.h"
#include "save/rankings.h"

namespace t4r {

namespace {
// Stage candidates per arcade ladder slot (fn 0x001E7240, modes.md §5.2); slot 7 is stage 11.
const int kCand[7][4] = {{0, 2, 5}, {3, 4}, {3, 4, 8}, {0, 2, 5}, {1, 6}, {3, 8, 7}, {1, 6}};
const int kCandN[7] = {3, 2, 3, 3, 2, 3, 2};
constexpr int kHeihachiFile = 52; // file 52/53, costume 0 (the fixed slot-7 entry, mask 1)
constexpr u32 kStory = 0x002B8E60; // 23 x 0x38 story ladders (modes.md §5.3)

int ctz(int mask) {
    int c = 0;
    while (!(mask & 1) && c < 3)
        mask >>= 1, c++;
    return c;
}
} // namespace

bool ModeScreen::init(Engine& eng, int kind, std::string& err) {
    kind_ = kind;
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    if (!elf.load(raw, err) || !text_.load_program(elf, err) ||
        !text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    if (!select1_.init(eng, sel1_, err))
        return false;
    if ((kind_ == 3 || kind_ == 4) && !select2_.init(eng, sel2_, err))
        return false;
    return true;
}

bool ModeScreen::init_preselected(Engine& eng, int kind, const Picks& pk, std::string& err) {
    if (!init(eng, kind, err))
        return false;
    sel1_ = {true, pk.slot0, pk.file0};
    sel2_ = {true, pk.slot1, pk.file1};
    team1_ = pk.team0;
    team2_ = pk.team1;
    pick_stage_ = pk.stage;
    own_ladder_ = pk.fights;
    if (kind_ == 4 && team2_.empty()) // the CPU team: random fighters, as many as the player's
        for (size_t i = 0; i < std::max<size_t>(team1_.size(), 1); i++)
            team2_.push_back(random_opponent());
    phase_ = PRESELECTED;
    return true;
}

int ModeScreen::random_opponent() {
    int s, guard = 0;
    do {
        s = std::rand() % 19; // never 19/20 (the shared-list slots, menus.md §8)
    } while ((s == sel1_.slot || used_[s] || excluded_[s]) && ++guard < 100);
    used_[s] = 1;
    return select1_.file_at(s);
}

int ModeScreen::random_stage() {
    return std::rand() % 9; // 0..8: the arcade pool without the story-only stages
}

void ModeScreen::build_arcade() {
    for (int i = 0; i < 7; i++)
        fights_.push_back({random_opponent(), -1});
    fights_.push_back({kHeihachiFile, 11}); // slot 7: HEIHACHI on HON-MARU, always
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
        fights_[size_t(i)].second = pick;
    }
}

void ModeScreen::build_story(Engine& eng) {
    // The story ladder of the chosen character's story index (modes.md §5.3): fixed rival
    // entries and stages from the table, random for the rest (as Arcade).
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    std::string err;
    int story = select1_.story_index(sel1_.file);
    if (story < 0 || story >= 23 || !elf.load(raw, err)) {
        build_arcade();
        return;
    }
    ByteSpan e = elf.at(kStory + 0x38 * u32(story), 0x38);
    if (e.size() < 0x38) {
        build_arcade();
        return;
    }
    int nf = std::min(9, std::max(1, int(rd32(e, 0))));
    u32 xn = rd32(e, 0x30), xp = rd32(e, 0x34);
    for (u32 i = 0; i < xn && i < 22; i++)
        excluded_[rd8(elf.at(xp + i, 1), 0)] = 1;
    int fixed_file[9] = {}, fixed_stage[9] = {}; // stage 0 means unset (stages are numbered from 0)
    u32 on = rd32(e, 0x20), op = rd32(e, 0x24);
    for (u32 i = 0; i < on; i++) {
        ByteSpan o = elf.at(op + 3 * i, 3);
        if (o.size() < 3 || rd8(o, 0) >= 9)
            continue;
        fixed_file[rd8(o, 0)] = select1_.file_at(rd8(o, 1), ctz(rd8(o, 2)));
    }
    u32 sn = rd32(e, 0x28), sp = rd32(e, 0x2C);
    for (u32 i = 0; i < sn; i++) {
        ByteSpan o = elf.at(sp + 3 * i, 3);
        if (o.size() < 3 || rd8(o, 0) >= 9)
            continue;
        fixed_stage[rd8(o, 0)] = int(rd8(o, 1)) + 1;
    }
    for (int i = 0; i < nf; i++)
        fights_.push_back({fixed_file[i] ? fixed_file[i] : random_opponent(),
                           fixed_stage[i] ? fixed_stage[i] - 1 : random_stage()});
}

void ModeScreen::build_ladder(Engine& eng) {
    if (!own_ladder_.empty()) {
        fights_ = own_ladder_;
        return;
    }
    switch (kind_) {
    case 0:
        build_arcade();
        break;
    case 2:
        build_story(eng);
        break;
    case 3:
        fights_.push_back({sel2_.file, pick_stage_ >= 0 ? pick_stage_ : random_stage()}); // VS: the pair as chosen
        break;
    case 7: // Practice and Training: the partner and stage picked on the ported select, if any
    case 8:
        if (sel2_.file >= 0) {
            fights_.push_back({sel2_.file, pick_stage_ >= 0 ? pick_stage_ : random_stage()});
            break;
        }
        [[fallthrough]];
    case 6: // Survival: random fights until a loss, the first one here
        fights_.push_back({random_opponent(), random_stage()});
        break;
    }
}

void ModeScreen::push_fight(Engine& eng, int opp_file, int stage) {
    Engine::Options& o = eng.options_mut();
    o.file0 = kind_ == 4 ? team1_[size_t(team_i1_)] : sel1_.file;
    o.file1 = opp_file;
    o.stage = stage;
    cur_opp_ = opp_file;
    cur_stage_ = stage;
    if (o.lose_fight == slot_ + 1)
        o.ko_list = "p200,p700"; // scripted loss (headless tests)
    fight_result_ = 0;
    auto s = std::make_unique<FightScreen>();
    std::string err;
    if (!s->init(eng, err)) {
        err_ = err;
        std::fprintf(stderr, "mode %d: fight init failed: %s\n", kind_, err.c_str());
        quit_requested = true;
        return;
    }
    s->set_end_result(&fight_result_);
    eng.push_screen(std::move(s));
    phase_ = FIGHTING;
    std::fprintf(stderr, "mode %d: fight %d file %d vs %d stage %d\n", kind_, slot_ + 1, o.file0,
                 o.file1, o.stage);
}

void ModeScreen::push_team_fight(Engine& eng) {
    push_fight(eng, team2_[size_t(team_i2_)], random_stage());
}

void ModeScreen::on_clear(Engine& eng) {
    // fn 0x1EC248 (saves.md §5.2.2): the unlock chain run when the ladder is cleared.
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    std::string err;
    if (!elf.load(raw, err))
        return;
    int cid = select1_.char_id_of(sel1_.file);
    if (cid < 0 || cid >= 23)
        return;
    clear_name_ = short_name(elf, cid); // the ENDING/RESULTS screen text
    uint8_t* prog = eng.progress();
    auto word = [&](int off) -> uint64_t {
        uint64_t v = 0;
        std::memcpy(&v, prog + off, 8);
        return v;
    };
    auto set_word = [&](int off, uint64_t v) { std::memcpy(prog + off, &v, 8); };
    auto apply = [&](u32 list, int count) { // 3-byte entries: {0, char, mask} | {1, bit, _}
        for (int i = 0; i < count; i++) {
            ByteSpan e = elf.at(list + 3 * u32(i), 3);
            if (e.size() < 3)
                break;
            if (rd8(e, 0) == 0 && rd8(e, 1) < 0x28)
                prog[0x60 + size_t(rd8(e, 1))] |= rd8(e, 2);
            else if (rd8(e, 0) == 1)
                set_word(0x58, word(0x58) | (uint64_t(1) << (rd8(e, 1) & 31)));
        }
    };
    ByteSpan chain = elf.at(0x0030F7E8 + 12 * u32(cid), 12);
    if (chain.size() < 12)
        return;
    if (rd32(chain, 0) != 0)
        apply(rd32(chain, 4), 3); // the i0 lists hold one entry plus zero padding
    if (word(0x40) >> cid & 1)
        return; // already cleared with this character
    set_word(0x40, word(0x40) | (uint64_t(1) << cid));
    u32 slot = rd32(chain, 8);
    if (slot >= 9 || (word(0x50) >> slot & 1))
        return;
    set_word(0x50, word(0x50) | (uint64_t(1) << slot));
    ByteSpan l = elf.at(0x0030F7A0 + 8 * slot, 8);
    if (l.size() >= 8)
        apply(rd32(l, 4), int(rd32(l, 0)));
    std::fprintf(stderr, "mode %d: cleared with char %d, slot %u\n", kind_, cid, slot);
}

void ModeScreen::record_survival(Engine& eng) {
    // The survival run ends: insert the win count into ranking table 2 (fn 0x001EA330).
    if (kind_ != 6 || !sel1_.decided || eng.rankings().size() != size_t(kRankingsSize))
        return;
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    std::string err;
    if (!elf.load(raw, err))
        return;
    int cid = select1_.char_id_of(sel1_.file);
    std::string nm = short_name(elf, cid);
    int r = rankings_insert_survival(eng.rankings().data(), cid, nm.c_str(), sel1_.file, slot_);
    std::fprintf(stderr, "mode 6: %d wins (%s), ranking slot %d\n", slot_, nm.c_str(), r);
}

void ModeScreen::draw(Engine& eng, Framebuffer& fb) {
    switch (phase_) {
    case SELECT_P1:
        select1_.draw(eng, fb);
        if (select1_.quit_requested) {
            if (!sel1_.decided) {
                quit_requested = true; // cancelled
                break;
            }
            if (kind_ == 4) { // Team Battle: three picks, then P2
                team1_.push_back(sel1_.file);
                if (team1_.size() < 3)
                    select1_.reset();
                else {
                    select2_.set_cursor(10);
                    phase_ = SELECT_P2;
                }
            } else if (kind_ == 3) {
                select2_.set_cursor(10); // P2 starts on PAUL
                phase_ = SELECT_P2;
            } else {
                build_ladder(eng);
                push_fight(eng, fights_[0].first, fights_[0].second);
            }
        }
        break;
    case PRESELECTED: // the ported select has chosen: straight to the fights
        if (kind_ == 4)
            push_team_fight(eng);
        else {
            build_ladder(eng);
            push_fight(eng, fights_[0].first, fights_[0].second);
        }
        break;
    case SELECT_P2:
        select2_.draw(eng, fb);
        if (select2_.quit_requested) {
            if (!sel2_.decided)
                quit_requested = true;
            else if (kind_ == 4) {
                team2_.push_back(sel2_.file);
                if (team2_.size() < 3)
                    select2_.reset();
                else
                    push_team_fight(eng);
            } else {
                build_ladder(eng);
                push_fight(eng, fights_[0].first, fights_[0].second);
            }
        }
        break;
    case FIGHTING:
        // The fight screen sits above us; this runs again once it pops.
        if (kind_ == 4) { // winner stays, the loser sends in the next fighter
            if (fight_result_ == 1)
                team_i2_++;
            else
                team_i1_++;
            if (team_i1_ >= int(team1_.size()) || team_i2_ >= int(team2_.size())) {
                phase_ = DONE;
                quit_requested = true;
            } else
                push_team_fight(eng);
        } else if (fight_result_ == 1) {
            if (kind_ == 6) { // Survival: keep random fights coming until a loss
                ++slot_;
                push_fight(eng, random_opponent(), random_stage());
            } else if (++slot_ >= int(fights_.size())) {
                if (kind_ == 0 || kind_ == 2) {
                    on_clear(eng); // the game runs the unlock chain before the ending
                    std::fprintf(stderr, "mode %d: cleared, ending placeholder\n", kind_);
                    phase_ = ENDING; // fn 0x1E0580 plays the ending movie (mode 8, open D14)
                    end_timer_ = 300;
                } else {
                    phase_ = DONE;
                    quit_requested = true;
                }
            } else
                push_fight(eng, fights_[size_t(slot_)].first, fights_[size_t(slot_)].second);
        } else if (kind_ == 0 || kind_ == 2 || kind_ == 6) {
            // Lost: CONTINUE? (the game's stage-16 screen; the countdown length is ours).
            phase_ = CONTINUE;
            cont_timer_ = 600;
            cont_yes_ = true;
        } else {
            phase_ = DONE;
            quit_requested = true;
        }
        break;
    case CONTINUE:
        fb.clear(rgba(0, 0, 0));
        if (--cont_timer_ <= 0) { // time up: NO
            record_survival(eng);
            phase_ = DONE;
            quit_requested = true;
            break;
        }
        char buf[48];
        std::snprintf(buf, sizeof buf, "CONTINUE? %d", (cont_timer_ + 59) / 60);
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 220, 160, 1, 4, 128, buf);
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 260, 220, 1, cont_yes_ ? 7 : 6, 128,
                   "YES");
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 260, 250, 1, cont_yes_ ? 6 : 7, 128,
                   "NO");
        break;
    case ENDING: {
        // fn 0x1E0580 plays the character's ending movie through the mode-8 MPEG-2 player
        // (modes.md §3). The decoder is open decision D14; until then a placeholder stands in.
        fb.clear(rgba(0, 0, 0));
        if (--end_timer_ <= 0) {
            phase_ = RESULTS;
            std::fprintf(stderr, "mode %d: results\n", kind_);
            break;
        }
        text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 180, 1, 7, 128,
                           "CONGRATULATIONS", 1.0f);
        text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 220, 1, 4, 128,
                           clear_name_.c_str(), 1.0f);
        break;
    }
    case RESULTS:
        // Mode 9's results screen (its CHAMPION string, modes.md §2); ranking/name entry open.
        fb.clear(rgba(0, 0, 0));
        text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 180, 1, 7, 128, "CHAMPION",
                           1.0f);
        text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 220, 1, 4, 128,
                           clear_name_.c_str(), 1.0f);
        break;
    case DONE:
        quit_requested = true;
        break;
    }
    if (!err_.empty())
        fb.text(8, 8, "mode: " + err_, rgba(255, 80, 80));
}

void ModeScreen::on_pad(Engine& eng, uint32_t pressed) {
    if (phase_ == SELECT_P1)
        select1_.on_pad(eng, pressed);
    else if (phase_ == SELECT_P2)
        select2_.on_pad(eng, pressed);
    else if (phase_ == CONTINUE) {
        if (pressed & (kPadUp | kPadDown | kPadLeft | kPadRight))
            cont_yes_ = !cont_yes_;
        if (pressed & (kPadCircle | kPadCross | kPadStart)) {
            if (cont_yes_)
                push_fight(eng, cur_opp_, cur_stage_); // retry the same fight
            else {
                record_survival(eng);
                phase_ = DONE; // GAME OVER
                quit_requested = true;
            }
        }
    } else if (phase_ == ENDING) {
        if (pressed) {
            std::fprintf(stderr, "mode %d: ending skipped\n", kind_);
            phase_ = RESULTS; // skip the placeholder (the movie player skips on input too)
        }
    } else if (phase_ == RESULTS) {
        if (pressed & (kPadCircle | kPadCross | kPadStart)) {
            std::fprintf(stderr, "mode %d: results done\n", kind_);
            phase_ = DONE;
            quit_requested = true;
        }
    }
}

} // namespace t4r
