#pragma once
#include <cstdint>
#include <string>

#include "runtime.h"

namespace mfomt {

std::uint8_t r8(std::uint32_t a);
std::uint16_t r16(std::uint32_t a);
std::uint32_t r32(std::uint32_t a);
void read(std::uint32_t a, void* out, std::size_t bytes);
void w8(std::uint32_t a, std::uint8_t v);
void w16(std::uint32_t a, std::uint16_t v);
void w32(std::uint32_t a, std::uint32_t v);

struct World {
    std::uint32_t object = 0;  // 0 = outside a map (title, menus, transitions)
    std::uint32_t map = 0, save = 0;
    unsigned map_id = 0, data_id = 0;
    int camera_x = 0, camera_y = 0;
    int width = 0, height = 0;  // in tiles
    explicit operator bool() const { return object != 0; }
};
World world();
float hour(const World& w);

namespace view {
void configure(gbarecomp::RunOptions& opts);
int native_left();
struct Shown {
    World world;
    int camera_x = 0, camera_y = 0;
    int left = 0, right = 0, center = 0;
    int first_sprite = 0, last_sprite = 0;
};
Shown on_screen();
}
namespace pixels {
void apply(int filter, int panel_opacity, int panel_tint);
void configure(gbarecomp::RunOptions& opts);
}
namespace portraits {
void apply(int choice);
}
namespace hd2d {
void apply(int choice);
}
namespace legend {
void configure(gbarecomp::RunOptions& opts);
}
namespace controls {
void configure(gbarecomp::RunOptions& opts);
void rumble();
std::string base_dir();
struct Device {
    int id = -1;  // SDL instance of the active pad; -1 = keyboard
    std::uint32_t since = 0;
    bool lost = false;
};
Device active_device();
int icon_mode();
}

}  // namespace mfomt
