#pragma once
#include <cstdint>
#include <string>

#include "runtime.h"

namespace mfomt {

std::uint8_t r8(std::uint32_t a);
std::uint16_t r16(std::uint32_t a);
std::uint32_t r32(std::uint32_t a);
void w8(std::uint32_t a, std::uint8_t v);
void w16(std::uint32_t a, std::uint16_t v);
void w32(std::uint32_t a, std::uint32_t v);

struct World {
    std::uint32_t object = 0;  // 0 = fora do mapa (título, menus, transições)
    std::uint32_t map = 0, save = 0;
    unsigned map_id = 0, data_id = 0;
    int camera_x = 0, camera_y = 0;
    int width = 0, height = 0;  // em tiles
    explicit operator bool() const { return object != 0; }
};
World world();

namespace view {
void configure(gbarecomp::RunOptions& opts);
int native_left();
}
namespace pixels {
void apply(int filter, int panel_opacity, int panel_tint);
void configure(gbarecomp::RunOptions& opts);
}
namespace portraits {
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
    int id = -1;  // instância SDL do controle em uso; -1 = teclado
    std::uint32_t since = 0;
    bool lost = false;
};
Device active_device();
int icon_mode();
}

}  // namespace mfomt
