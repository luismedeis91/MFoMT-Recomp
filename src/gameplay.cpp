#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "game.h"
#include "gba_bus.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"
#include "runtime_bus_bridge.h"

namespace mfomt::gameplay {
namespace {
constexpr const char* kPackage = "mfomt.gameplay";
constexpr std::uint32_t kUpdateWorld = 0x08017DB8, kAdjustStamina = 0x0800EA84, kAdjustFatigue = 0x0800EB08;
constexpr std::uint32_t kTickCount = 0x1044, kMoney = 0x1AB8;
constexpr int kTicksPerMinute = 25;

int clock_percent = 100, stamina_percent = 100, fatigue_percent = 100;
std::uint32_t money_floor = 0;

int option(const char* feature, const char* id, int fallback) {
    const char* v = gba_mod_option_value(kPackage, feature, id);
    return v ? std::atoi(v) : fallback;
}

int scaled(int amount, int percent) {
    static int rest = 0;
    rest += amount * percent;
    const int out = rest / 100;
    rest -= out * 100;
    return out;
}

void run_clock(std::uint32_t world) {
    static int seen = 0, credit = 0;
    int tick = static_cast<int>(r32(world + kTickCount));
    if (tick != seen) {
        credit = std::clamp(credit + clock_percent - 100, -2500, 2500);
        for (; credit <= -100 && tick > 0; credit += 100) --tick;
        for (; credit >= 100 && tick < kTicksPerMinute - 1; credit -= 100) ++tick;
        w32(world + kTickCount, static_cast<std::uint32_t>(tick));
        seen = tick;
    }
}

// Only for tests/: the event script of the farm's north exit pushes "7, 104, 496"
// and changes the map. This makes it lead to MFOMT_WARP="map,x,y".
void redirect_exit() {
    unsigned map, x, y;
    const char* to = std::getenv("MFOMT_WARP");
    if (!to || std::sscanf(to, "%u,%u,%u", &map, &x, &y) != 3) return;
    // Each slot is 7 bytes: push a byte, a byte and a 16-bit number.
    // Only one coordinate can be above 255.
    constexpr std::uint8_t kByte = 0x23, kHalf = 0x22;
    const auto lo = [](unsigned v) { return std::uint8_t(v); };
    const auto hi = [](unsigned v) { return std::uint8_t(v >> 8); };
    auto* rom = const_cast<std::uint8_t*>(gbarecomp::active_bus()->rom_ptr());
    for (const auto& [at, first] : {std::pair{0x72A537, map}, std::pair{0x72A543, 0u}}) {
        const std::uint8_t tall[] = {kByte, lo(first), kByte, lo(x), kHalf, lo(y), hi(y)};
        const std::uint8_t wide[] = {kByte, lo(first), kHalf, lo(x), hi(x), kByte, lo(y)};
        std::memcpy(rom + at, x > 255 ? wide : tall, sizeof tall);
    }
}

int update_world(std::uint32_t, int, ArmCpuState* cpu) {
    const auto world = cpu->R[0];
    static const bool once = (redirect_exit(), true);
    (void)once;
    if (clock_percent != 100) run_clock(world);
    const auto money = r32(world + 0x1038) + kMoney;
    if (money_floor && r32(money) < money_floor) w32(money, money_floor);
    return 0;
}

int adjust_stamina(std::uint32_t, int, ArmCpuState* cpu) {
    const int amount = static_cast<int>(cpu->R[1]);
    if (amount < 0) {
        controls::rumble();
        cpu->R[1] = static_cast<std::uint32_t>(-scaled(-amount, stamina_percent));
    }
    return 2;
}

int adjust_fatigue(std::uint32_t, int, ArmCpuState* cpu) {
    static int rest = 0;
    const int amount = static_cast<int>(cpu->R[1]);
    if (amount > 0) {
        rest += amount * fatigue_percent;
        cpu->R[1] = static_cast<std::uint32_t>(rest / 100);
        rest %= 100;
    }
    return 2;
}

void reset() {
    clock_percent = stamina_percent = fatigue_percent = 100;
    money_floor = 0;
    for (const char* id : {"mfomt.play.world", "mfomt.play.stamina", "mfomt.play.fatigue"})
        gba_mod_set_function_hook_enabled(id, 1);
}

GBA_MOD_CONSTRUCTOR(register_gameplay) {
    gba_mod_register_function_entry_plugin("mfomt.play.world", kUpdateWorld, 1, update_world);
    gba_mod_register_function_entry_plugin("mfomt.play.stamina", kAdjustStamina, 1, adjust_stamina);
    gba_mod_register_function_entry_plugin("mfomt.play.fatigue", kAdjustFatigue, 1, adjust_fatigue);
    gba_mod_register_reset_callback(reset);
    gba_mod_register_activation_plugin("mfomt.clock", [] { clock_percent = option("clock", "speed", 100); });
    gba_mod_register_activation_plugin("mfomt.stamina", [] { stamina_percent = option("stamina", "cost", 100); });
    gba_mod_register_activation_plugin("mfomt.fatigue", [] { fatigue_percent = option("fatigue", "cost", 100); });
    gba_mod_register_activation_plugin("mfomt.money", [] { money_floor = option("money", "floor", 0); });
}
}  // namespace
}  // namespace mfomt::gameplay
