#include "game.h"
#include "game_entry.h"

namespace {
void configure_game(gbarecomp::RunOptions& opts, bool) {
    opts.builtin_game_name = "Harvest Moon: More Friends of Mineral Town";
    opts.builtin_rom_sha1 = "3aa4d46cbbf152e440942acd5f5d37ddc7b05e1d";
    opts.builtin_rom_crc32 = 0x1736b957u;
    opts.bios_free_supported = true;
    opts.mod_game_id = "mfomt-us";
    opts.launcher_native_save_bytes = 32768;
    opts.launcher_region = "USA";
    opts.launcher_game_config = GBARECOMP_DEFAULT_GAME_CONFIG;
    opts.diagnostic_replay_default = false;
    opts.expose_assist_tools = true;
    opts.save_state_slot_count = 10;
    opts.rewind_history_seconds = 30;
    opts.autosave_interval_seconds = 60;
    opts.resume_suspend_state_on_launch = true;
    opts.freely_resizable_window = true;
    opts.launcher_expose_sharp_filter = true;
    mfomt::view::configure(opts);
    mfomt::controls::configure(opts);
    mfomt::legend::configure(opts);
    mfomt::pixels::configure(opts);
}
}  // namespace

namespace gbarecomp {
GameEntry game_entry() { return {configure_game, nullptr}; }
}  // namespace gbarecomp
