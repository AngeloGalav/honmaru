#include "game/port_menu.h"

#include <algorithm>
#include <bit>

#include "base/ee_float.h"
#include "fight/dispatch.h"

namespace t4r {

namespace {

constexpr u32 kSub = 0x357D44, kPageBlock = 0x1E34C20, kGameBlock = 0x1E34C70, kSaveBlock = 0x1E34DB0, kHelpBox = 0x1E34900;
constexpr u32 kUnlocks = 0x30F7A0, kChains = 0x30F7E8;
constexpr int kFirstRow = 132, kRow = 24; // the layout's height of the first row, and between rows
constexpr u32 kRight = 1 << 13, kLeft = 1 << 15, kDown = 1 << 14, kUp = 1 << 12, kConfirm = 0x60, kBack = 0x90;
constexpr int kEffects = 213; // of the common bank (sound.md §3.2), the first being none
constexpr int kNames = 22;

u32 call(std::span<u8> ram, u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) {
    return fight::hook_call_f(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
}
void sfx(std::span<u8> ram, u32 n) { call(ram, 0x2248A0, {n, 0, 0x100}); }

// The game's page of its options: its record and its items, and what the page shows of each (menus.md §3).
constexpr u32 kGamePage = 0x2B9E08, kItem = 0x18, kTheaterOpen = 0x1EC490;
constexpr size_t kSelectTime = 6, kAccuracy = 7, kDefaults = 8, kLockAgain = 5; // our rows, between the game's six and DEFAULT; the cheats' last
std::string help_of(std::span<const u8> ram, u32 text) { // a text of the options' own (0x248758)
    const u32 at = rd32(ram, 0x1CE50E0 + 12 * text), n = rd32(ram, 0x1CE50E0 + 12 * text + 4);
    return u64(at) + n <= ram.size() && n < 0x300 ? std::string(ram.begin() + at, ram.begin() + at + n) : "";
}

// What is locked, by the game's own tables (saves.md §5.2): each list of the ladder's rewards, the characters' own ones, the bits.
enum Unlock { kFighters, kCostumes, kStages, kTheater, kEverything };
bool given(std::span<const u8> ram, u32 save, u32 list) {
    const u32 n = rd32(ram, list), at = rd32(ram, list + 4);
    for (u32 k = 0; k < n; k++) {
        const u32 e = at + 3 * k;
        if (ram[e] == 0 ? (ram[save + 0x60 + ram[e + 1]] & ram[e + 2]) != ram[e + 2] : (rd64(ram, save + 0x58) >> ram[e + 1] & 1) == 0)
            return false;
    }
    return true;
}
template <class Each>
void each_list(std::span<const u8> ram, Unlock what, Each each) {
    if (what == kFighters)
        for (u32 s = 0; s < 9; s++)
            each(kUnlocks + 8 * s);
    if (what == kCostumes)
        for (u32 c = 0; c < 19; c++)
            if (const u32 at = kChains + 12 * c; rd32(ram, at) != 0 && ram[rd32(ram, at + 4)] == 0)
                each(at);
}
bool unlocked(std::span<const u8> ram, Unlock what) {
    const u32 save = 0x36C2B8;
    switch (what) {
    case kStages: return (rd64(ram, save + 0x58) & 0x10400) == 0x10400;
    case kTheater: return ram[save + 0x75] != 0 && (rd64(ram, save + 0x48) & 0x7FFFFF) == 0x7FFFFF;
    case kEverything: return unlocked(ram, kFighters) && unlocked(ram, kCostumes) && unlocked(ram, kStages) && unlocked(ram, kTheater);
    default: {
        bool all = true;
        each_list(ram, what, [&](u32 list) { all = all && given(ram, save, list); });
        return all;
    }
    }
}
void unlock(std::span<u8> ram, Unlock what) {
    const u32 save = call(ram, 0x1E2050);
    switch (what) {
    case kFighters:
        wr64(ram, save + 0x50, rd64(ram, save + 0x50) | 0x1FF); // what a ladder won would give is given
        [[fallthrough]];
    case kCostumes: each_list(ram, what, [&](u32 list) { call(ram, 0x1EC100, {save, list}); }); break;
    case kStages: call(ram, 0x1EC0B8, {save, 10}), call(ram, 0x1EC0B8, {save, 16}); break;
    case kTheater:
        call(ram, 0x1EC450);
        wr64(ram, save + 0x48, rd64(ram, save + 0x48) | 0x7FFFFF); // the stories' ends, by character
        break;
    case kEverything:
        for (Unlock each : {kFighters, kCostumes, kStages, kTheater})
            unlock(ram, each);
        break;
    }
    call(ram, 0x231AE8); // the auto save, where it is on
}
// As a new game has them: nothing won (+0x40, +0x50), no story ended, no stage, no costume, no Theater, nor the news of it. What was won can be
// won again. The options, the records and the replays stay.
void lock_again(std::span<u8> ram) {
    const u32 save = call(ram, 0x1E2050);
    std::fill_n(ram.begin() + save + 0x40, 0x36, u8(0));
    ram[save + 0x38] = 0;
    call(ram, 0x1E22A0, {0, 9}), call(ram, 0x1E22A0, {1, 10}); // a cursor that is held may be on one of them
    call(ram, 0x1E2CC0); // who is there to choose
    call(ram, 0x231AE8);
}

} // namespace

std::string PortMenu::title() const {
    switch (page_) {
    case kDisplay: return "DISPLAY OPTIONS";
    case kCheats: return "CHEATS";
    case kExtras: return "EXTRAS";
    case kGame: return "GAME OPTIONS";
    default: return "OPTIONS";
    }
}

std::vector<PortMenu::Row> PortMenu::rows(std::span<const u8> ram) const {
    std::vector<Row> r;
    switch (page_) {
    case kHub:
        r = {{"GAME OPTIONS", "", "Adjust game settings such as Difficulty and Round Time."},
             {"SOUND OPTIONS", "", "Adjust the speaker output and the volumes."},
             {"CONTROLLER SETUP", "", "Change what each button does."},
             {"DISPLAY", "", "Screen, resolution, shape of the picture and filtering."},
             {"RECORDS", "", "See the records of each mode."},
             {"SAVE DATA", "", "Save and load the options, unlocks and records."},
             {"CHEATS", "", "Unlock fighters, costumes, stages and the Theater, or lock them."},
             {"EXTRAS", "", "Listen to the sounds and the announcer."}};
        if (on_.can_quit())
            r.push_back({"QUIT GAME", "", "Close the game."});
        r.push_back({"EXIT", "", "Return to Mode Select.", true, true});
        break;
    case kDisplay:
        for (Setting& s : on_.display())
            r.push_back({s.name, s.values.empty() ? "" : s.values[size_t(std::clamp(s.value, 0, int(s.values.size()) - 1))], s.help});
        break;
    case kCheats: {
        const auto line = [&](const char* name, Unlock what, const char* help) {
            const bool is = unlocked(ram, what);
            r.push_back({name, is ? "UNLOCKED" : "LOCKED", help, is});
        };
        line("ALL FIGHTERS", kFighters, "The nine fighters that Arcade and Story give one by one.");
        line("ALL COSTUMES", kCostumes, "The costumes that a fighter's own victory gives.");
        line("ALL STAGES", kStages, "The two stages that must be won.");
        line("THEATER", kTheater, "The Theater in Mode Select, with every story and film.");
        line("EVERYTHING", kEverything, "All of the above.");
        r.push_back({"LOCK EVERYTHING AGAIN", asked_ == 0 ? "" : asked_ == 1 ? "NO" : "YES",
                     asked_ == 0 ? "Lock all of it again, as in a new game." : "What you have won yourself is locked too.\nOptions, records and replays stay.", asked_ != 2});
        break;
    }
    case kExtras:
        r = {{"SOUND EFFECT", std::to_string(effect_), "Choose with left and right, listen with the \xF0\x65 button."},
             {"ANNOUNCER", std::to_string(name_ + 1), "The fighters' names. Listen with the \xF0\x65 button."},
             {"STOP SOUND", "", "Silence."}};
        break;
    case kGame: {
        const auto at = [&](u32 k) { return u32(ram[rd32(ram, rd32(ram, kGamePage) + kItem * k)]); };
        static constexpr const char* kLevels[5] = {"EASY", "MEDIUM", "HARD", "VERY HARD", "ULTRA HARD"};
        static constexpr const char* kTimes[6] = {"30", "40", "60", "80", "99", "NO LIMIT"};
        const u32 level = std::min(at(0), 4u), rounds = std::min(at(1), 4u), time = std::min(at(2), 5u);
        r = {{"DIFFICULTY LEVEL", kLevels[level], help_of(ram, 0x1A + level), level == 1},
             {"ROUNDS", std::to_string(rounds + 1), help_of(ram, 0x1F + rounds), rounds == 1},
             {"ROUND TIME", kTimes[time], help_of(ram, time < 5 ? 0x24 + time : theater_ ? 0x91 : 0x29), time == 2}};
        static constexpr const char* kSwitches[3][3] = {{"GUARD DAMAGE", "OFF", "ON"}, {"CHARACTER SELECT CURSOR", "DEFAULT", "HOLD"}, {"QUICK SELECT", "OFF", "ON"}};
        for (u32 k = 0; k < 3; k++) {
            const u32 on = std::min(at(3 + k), 1u);
            r.push_back({kSwitches[k][0], kSwitches[k][1 + on], help_of(ram, 0x2A + 2 * k + on), on == 0});
        }
        const bool endless = on_.endless_select();
        r.push_back({"CHARACTER SELECT TIME", endless ? "NO LIMIT" : "30", endless ? "Choose your fighter without a time limit.\n \nPress \xF0\x43\xF0\x44 to change setting." : "Choose your fighter within 30 seconds.\n \nPress \xF0\x43\xF0\x44 to change setting.", !endless});
        const bool fast = on_.fast_math();
        r.push_back({"FIGHT ACCURACY", fast ? "FAST MATH" : "PS2", fast ? "Quicker. A fight may go a little differently than on the PS2.\n \nPress \xF0\x43\xF0\x44 to change setting." : "Fights are worked out as on the PS2.\n \nPress \xF0\x43\xF0\x44 to change setting.", !fast});
        r.push_back({"DEFAULT", asked_ == 0 ? "" : asked_ == 1 ? "NO" : "YES", help_of(ram, asked_ == 0 ? 0x30 : asked_ == 1 ? 0x4C : 0x4D)});
        break;
    }
    }
    if (page_ != kHub)
        r.push_back({"EXIT", "", "Return to Options.", true, true});
    return r;
}

void PortMenu::go(std::span<u8> ram, Page page) {
    if (page_ == kHub)
        hub_row_ = row_;
    page_ = page;
    row_ = page == kHub ? hub_row_ : 0;
    since_ = asked_ = 0;
    call(ram, 0x279130); // the pages come in again
    wr32(ram, kPageBlock + 0x30, 1);
}

void PortMenu::change(std::span<u8> ram, size_t row, int by) {
    const auto round = [](int v, int n) { return n <= 0 ? 0 : (v + n) % n; };
    if (page_ == kDisplay) {
        const std::vector<Setting> all = on_.display();
        if (row >= all.size() || all[row].values.size() < 2)
            return;
        sfx(ram, 0xB);
        on_.set_display(row, round(all[row].value + by, int(all[row].values.size())));
    } else if (page_ == kExtras && row < 2) {
        sfx(ram, 0xB);
        if (row == 0) effect_ = 1 + round(effect_ - 1 + by, kEffects);
        if (row == 1) name_ = round(name_ + by, kNames);
    } else if (page_ == kGame && row < kSelectTime) {
        call(ram, 0x1E1710, {kGamePage, rd32(ram, kGamePage) + kItem * u32(row), u32(by)});
    } else if (page_ == kGame && row == kSelectTime) {
        sfx(ram, 0xB);
        on_.set_endless_select(!on_.endless_select());
    } else if (page_ == kGame && row == kAccuracy) {
        sfx(ram, 0xB);
        on_.set_fast_math(!on_.fast_math());
    } else if (asked_ != 0 && ((page_ == kGame && row == kDefaults) || (page_ == kCheats && row == kLockAgain))) {
        sfx(ram, 0xB);
        asked_ = 3 - asked_;
    }
}

void PortMenu::press(std::span<u8> ram, size_t row) {
    if (page_ == kHub) {
        static constexpr int kGoes[8] = {-kGame, 4, 5, -kDisplay, 6, 8, -kCheats, -kExtras}; // the handler's own pages, or ours
        sfx(ram, 8);
        if (row < 8 && kGoes[row] > 0) {
            hub_row_ = row;
            call(ram, 0x197A18, {u32(kGoes[row])});
            call(ram, 0x279130);
        } else if (row < 8) {
            go(ram, Page(-kGoes[row]));
        } else if (shown_[row].leaves) {
            hub_row_ = row_ = 0;
            call(ram, 0x197A18, {9});
        } else {
            on_.quit();
        }
        return;
    }
    if (shown_[row].leaves) {
        sfx(ram, 8);
        go(ram, kHub);
        return;
    }
    if (page_ == kDisplay)
        change(ram, row, 1);
    if (page_ == kCheats && row < kLockAgain) {
        sfx(ram, 8);
        unlock(ram, Unlock(row));
    }
    if (page_ == kCheats && row == kLockAgain) { // asked first
        sfx(ram, asked_ == 2 ? 8 : 0xB);
        if (asked_ == 2)
            lock_again(ram);
        asked_ = asked_ == 0 ? 1 : 0;
    }
    if (page_ == kExtras) {
        if (row == 0)
            sfx(ram, u32(effect_));
        if (row == 1)
            call(ram, 0x224A48, {0, call(ram, 0x1E2C90, {u32(name_)}), 1, 0x100});
        if (row == 2) // the effects' voices, and the streams that speak
            call(ram, 0x224C60, {0}), call(ram, 0x224B58, {0}), call(ram, 0x224B78);
    }
    if (page_ == kGame && row == kDefaults) { // asked first, as on the console
        sfx(ram, asked_ == 2 ? 8 : 0xB);
        if (asked_ == 2) {
            call(ram, 0x1E15D0, {kGamePage});
            on_.set_endless_select(false);
            on_.set_fast_math(false);
        }
        asked_ = asked_ == 0 ? 1 : 0;
    }
}

// The console's navigator (0x1E17B0) takes triangle and square like the cross. Here they answer DEFAULT's question with no, or leave the page.
void PortMenu::back_from_game_page(std::span<u8> ram) {
    constexpr u32 kPages = 0x2B9DF0, kPageSize = 0x18, kHeld = 0x356020, kEdges = 0x356028, kPulses = 0x356030, kButtonsLine = 8;
    const u32 sub = rd32(ram, kSub);
    if ((sub != 4 && sub != 5 && sub != 8) || rd32(ram, 0x1CD58C0) % 0x10000 != 0) // RECORDS leaves by itself; a box of the saves is up
        return void(tapped_[0] = tapped_[1] = false);
    for (u32 port = 0; port < 2; port++) {
        const u32 pressed = rd32(ram, kEdges + 4 * port);
        const u32 page = kPages + kPageSize * (sub == 5 ? call(ram, 0x1E2950, {port, call(ram, 0x197558)}) : sub == 4 ? 2 : 6);
        if (ram[rd32(ram, page) + kItem * ram[page + 5] + 0x10] == kButtonsLine) { // a button held there is the one to be set: only a tap leaves
            tapped_[port] = ((pressed & kBack) != 0 || tapped_[port]) && (rd32(ram, kPulses + 4 * port) & (kLeft | kRight)) == 0;
            if (!tapped_[port] || (rd32(ram, kHeld + 4 * port) & kBack) != 0)
                continue;
        } else if ((pressed & kBack) == 0) {
            tapped_[port] = false;
            continue;
        }
        tapped_[port] = false;
        wr32(ram, kEdges + 4 * port, pressed & ~kBack);
        const bool asked = ram[page + 6] != 0;
        ram[page + 6] = ram[page + 7] = 0;
        sfx(ram, asked ? 0xB : 8);
        if (asked)
            continue;
        ram[page + 5] = 0;
        call(ram, 0x197A18, {2});
        call(ram, 0x279130);
        return;
    }
}

bool PortMenu::frame(std::span<u8> ram, u32 stack) {
    back_from_game_page(ram);
    if (rd32(ram, kSub) != 2) {
        up_ = false;
        return false;
    }
    if (!letters_.learn(ram)) { // without its lettering, the game's own hub
        up_ = false;
        return false;
    }
    if (!up_) {
        up_ = true;
        since_ = 0;
        row_ = page_ == kHub ? hub_row_ : row_;
        wr32(ram, 0x3576AC, 2);
    }
    ram[0x357898] = 0;
    theater_ = call(ram, kTheaterOpen) != 0;
    shown_ = rows(ram);
    row_ = std::min(row_, shown_.size() - 1);
    const size_t before = row_;
    const Page was = page_;
    const u32 pressed = rd32(ram, 0x356028) | rd32(ram, 0x35602C), pulses = rd32(ram, 0x356030) | rd32(ram, 0x356034);
    if (rd32(ram, 0x1CD58C0) % 0x100 == 0 && since_ > 4) { // no box of the saves is up
        if (pulses & (kUp | kDown)) {
            row_ = (row_ + shown_.size() + (pulses & kDown ? 1 : 0) - (pulses & kUp ? 1 : 0)) % shown_.size();
            if (row_ != before)
                sfx(ram, 0xB);
        }
        if (pulses & (kLeft | kRight))
            change(ram, row_, (pulses & kRight ? 1 : 0) - (pulses & kLeft ? 1 : 0));
        else if (pressed & kConfirm)
            press(ram, row_);
        else if (pressed & kBack && asked_ != 0)
            asked_ = 0, sfx(ram, 0xB);
        else if (pressed & kBack)
            press(ram, shown_.size() - 1); // EXIT
    }
    since_++;
    if (rd32(ram, kSub) != 2) {
        up_ = false;
        return true;
    }
    if (page_ != was || row_ != before)
        told_ = 0;
    if (row_ != before)
        asked_ = 0;
    shown_ = rows(ram);
    call(ram, 0x2791B0, {kPageBlock}); // the frame comes in
    if (shown_[row_].help != help_)
        help_ = shown_[row_].help, told_ = 0;
    told_ = std::min(told_ + 2, help_.size());
    if (told_ > 0 && told_ < help_.size() && u8(help_[told_ - 1]) == 0xF0) // a button's two bytes
        told_++;
    const u32 at = stack - 0x400; // under the routines' frames
    std::copy_n(help_.begin(), told_, ram.begin() + at);
    ram[at + u32(told_)] = 0;
    fight::dispatch_set_sp(at);
    call(ram, 0x234710, {kHelpBox, at, 6, 7});
    fight::dispatch_set_sp(stack);
    return true;
}

void PortMenu::leave() {
    up_ = false;
    page_ = kHub;
    row_ = hub_row_ = asked_ = 0;
}

// The page of the saves is the game's, but for its name.
bool PortMenu::rename_saves(std::span<u8> ram) {
    const u32 o = rd32(ram, kSaveBlock + 4) != 0 ? call(ram, 0x2358F8, {rd32(ram, kSaveBlock + 4), 5}) : 0;
    if (o == 0 || !letters_.ready())
        return false;
    wr32(ram, o + 0x5C, 0); // unseen; its page shows it by a matrix of its own
    return true;
}

void PortMenu::draw_saves(const Canvas& cv) { letters_.draw(cv, 34, 30, "SAVE DATA", MenuLetters::kTitle, {0x80, 0x80, 0x80, 0x80}); }

void PortMenu::draw_objects(std::span<u8> ram) {
    constexpr u32 kOne = 0x3F800000;
    call(ram, 0x24CC60, {}, {kOne});
    call(ram, 0x24CD40, {0x1E34A60, 2}, {kOne});
    call(ram, 0x24CD40, {0x1E349E0, 3}, {kOne});
    call(ram, 0x24CD40, {0x1E34A20, 4}, {kOne});
    if (rd32(ram, 0x3576A8) == 1 || since_ > 17)
        call(ram, 0x24CD40, {0x1E349A0, 6}, {kOne});
    const u32 list = rd32(ram, kPageBlock + 4);
    const auto find = [&](u32 block, u32 id) { return call(ram, 0x2358F8, {rd32(ram, block + 4), id}); };
    // An object of the options drawn at another height, with a colour.
    const auto put = [&](u32 o, float y, std::initializer_list<float> colour, float fade) {
        if (o == 0)
            return;
        u8 kept[0xC0];
        const u32 first = rd32(ram, o + 0x68), next = first + 0x30 + 0x10 * rd32(ram, first + 4);
        std::copy_n(ram.begin() + o, 0x60, kept);
        std::copy_n(ram.begin() + first + 0x20, 16, kept + 0x60), std::copy_n(ram.begin() + next + 0x20, 16, kept + 0x70);
        wr32(ram, o + 0x44, std::bit_cast<u32>(y));
        wr32(ram, o + 0x5C, std::bit_cast<u32>(fade));
        wr16(ram, o + 0x52, 1);
        for (u32 at : {first, next})
            for (u32 k = 0; const float c : colour)
                wr32(ram, at + 0x20 + 4 * k++, std::bit_cast<u32>(c));
        call(ram, 0x236EB8, {o});
        std::copy_n(kept, 0x60, ram.begin() + o);
        std::copy_n(kept + 0x60, 16, ram.begin() + first + 0x20), std::copy_n(kept + 0x70, 16, ram.begin() + next + 0x20);
    };
    if (list == 0)
        return;
    if (const u32 o = find(kPageBlock, 7)) // the help's box
        wr16(ram, o + 0x52, 1), call(ram, 0x2367E8, {o, 0x1E34960});
    const float in = std::min(float(since_) / 12, 1.0f);
    const auto height = [&](size_t row) { return float(kFirstRow - kRow * int(row)); };
    const float pulse = std::bit_cast<float>(call(ram, 0x2481F8, {since_ <= 1 ? 1u : 0u}));
    put(find(kPageBlock, 0x6E), height(row_) - 6, {0.16f, 0.16f, 0.47f, 0.4f}, pulse * in);
    const u32 line = find(kPageBlock, 100), square = find(kPageBlock, 400), arrow = find(kGameBlock, 300);
    for (size_t k = 0; k < shown_.size(); k++) {
        put(line, height(k) - 11, {0.8f, 1.0f, 1.0f, 0.2f}, in);
        const bool leads = page_ == kHub || shown_[k].leaves; // to another page
        const float bright = k == row_ ? 1.0f : 0.3f;
        if (leads && page_ == kHub && shown_[k].leaves)
            put(square, height(k), {0.31f, 0.31f, 0.31f, k == row_ ? 0.5f : 0.3f}, in);
        else if (leads)
            put(square, height(k), {0, 0, 0.78f, bright}, in);
        else if (k == row_)
            put(arrow, height(k), {0.78f, 0.38f, 0, 0.5f}, in);
    }
}

void PortMenu::draw(std::span<const u8>, const Canvas& cv) {
    if (!up_)
        return;
    const float in = std::min(float(since_) / 12, 1.0f);
    const int alpha = int(0x80 * in), slide = int(40 * (1 - in) * (1 - in));
    letters_.draw(cv, 34, 30, title(), MenuLetters::kTitle, {0x80, 0x80, 0x80, alpha});
    for (size_t k = 0; k < shown_.size(); k++) {
        const int y = 224 - (kFirstRow - kRow * int(k)) - 12;
        const bool here = k == row_;
        letters_.draw(cv, 51 - slide, y, shown_[k].name, MenuLetters::kName, here ? std::array{200, 97, 0, alpha} : std::array{0x80, 0x80, 0x80, alpha});
        if (const std::string& v = shown_[k].value; !v.empty())
            letters_.draw(cv, 590 + slide - letters_.width(v, MenuLetters::kValue), y, v, MenuLetters::kValue,
                          shown_[k].usual ? std::array{0, 200, 0, alpha} : std::array{200, 64, 0, alpha});
    }
}

} // namespace t4r
