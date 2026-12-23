#include <cstdio>
#include <cstring>
#include <string>

#include "consoles/gba/gba_pad_binds.h"
#include "game.h"
#include "host_overlay.h"
#include "pad_icons.h"

extern "C" int gbarecomp_primary_controller;

namespace mfomt::legend {
namespace {
using gbarecomp::OverlayAlign;
using gbarecomp::OverlaySpace;
using pad_icons::Color;
using pad_icons::Family;

struct Canvas {
    gbarecomp::HostOverlay& o;
    float alpha;
    gbarecomp::OverlayColor tone(Color c) const { return {c.r, c.g, c.b, std::uint8_t(c.a * alpha)}; }
    void rect(float x, float y, float w, float h, float r, Color c) { o.fill_rect(x, y, w, h, r, tone(c), OverlaySpace::Drawable); }
    void circle(float x, float y, float r, Color c) { o.fill_circle(x, y, r, tone(c), OverlaySpace::Drawable); }
    void ring(float x, float y, float r, float t, Color c) { o.stroke_circle(x, y, r, t, tone(c), OverlaySpace::Drawable); }
    void line(float a, float b, float x, float y, float t, Color c) { o.line(a, b, x, y, t, tone(c), OverlaySpace::Drawable); }
    float text_width(const char* t, float size) { return o.text_width(t, size, OverlaySpace::Drawable); }
    void text(float x, float y, float size, Color c, const char* t) {
        o.text(x, y - size / 2, size, tone(c), t, OverlayAlign::Center, OverlaySpace::Drawable);
    }
    void label(float x, float y, float size, Color c, const char* t) {
        o.text(x, y - size / 2, size, tone(c), t, OverlayAlign::Left, OverlaySpace::Drawable);
    }
};

struct Action { int bind; const char* key; const char* fallback; const char* name; };
constexpr Action kActions[] = {{4, "a", "X", "Interagir"}, {5, "b", "Z", "Ferramenta"}, {6, "l", "C", "Trocar"},
                               {7, "r", "V", "Correr"}, {8, "start", "Return", "Menu"}, {9, "select", "Right Shift", "Status"}};
constexpr int kCount = std::size(kActions);

struct Shown {
    int id = -2, primary = -1;
    Uint32 since = 0;
    Family family = Family::Keyboard;
    std::string name, source[kCount];
} shown;

std::string keyboard_key(const Action& a) {
    std::string out = a.fallback;
    if (FILE* f = std::fopen((controls::base_dir() + "keybinds.ini").c_str(), "r")) {
        char line[160], key[32], value[64];
        bool mine = false;
        while (std::fgets(line, sizeof line, f)) {
            if (line[0] == '[') mine = !std::strncmp(line, "[player1]", 9);
            else if (mine && std::sscanf(line, " %31[^= ] = %63[^\r\n]", key, value) == 2 && !std::strcmp(key, a.key)) out = value;
        }
        std::fclose(f);
    }
    if (out == "Return") out = "Enter";
    if (out == "Right Shift" || out == "Left Shift") out = "Shift";
    return out;
}

void refresh(const controls::Device& d) {
    shown.id = d.id;
    shown.primary = gbarecomp_primary_controller;
    shown.since = d.since;
    auto* pad = d.id >= 0 ? SDL_GameControllerFromInstanceID(d.id) : nullptr;
    shown.family = pad ? pad_icons::family_of(pad) : Family::Keyboard;
    const char* name = pad ? SDL_GameControllerName(pad) : nullptr;
    shown.name = pad ? (name ? name : "Controle") : d.lost ? "Controle desconectado" : "Teclado";
    char guid[40] = "";
    if (pad) SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(pad)), guid, sizeof guid);
    const std::string ini = controls::base_dir() + "input.ini";
    for (int i = 0; i < kCount; ++i) {
        const auto& a = kActions[i];
        if (!pad) {
            shown.source[i] = keyboard_key(a);
        } else if (d.id == gbarecomp_primary_controller) {
            char label[48] = "";
            rui_pad_binds_label(&kRuiGbaPadSpec, ini.c_str(), guid, a.bind, label, sizeof label);
            shown.source[i] = label;
        } else {
            shown.source[i] = kRuiGbaPadDefaults[a.bind];
        }
    }
}

float row(Canvas& c, float x, float y, float h, bool draw) {
    const float start = x;
    for (int i = 0; i < kCount; ++i) {
        const auto& s = shown.source[i];
        if (s.empty() || s[0] == '(' || s == "none") continue;
        if (draw) pad_icons::button(c, shown.family, s, x, y, h);
        x += pad_icons::button_width(c, shown.family, s, h) + h * 0.3f;
        if (draw) c.label(x, y + h / 2, h * 0.68f, pad_icons::kPaper, kActions[i].name);
        x += c.text_width(kActions[i].name, h * 0.68f) + h * 0.75f;
    }
    return x - start - h * 0.75f;
}

void draw(gbarecomp::HostOverlay* o) {
    const auto d = controls::active_device();
    const int mode = controls::icon_mode();
    if (!mode || !o->text_supported()) return;
    if (d.id != shown.id || d.since != shown.since || shown.primary != gbarecomp_primary_controller) refresh(d);

    const float s = std::min(o->drawable_height() / 720.f, o->drawable_width() / 1080.f);
    const float width = float(o->drawable_width());
    constexpr Color plate{18, 20, 28, 215};
    const float age = (SDL_GetTicks() - d.since) / 1000.f;
    if (d.since && age < 5.f) {
        Canvas c{*o, std::min(1.f, std::min(age * 6.f, (5.f - age) * 2.f))};
        const float h = 26 * s, legend = row(c, 0, 0, h, false);
        const float w = 96 * s + 18 * s + std::max(legend, c.text_width(shown.name.c_str(), 22 * s)) + 36 * s;
        const float x = (width - w) / 2, y = 18 * s;
        c.rect(x, y, w, 88 * s, 14 * s, plate);
        auto* pad = d.id >= 0 ? SDL_GameControllerFromInstanceID(d.id) : nullptr;
        pad_icons::device(c, shown.family, x + 14 * s, y + 12 * s, 0.8f * s, pad);
        c.label(x + 126 * s, y + 26 * s, 22 * s, pad_icons::kPaper, shown.name.c_str());
        row(c, x + 126 * s, y + 48 * s, h, true);
    } else if (mode == 2 && world()) {
        Canvas c{*o, 0.92f};
        const float h = 20 * s, w = row(c, 0, 0, h, false) + 20 * s;
        const float x = width - w - 12 * s, y = 12 * s;
        c.rect(x, y, w, h + 12 * s, 9 * s, plate);
        row(c, x + 10 * s, y + 6 * s, h, true);
    }
}
}  // namespace

void configure(gbarecomp::RunOptions& o) { o.host_overlay = draw; }

}  // namespace mfomt::legend
