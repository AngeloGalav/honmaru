#pragma once

// Developer aids, all from the environment (docs/dev/TESTING.md): where the game starts, scripted buttons, words written into its
// RAM, pictures and RAM kept as files, automatic players.

#include "game/game.h"

namespace t4r {

class App;

bool start_game(Game& game, std::string& err);                        // T4R_BOOT_MODE, T4R_MENU_SEED, and the aids that hook in
u32 scripted_buttons(const std::string& script, int frame);           // --pad: PadButton bits
void after_frame(App& app, Game& game);                               // T4R_FRAME_DIR, T4R_FRAME_STEP, T4R_FRONT_DUMP

} // namespace t4r
