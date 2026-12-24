#include "game.h"

#include <cstring>

#include "gba_bus.h"
#include "runtime_bus_bridge.h"

namespace mfomt {
namespace {
constexpr std::uint32_t kController = 0x0300040C;
constexpr std::uint32_t kWorldVtable = 0x080EE404;
constexpr std::uint32_t kMapData = 0x0810EBB8;
constexpr unsigned kMapCount = 72;

std::uint8_t* at(std::uint32_t a) {
    auto* bus = gbarecomp::active_bus();
    if (!bus) return nullptr;
    if (a >= 0x02000000u && a < 0x0203FFFDu) return bus->ewram_ptr() + (a - 0x02000000u);
    if (a >= 0x03000000u && a < 0x03007FFDu) return bus->iwram_ptr() + (a - 0x03000000u);
    return nullptr;
}
template <class T> T load(std::uint32_t a) {
    T v = 0;
    if (auto* p = at(a)) std::memcpy(&v, p, sizeof v);
    return v;
}
template <class T> void store(std::uint32_t a, T v) {
    if (auto* p = at(a)) std::memcpy(p, &v, sizeof v);
}
// {width, height} of the 72 maps, in the order of the ROM table at kMapData.
constexpr std::uint8_t kMapSize[kMapCount][2] = {
    {128,88},{128,88},{60,56},{60,56},{176,88},{176,88},{173,64},{173,64},{64,80},{64,80},{64,48},{64,48},
    {128,64},{128,64},{150,100},{150,100},{60,60},{60,60},{30,28},{30,28},{30,28},{30,28},{46,42},{46,42},
    {46,42},{36,42},{36,42},{30,28},{30,28},{46,42},{46,42},{46,42},{30,28},{30,28},{30,28},{30,28},
    {30,28},{42,28},{46,36},{76,36},{30,28},{30,28},{45,28},{59,28},{30,28},{30,28},{30,28},{30,28},
    {30,28},{30,28},{30,28},{30,28},{30,28},{30,28},{30,28},{30,28},{30,26},{60,70},{30,42},{30,26},
    {30,20},{30,26},{30,20},{30,20},{30,20},{30,20},{30,20},{30,20},{30,20},{30,20},{30,20},{30,20}};
}  // namespace

const std::uint8_t* rom(std::uint32_t a) {
    auto* bus = gbarecomp::active_bus();
    return bus && bus->rom_ptr() && a >= 0x08000000u && a < 0x08FFFF00u ? bus->rom_ptr() + (a - 0x08000000u) : nullptr;
}
std::uint8_t r8(std::uint32_t a) { return load<std::uint8_t>(a); }
std::uint16_t r16(std::uint32_t a) { return load<std::uint16_t>(a); }
std::uint32_t r32(std::uint32_t a) { return load<std::uint32_t>(a); }
void w8(std::uint32_t a, std::uint8_t v) { store(a, v); }
void w16(std::uint32_t a, std::uint16_t v) { store(a, v); }
void w32(std::uint32_t a, std::uint32_t v) { store(a, v); }

void read(std::uint32_t a, void* out, std::size_t bytes) {
    std::memset(out, 0, bytes);
    if (auto* p = at(a); p && at(a + std::uint32_t(bytes) - 1)) std::memcpy(out, p, bytes);
}

float hour(const World& w) {
    const auto packed = r32(w.save + 0x10);
    return float(packed >> 16 & 31) + float(packed >> 21 & 63) / 60.f;
}

World world() {
    World w;
    const auto scene = r32(r32(kController) + 0x35C);
    if (!scene) return w;
    const auto state = r32(scene + 4);
    const auto object = r32(state + 0xA8);
    if (!object || r32(object) != kWorldVtable || r8(state + 0xE8)) return w;
    w.map = r32(object + 4);
    w.data_id = r32(w.map + 4);
    if (!w.map || w.data_id >= kMapCount) return w;
    w.map_id = r32(w.map);
    w.camera_x = static_cast<std::int16_t>(r16(w.map + 10));
    w.camera_y = static_cast<std::int16_t>(r16(w.map + 14));
    w.width = kMapSize[w.data_id][0];
    w.height = kMapSize[w.data_id][1];
    w.save = r32(object + 0x1038);
    w.object = object;
    return w;
}

}  // namespace mfomt
