#pragma once
// Look of the launcher, built from what the game puts on screen: its dialogue box,
// its wooden signs, and the place where the player stopped. No game art is stored here.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

#include "imgui.h"
#include "launcher_theme.h"

namespace launcher_skin {

constexpr const char* kFont = "assets/fonts/DotGothic16-Regular.ttf";
constexpr const char* kScene = "last_scene.tga";  // saved by the game when it closes

constexpr ImU32 kInk = IM_COL32(51, 34, 14, 255), kBoxTop = IM_COL32(255, 243, 173, 236),
                kBoxEdge = IM_COL32(231, 196, 99, 255), kBoxDot = IM_COL32(255, 252, 226, 255),
                kPlank = IM_COL32(222, 125, 44, 255), kPlankLight = IM_COL32(240, 153, 66, 255),
                kPlankDark = IM_COL32(169, 80, 22, 255), kPlankEdge = IM_COL32(104, 47, 14, 255);

inline LauncherTheme theme(LauncherTheme t) {
    const auto c = [](unsigned rgb) {
        return lng_rgba(float(rgb >> 16 & 255) / 255, float(rgb >> 8 & 255) / 255, float(rgb & 255) / 255, 1);
    };
    t.background = t.background2 = t.panel = c(0xFFF3AD);
    t.panel_hovered = c(0xFFEB8C);
    t.control = c(0xFFFBDC);
    t.control_hovered = c(0xFFE27A);
    t.border = c(0xC79A45);
    t.accent = c(0xE7A33C);
    t.accent_dim = c(0xA95016);
    t.accent_text = c(0xFFF8DC);
    t.accent2 = c(0x7A3A0E);
    t.text = c(0x33220E);
    t.text_muted = c(0x6F5520);
    t.good = c(0x1F6B1A);
    t.warn = c(0xA83A0A);
    t.focus_ring = c(0x1E56C8);  // blue of the letters on the game's signs
    t.radius_sm = t.radius_lg = 0;
    t.background_style = t.scanlines = 0;
    t.font_body = 20;
    return t;
}

// "PLAYER 1" becomes "Player 1". Short names of parts stay as they are.
inline std::string heading(const char* s) {
    std::string t = s;
    for (size_t i = 0; i < t.size();) {
        size_t e = t.find(' ', i);
        if (e == std::string::npos) e = t.size();
        const std::string word = t.substr(i, e - i);
        if (word != "ROM" && word != "BIOS" && word != "GBA")
            for (size_t k = i + (i == 0); k < e; ++k) t[k] = char(std::tolower(static_cast<unsigned char>(t[k])));
        i = e + 1;
    }
    return t;
}

inline void planks(ImDrawList* d, ImVec2 a, ImVec2 b, float s, float board, bool bright) {
    d->AddRectFilled(a, b, kPlankEdge);
    a = {a.x + 2 * s, a.y + 2 * s};
    b = {b.x - 2 * s, b.y - 2 * s};
    d->PushClipRect(a, b, true);
    int row = 0;
    for (float y = a.y; y < b.y; y += board * s, ++row) {
        d->AddRectFilled({a.x, y}, {b.x, y + board * s}, bright ? kPlankLight : kPlank);
        d->AddRectFilled({a.x, y}, {b.x, y + 2 * s}, kPlankLight);
        d->AddRectFilled({a.x, y + (board - 2) * s}, {b.x, y + board * s}, kPlankDark);
        // Short dashes of grain, in the same places every time.
        uint32_t seed = 2166136261u ^ uint32_t(row * 7919);
        for (float x = a.x; x < b.x;) {
            seed = seed * 16777619u + 97;
            const float length = float(10 + (seed >> 8) % 34) * s, gap = float(14 + (seed >> 16) % 46) * s;
            const float at = y + (4 + float((seed >> 4) % uint32_t(std::max(1.0f, board - 9)))) * s;
            d->AddRectFilled({x + gap, at}, {x + gap + length, at + 2 * s}, kPlankDark);
            x += gap + length;
        }
    }
    d->PopClipRect();
}

// The dialogue box: square corners, see-through butter yellow and a dotted edge.
inline void box(ImDrawList* d, ImVec2 a, ImVec2 b, float s) {
    d->AddRectFilled(a, b, kBoxTop);
    const float dot = 2 * s;
    d->AddRect(a, b, kBoxEdge, 0, 0, dot);
    for (float x = a.x + dot; x < b.x - dot; x += 2 * dot) {
        d->AddRectFilled({x, a.y + dot}, {x + dot, a.y + 2 * dot}, kBoxDot);
        d->AddRectFilled({x, b.y - 2 * dot}, {x + dot, b.y - dot}, kBoxEdge);
    }
    for (float y = a.y + dot; y < b.y - dot; y += 2 * dot) {
        d->AddRectFilled({a.x + dot, y}, {a.x + 2 * dot, y + dot}, kBoxDot);
        d->AddRectFilled({b.x - 2 * dot, y}, {b.x - dot, y + dot}, kBoxEdge);
    }
}

// Behind everything: the last place seen in the game, or plain grass before the first visit.
inline void backdrop(ImDrawList* d, ImVec2 at, ImVec2 size, ImTextureID scene, float w, float h, float s) {
    if (w > 0 && h > 0) {
        // The player stands in the middle of the picture. Put that spot where no box covers it.
        const float cx = size.x * 0.71f, cy = size.y * 0.66f;
        const float k = std::max(2 * cx / w, 2 * cy / h), x = cx - w * k / 2, y = cy - h * k / 2;
        d->AddImage(scene, {at.x + x, at.y + y}, {at.x + x + w * k, at.y + y + h * k});
        return;
    }
    d->AddRectFilled(at, {at.x + size.x, at.y + size.y}, IM_COL32(82, 214, 16, 255));
    const float dot = 4 * s;
    uint32_t seed = 9;
    for (float y = at.y; y < at.y + size.y; y += 9 * dot)
        for (float x = at.x; x < at.x + size.x; x += 13 * dot) {
            seed = seed * 1664525u + 1013904223u;
            const float px = x + float((seed >> 20) % 9) * dot, py = y + float((seed >> 25) % 6) * dot;
            const ImU32 blade = IM_COL32(66, 186, 8, 255);
            d->AddRectFilled({px, py}, {px + dot, py + 2 * dot}, blade);
            d->AddRectFilled({px + dot, py + dot}, {px + 3 * dot, py + 3 * dot}, blade);
            d->AddRectFilled({px + 3 * dot, py}, {px + 4 * dot, py + 2 * dot}, blade);
        }
}

// The play button is one of the game's wooden signs.
inline void sign(ImDrawList* d, ImVec2 a, ImVec2 b, float s, const char* label, bool enabled, bool hover, bool down) {
    if (down) a.y += 2 * s, b.y += 2 * s;
    planks(d, a, b, s, (b.y - a.y - 4 * s) / s / 3, hover);
    const std::string text = heading(label);
    const float size = ImGui::GetFontSize() * 1.5f;
    const ImVec2 t = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text.c_str());
    const ImVec2 p{float(int((a.x + b.x - t.x) / 2)), float(int((a.y + b.y - t.y) / 2))};
    const ImU32 edge = enabled ? kPlankEdge : kPlankDark, face = enabled ? IM_COL32(255, 248, 220, 255) : IM_COL32(244, 196, 134, 255);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            if (x || y) d->AddText(ImGui::GetFont(), size, {p.x + float(x) * 2 * s, p.y + float(y) * 2 * s}, edge, text.c_str());
    d->AddText(ImGui::GetFont(), size, p, face, text.c_str());
}

}  // namespace launcher_skin
