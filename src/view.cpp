#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "game.h"
#include "gba_ppu.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"
#include "view_config.h"

extern "C" unsigned g_ws_active;
namespace gbarecomp { extern int g_native_motion_hint[4]; }

namespace mfomt::view {
namespace {
constexpr std::uint32_t kSubmitSprites = 0x030004DC, kSortWords = 0x03000A54, kDrawWorld = 0x0801844C;
constexpr std::uint32_t kSpriteWidths = 0x030004C4;
constexpr std::uint8_t kWidths[12] = {8, 16, 32, 64, 16, 32, 32, 64, 8, 8, 16, 32};
constexpr int kSlack = 8;  // the camera moves up to 4 px between the sprite and the shown frame

Shown shown;
int previous_x = 0, previous_y = 0;
std::uint32_t batch = 0;
int shift = 0, sprites_before = 0, sprite_first = 0, sprite_last = 0;
bool sorted = false;
std::vector<Walker> recording, drawn, shown_cast;
World draw_state;
constexpr std::uint32_t kShadowCaller = 0x0803B191;  // draws the oval under people and animals
constexpr int kGroundKey = 0x8000;

bool wide() { return g_ws_active && shown.world; }

int draw_world(std::uint32_t, int, ArmCpuState* cpu) {
    batch = 0;
    sprites_before = r8(r32(cpu->R[1] + 8));
    if (!sorted) drawn.clear();
    recording.clear();
    draw_state = world();
    if (!sorted) sprite_first = sprite_last = 0;  // the shown frame still uses the previous range
    sorted = false;
    return 0;
}

// The arguments of the game routine that draws one figure: position, depth, parts and colors.
// It gets every figure of the map and only then drops the ones outside the screen.
void record(const ArmCpuState* cpu) {
    static constexpr int size[12][2] = {{8, 8}, {16, 16}, {32, 32}, {64, 64}, {16, 8}, {32, 8},
                                        {32, 16}, {64, 32}, {8, 16}, {8, 32}, {16, 32}, {32, 64}};
    constexpr std::uint32_t kBankOf = 0x1BC, kBankSize = 0x84, kShown = 0x60;
    const auto sp = cpu->R[13], frame = r32(sp + 4), palettes = r32(sp + 8), names = r32(sp + 16);
    const int count = std::min<int>(r16(frame + 4), 30), key = int(r32(sp)), first_tile = int(r32(sp + 12));
    const auto* art = rom(r32(frame));
    if (!art || !draw_state || recording.size() >= 96) return;
    Walker f;
    f.id = names;
    for (const auto& other : recording) f.id += other.id == f.id ? 0x10000000u : 0;
    f.x = int(cpu->R[1]) + draw_state.camera_x;
    f.y = int(cpu->R[2]) + draw_state.camera_y;
    f.shadow = cpu->R[14] == kShadowCaller;
    f.ground = key == kGroundKey;
    f.foot = f.ground ? f.y : kGroundKey - key;
    if (std::abs(f.foot - f.y) > 64) f.foot = f.y;
    for (int i = 0; i < count; ++i) {
        std::uint16_t a[3];
        std::memcpy(a, art + i * 8, sizeof a);
        const int kind = a[0] >> 14;
        if (kind == 3) continue;
        Walker::Part p;
        p.x = (a[1] & 511) - (a[1] & 256 ? 512 : 0);
        p.y = (a[0] & 255) - (a[0] & 128 ? 256 : 0);
        p.w = size[kind * 4 + (a[1] >> 14)][0];
        p.h = size[kind * 4 + (a[1] >> 14)][1];
        p.flip_x = a[1] >> 12 & 1;
        p.flip_y = a[1] >> 13 & 1;
        p.tile = first_tile + (a[2] & 1023) & 1023;
        const auto palette = r8(names + 4 + (a[2] >> 12));
        if (palette >= 32) continue;
        read(palettes + kBankOf + palette * kBankSize + kShown, p.colors, sizeof p.colors);
        f.player |= palette == 0 && !f.shadow;
        f.parts.push_back(p);
    }
    recording.push_back(std::move(f));
}

// The game culls sprites outside 240 px. This widens the accepted range to the window:
// shifts X, widens the table used only for culling and undoes the shift in sort_words.
int submit_sprites(std::uint32_t, int, ArmCpuState* cpu) {
    record(cpu);
    shift = wide() ? shown.right + kSlack : 0;
    const int extra = wide() ? shown.left + shown.right + 2 * kSlack : 0;
    for (int i = 0; i < 12; ++i)
        w8(kSpriteWidths + i * 2, static_cast<std::uint8_t>(std::min(255, kWidths[i] + extra)));
    cpu->R[1] -= static_cast<std::uint32_t>(shift);
    batch = cpu->R[0];
    return 2;
}

int sort_words(std::uint32_t, int, ArmCpuState* cpu) {
    if (!batch || cpu->R[0] != batch + 8) return 0;
    const int count = std::min<int>(r8(batch), 128);
    for (int i = 0; shift && i < count; ++i) {
        const std::uint32_t a = batch + 0x814 + i * 8 + 2;
        const std::uint16_t v = r16(a);
        w16(a, static_cast<std::uint16_t>((v & 0xFE00) | ((v + shift) & 0x1FF)));
    }
    sprite_first = sprites_before;
    sprite_last = sprites_before + count;
    drawn = recording;
    sorted = true;
    batch = 0;
    return 0;
}

GBA_MOD_CONSTRUCTOR(register_view_hooks) {
    gba_mod_register_function_entry_plugin("mfomt.view.draw", kDrawWorld, 1, draw_world);
    gba_mod_register_function_entry_plugin("mfomt.view.submit", kSubmitSprites, 0, submit_sprites);
    gba_mod_register_function_entry_plugin("mfomt.view.sort", kSortWords, 0, sort_words);
}

extern "C" int tilemap(int bg, int x, int y, std::uint16_t* out) {
    const auto& w = shown.world;
    if (!w || bg < 1) return gba::kWsTilemapUnavailable;
    const auto tiles = r32(w.map + 16 + (3 - bg) * 4);
    const int px = shown.camera_x + x, py = shown.camera_y + y;
    if (!tiles || px < 0 || py < 0 || px >= w.width * 8 || py >= w.height * 8)
        return gba::kWsTilemapUnavailable;
    *out = r16(tiles + ((py >> 3) * w.width + (px >> 3)) * 2);
    return gba::kWsTilemapReplace;
}

// BG0 is the interface: it stays centered even when the map touches the edge.
extern "C" int interface_x(int bg, int out_x, int, int* x) {
    if (bg != 0) return 0;
    *x = out_x - shown.center;
    return *x >= 0 && *x < 240 ? 1 : -1;
}

extern "C" int window_x(int x, int, int* out) {
    *out = x + shown.left - shown.center;
    return 1;
}

extern "C" int sprite_x(int index, std::uint16_t, std::uint16_t attr1, std::uint16_t, int* out) {
    const int raw = attr1 & 0x1FF;
    if (index >= shown.first_sprite && index < shown.last_sprite) {
        *out = raw <= 239 + shown.right + kSlack ? raw : raw - 512;
    } else {
        *out = (raw < 256 ? raw : raw - 512) + shown.center - shown.left;
    }
    return 1;
}

void init(std::uint32_t, std::uint32_t) {
    gba::g_ws_authored_margin_layers = 1;
    gba::g_ws_bg_x_provider_layers = 1;
}

void frame(const gbarecomp::ExtendedViewFrameInfo* info) {
    const int extra = static_cast<int>(info->view_width) - 240;
    const World w = world();
    for (const char* id : {"mfomt.view.draw", "mfomt.view.submit", "mfomt.view.sort"})
        gba_mod_set_function_hook_enabled(id, 1);

    shown.world = w;
    shown.camera_x = w.camera_x;
    shown.camera_y = w.camera_y;
    if (w && info->io && info->io_size > 0x1F) {
        const int sx = info->io[0x1C] & 7, sy = info->io[0x1E] & 7;
        if (((w.camera_x & 7) != sx || (w.camera_y & 7) != sy) &&
            (previous_x & 7) == sx && (previous_y & 7) == sy) {
            shown.camera_x = previous_x;
            shown.camera_y = previous_y;
        }
    }
    previous_x = w.camera_x;
    previous_y = w.camera_y;

    shown.center = extra / 2;
    shown.left = shown.center;
    if (w && w.width * 8 >= 240 + extra)
        shown.left = shown.camera_x - std::clamp(shown.camera_x - shown.center, 0, w.width * 8 - 240 - extra);
    shown.right = extra - shown.left;
    shown.first_sprite = sprite_first;
    shown.last_sprite = sprite_last;
    auto now = drawn;
    for (auto& f : now)
        for (const auto& was : shown_cast)
            if (was.id == f.id && std::abs(was.x - f.x) <= 12 && std::abs(was.y - f.y) <= 12) f.dx = was.x - f.x, f.dy = was.y - f.y;
    shown_cast = std::move(now);

    const bool on = extra > 0 && w;
    gba::g_ws_pillarbox = extra > 0 && (!w || w.width * 8 < 240 + extra);
    gba::g_ws_native_view_left = on ? shown.left : -1;
    gba::g_ws_tilemap_provider = on ? &tilemap : nullptr;
    gba::g_ws_bg_x_provider = on ? &interface_x : nullptr;
    gba::g_ws_window_x_provider = on ? &window_x : nullptr;
    gba::g_ws_obj_attr_x_provider = on ? &sprite_x : nullptr;
}

// Map smaller than the window: the view stops at the map edge and the rest is black.
void fit_map(gbarecomp::ViewGeometry* g, int drawable_width, int) {
    const World w = world();
    if (!w || !drawable_width || int(g->width) <= w.width * 8) return;
    g->width = std::max(240, w.width * 8);
    g->extra_left = (g->width - 240) / 2;
    g->extra_right = g->width - 240 - g->extra_left;
}

// The register only holds the camera modulo 8. The hint tells the renderer
// which of the congruent offsets is the real one.
std::uint32_t motion_scene(const std::uint8_t*) {
    static int x[3], y[3];
    const World w = world();
    if (!w) return 0;
    x[2] = x[1]; x[1] = x[0]; x[0] = w.camera_x;
    y[2] = y[1]; y[1] = y[0]; y[0] = w.camera_y;
    int* hint = gbarecomp::g_native_motion_hint;
    hint[0] = x[1] - x[0]; hint[1] = y[1] - y[0];
    hint[2] = x[2] - x[1]; hint[3] = y[2] - y[1];
    return (w.map_id << 8) + w.data_id + 1;
}
}  // namespace

Shown on_screen() {
    Shown s = shown;
    if (!g_ws_active) s.left = s.right = s.center = 0;
    return s;
}

const std::vector<Walker>& cast() { return shown_cast; }

int native_left() { return g_ws_active ? shown.left : 0; }

void configure(gbarecomp::RunOptions& o) {
    static const char* labels[] = {"3:2 (original)", "16:10 (256 px)", "16:9 (288 px)", "21:9 (368 px)"};
    static const std::uint16_t widths[] = {240, 256, 288, 368};
    o.max_view_width = o.max_resize_view_width = 408;
    o.resize_driven_view = true;
    o.launcher_expose_adaptive_view = true;
    o.launcher_aspect_labels = labels;
    o.launcher_aspect_view_widths = widths;
    o.launcher_num_aspects = 4;
    o.extended_view_init = init;
    o.extended_view_frame = frame;
    o.presentation_request = [](gbarecomp::RunOptions::PresentationRequest* r) { r->native_view = !world(); };
    o.view_geometry = fit_map;
    o.motion_scene = motion_scene;
    o.motion_backgrounds = 0b1110;
}

}  // namespace mfomt::view
