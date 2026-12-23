// Desenho vetorial de controles e botões, usado no launcher e dentro do jogo.
// Canvas: rect, circle, ring, line, text(x central, y central, tamanho, cor, texto).
#pragma once
#include <SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace pad_icons {

struct Color { std::uint8_t r, g, b, a = 255; };
enum class Family { Keyboard, Xbox, Ps3, Ps4, Ps5, Switch, JoyCon, Generic, Numbered };

inline Family family_of(SDL_GameController* pad) {
    if (!pad) return Family::Generic;
    if (char* map = SDL_GameControllerMapping(pad)) {
        const bool guessed = std::strstr(map, "Controle generico") != nullptr;
        SDL_free(map);
        if (guessed) return Family::Numbered;
    }
    switch (static_cast<int>(SDL_GameControllerGetType(pad))) {
        case 1: case 2: return Family::Xbox;
        case 3: return Family::Ps3;
        case 4: return Family::Ps4;
        case 7: return Family::Ps5;
        case 5: return Family::Switch;
        case 11: case 12: case 13: return Family::JoyCon;
        default: return Family::Generic;
    }
}

inline bool is_sony(Family f) { return f == Family::Ps3 || f == Family::Ps4 || f == Family::Ps5; }
inline bool is_nintendo(Family f) { return f == Family::Switch || f == Family::JoyCon; }
// Com a opção de rótulos desligada (o launcher desliga), o "a" do SDL é o botão de baixo, impresso B na Nintendo.
inline bool by_label() { return SDL_GetHintBoolean(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, SDL_TRUE); }

constexpr Color kInk{24, 26, 34}, kPaper{244, 244, 238}, kLit{255, 208, 64};

template <class Canvas>
void face(Canvas& c, Family f, int which, float x, float y, float r, bool lit) {
    static constexpr Color xbox[4] = {{96, 176, 60}, {214, 62, 52}, {48, 118, 206}, {236, 178, 32}};
    static constexpr Color sony[4] = {{122, 160, 232}, {236, 104, 112}, {222, 140, 200}, {84, 206, 176}};
    if (f == Family::Xbox) {
        c.circle(x, y, r, lit ? kLit : xbox[which]);
        const char t[2] = {"ABXY"[which], 0};
        c.text(x, y, r * 1.45f, kPaper, t);
        return;
    }
    c.circle(x, y, r, lit ? kLit : kInk);
    c.ring(x, y, r, r * 0.12f, {150, 154, 166});
    const float k = r * 0.46f, w = r * 0.2f;
    if (is_sony(f)) {
        const Color s = lit ? kInk : sony[which];
        if (which == 0) { c.line(x - k, y - k, x + k, y + k, w, s); c.line(x - k, y + k, x + k, y - k, w, s); }
        if (which == 1) c.ring(x, y, r * 0.52f, w, s);
        if (which == 2) {
            c.line(x - k, y - k, x + k, y - k, w, s); c.line(x + k, y - k, x + k, y + k, w, s);
            c.line(x + k, y + k, x - k, y + k, w, s); c.line(x - k, y + k, x - k, y - k, w, s);
        }
        if (which == 3) {
            const float b = r * 0.34f, t = r * 0.58f;
            c.line(x, y - t, x + t, y + b, w, s); c.line(x + t, y + b, x - t, y + b, w, s);
            c.line(x - t, y + b, x, y - t, w, s);
        }
        return;
    }
    if (f == Family::Generic) {
        // Sem marca conhecida, a posição é o que vale: baixo, direita, esquerda, cima.
        static constexpr float dx[4] = {0, 1, -1, 0}, dy[4] = {1, 0, 0, -1};
        for (int i = 0; i < 4; ++i)
            c.circle(x + dx[i] * r * 0.5f, y + dy[i] * r * 0.5f, r * 0.22f,
                     i == which ? (lit ? kInk : kPaper) : Color{92, 96, 110});
        return;
    }
    const char t[2] = {(f == Family::Numbered ? "1234" : is_nintendo(f) && !by_label() ? "BAYX" : "ABXY")[which], 0};
    c.text(x, y, r * 1.35f, lit ? kInk : kPaper, t);
}

template <class Canvas>
void dpad(Canvas& c, float x, float y, float r, Color base, int lit_mask) {
    static constexpr float dx[4] = {0, 0, -1, 1}, dy[4] = {-1, 1, 0, 0};
    const float w = r * 0.62f;
    c.rect(x - w / 2, y - r, w, r * 2, w * 0.2f, base);
    c.rect(x - r, y - w / 2, r * 2, w, w * 0.2f, base);
    for (int i = 0; i < 4; ++i)
        if (lit_mask >> i & 1)
            c.rect(x + dx[i] * r * 0.64f - w * 0.42f, y + dy[i] * r * 0.64f - w * 0.42f, w * 0.84f, w * 0.84f, w * 0.2f, kLit);
}

inline std::string caption(Family f, const std::string& s) {
    const bool ps = is_sony(f), nin = is_nintendo(f);
    if (s == "leftshoulder") return ps ? "L1" : nin ? "L" : "LB";
    if (s == "rightshoulder") return ps ? "R1" : nin ? "R" : "RB";
    if (s == "lefttrigger+") return ps ? "L2" : nin ? "ZL" : "LT";
    if (s == "righttrigger+") return ps ? "R2" : nin ? "ZR" : "RT";
    if (s == "leftstick") return ps ? "L3" : "LS";
    if (s == "rightstick") return ps ? "R3" : "RS";
    if (f == Family::Ps3 && (s == "back" || s == "start")) return s == "back" ? "Select" : "Start";
    if (s == "back") return ps ? (f == Family::Ps5 ? "Create" : "Share") : nin ? "-" : "Select";
    if (s == "start") return ps ? "Options" : nin ? "+" : "Start";
    return s;
}

// Largura do ícone de altura h. `source` usa os nomes do SDL ("a", "dpup", "leftx-").
template <class Canvas>
float button_width(Canvas& c, Family f, const std::string& s, float h) {
    if (f != Family::Keyboard) {
        if (s.size() == 1 && std::strchr("abxy", s[0])) return h;
        if (s.rfind("dp", 0) == 0 || s.rfind("leftx", 0) == 0 || s.rfind("lefty", 0) == 0 ||
            s.rfind("rightx", 0) == 0 || s.rfind("righty", 0) == 0) return h;
        if (f == Family::Xbox && (s == "back" || s == "start")) return h;
    }
    return std::max(h, c.text_width(caption(f, s).c_str(), h * 0.62f) + h * 0.6f);
}

template <class Canvas>
void button(Canvas& c, Family f, const std::string& s, float x, float y, float h) {
    const float r = h / 2, cx = x + r, cy = y + r;
    if (f != Family::Keyboard) {
        if (s.size() == 1)
            if (const auto i = std::string("abxy").find(s[0]); i != std::string::npos)
                return face(c, f, static_cast<int>(i), cx, cy, r, false);
        if (s.rfind("dp", 0) == 0) {
            const int i = s == "dpup" ? 0 : s == "dpdown" ? 1 : s == "dpleft" ? 2 : 3;
            return dpad(c, cx, cy, r * 0.95f, {92, 96, 110}, 1 << i);
        }
        const bool left = s.rfind("leftx", 0) == 0 || s.rfind("lefty", 0) == 0;
        if (left || s.rfind("rightx", 0) == 0 || s.rfind("righty", 0) == 0) {
            const bool vertical = s[s.size() - 2] == 'y';
            const float d = s.back() == '+' ? 1.f : -1.f;
            c.circle(cx, cy, r, kInk);
            c.ring(cx, cy, r, r * 0.12f, {150, 154, 166});
            c.text(cx, cy, r * 1.0f, kPaper, left ? "L" : "R");
            c.circle(cx + (vertical ? 0 : d * r * 0.78f), cy + (vertical ? d * r * 0.78f : 0), r * 0.24f, kLit);
            return;
        }
        if (f == Family::Xbox && (s == "back" || s == "start")) {
            c.circle(cx, cy, r, kInk);
            c.ring(cx, cy, r, r * 0.12f, {150, 154, 166});
            const float k = r * 0.42f, w = r * 0.15f;
            if (s == "start") for (int i = -1; i <= 1; ++i) c.line(cx - k, cy + i * k * 0.75f, cx + k, cy + i * k * 0.75f, w, kPaper);
            else for (float o : {-0.16f, 0.2f}) {
                const float a = cx + o * r - k * 0.75f, b = cy + o * r - k * 0.6f, ww = k * 1.5f, hh = k * 1.2f;
                c.line(a, b, a + ww, b, w, kPaper); c.line(a + ww, b, a + ww, b + hh, w, kPaper);
                c.line(a + ww, b + hh, a, b + hh, w, kPaper); c.line(a, b + hh, a, b, w, kPaper);
            }
            return;
        }
    }
    const float w = button_width(c, f, s, h);
    const bool key = f == Family::Keyboard;
    c.rect(x, y, w, h, h * (key ? 0.18f : 0.32f), key ? Color{150, 154, 166} : Color{92, 96, 110});
    c.rect(x + h * 0.06f, y + h * 0.06f, w - h * 0.12f, h * (key ? 0.78f : 0.88f), h * (key ? 0.14f : 0.28f), key ? kPaper : kInk);
    c.text(x + w / 2, y + h * (key ? 0.45f : 0.5f), h * 0.62f, key ? kInk : kPaper, caption(f, s).c_str());
}

// Retrato do aparelho numa caixa de proporção 120x80. Com `live`, os botões apertados acendem.
template <class Canvas>
void device(Canvas& c, Family f, float ox, float oy, float s, SDL_GameController* live) {
    const auto X = [&](float v) { return ox + v * s; };
    const auto Y = [&](float v) { return oy + v * s; };
    const auto down = [&](int b) {
        return live && SDL_GameControllerGetButton(live, static_cast<SDL_GameControllerButton>(b)) != 0;
    };
    const auto axis = [&](int a) {
        return live ? SDL_GameControllerGetAxis(live, static_cast<SDL_GameControllerAxis>(a)) / 32768.f : 0.f;
    };
    const auto stick = [&](float x, float y, bool right, Color base) {
        c.circle(X(x), Y(y), 8.6f * s, {16, 17, 22});
        c.circle(X(x + axis(right ? 2 : 0) * 3), Y(y + axis(right ? 3 : 1) * 3), 6.2f * s, down(right ? 8 : 7) ? kLit : base);
    };
    const int cross = down(11) | down(12) << 1 | down(13) << 2 | down(14) << 3;
    const auto faces = [&](float x, float y, float d, float r) {
        static constexpr float px[4] = {0, 1, -1, 0}, py[4] = {1, 0, 0, -1};
        // Na Nintendo o A fica à direita e o X em cima.
        static constexpr int nintendo[4] = {1, 0, 3, 2};
        for (int i = 0; i < 4; ++i) {
            const int b = is_nintendo(f) && by_label() ? nintendo[i] : i;
            if (f == Family::Generic || f == Family::Numbered) {
                c.circle(X(x + px[i] * d), Y(y + py[i] * d), r * s, down(b) ? kLit : Color{206, 208, 214});
            } else {
                face(c, f, b, X(x + px[i] * d), Y(y + py[i] * d), r * s, down(b));
            }
        }
    };

    if (f == Family::Keyboard) {
        c.rect(X(6), Y(20), 108 * s, 44 * s, 5 * s, {58, 62, 76});
        for (int row = 0; row < 3; ++row)
            for (int k = 0; k < 10; ++k)
                c.rect(X(11 + row * 1.6f + k * 9.7f), Y(24.5f + row * 9.4f), 8 * s, 7.6f * s, 1.4f * s, kPaper);
        c.rect(X(32), Y(53), 56 * s, 7 * s, 1.4f * s, kPaper);
        return;
    }
    if (f == Family::JoyCon) {
        for (int side = 0; side < 2; ++side) {
            const float x = side ? 66.f : 32.f;
            const Color body = side ? Color{235, 72, 64} : Color{0, 172, 208};
            c.rect(X(x), Y(6), 22 * s, 68 * s, 9 * s, body);
            c.rect(X(side ? x : x + 14), Y(6), 8 * s, 68 * s, 1.5f * s, body);
        }
        stick(43, 24, false, {58, 62, 76});
        stick(77, 48, true, {58, 62, 76});
        dpad(c, X(43), Y(48), 7 * s, kInk, cross);
        faces(77, 24, 5.6f, 3.2f);
        c.line(X(46), Y(10), X(50), Y(10), 1.6f * s, down(4) ? kLit : kInk);
        c.line(X(69), Y(10), X(73), Y(10), 1.6f * s, down(6) ? kLit : kInk);
        c.line(X(71), Y(8), X(71), Y(12), 1.6f * s, down(6) ? kLit : kInk);
        return;
    }

    const bool sony = is_sony(f);
    const Color body = f == Family::Ps5 ? Color{236, 238, 242} : f == Family::Ps4 || f == Family::Ps3 ? Color{52, 58, 78}
                     : f == Family::Xbox ? Color{62, 66, 76} : f == Family::Switch ? Color{70, 72, 80} : Color{112, 118, 136};
    const Color edge{158, 164, 182}, dark{36, 38, 48};
    for (int side = 0; side < 2; ++side)
        for (bool trigger : {true, false}) {
            const bool on = trigger ? axis(4 + side) > 0.3f : down(9 + side);
            c.rect(X(side ? 77 : 21) + (trigger ? 3 * s : 0), Y(trigger ? 3 : 8), (trigger ? 16 : 22) * s, 11 * s, 4 * s,
                   on ? kLit : trigger ? dark : edge);
        }
    for (float grow : {1.4f, 0.f}) {
        const Color k = grow > 0 ? edge : body;
        const float spread = sony ? 17.f : 15.f;
        c.rect(X(20 - grow), Y(12 - grow), (80 + 2 * grow) * s, (38 + 2 * grow) * s, 14 * s, k);
        for (float dir : {-1.f, 1.f}) {
            const float x0 = 60 + dir * 32, x1 = 60 + dir * (26 + spread), y0 = 32, y1 = 64;
            c.line(X(x0), Y(y0), X(x1), Y(y1), (20 + 2 * grow) * s, k);
            c.circle(X(x0), Y(y0), (15 + grow) * s, k);
            c.circle(X(x1), Y(y1), (10 + grow) * s, k);
        }
    }
    if (sony) {
        if (f != Family::Ps3) c.rect(X(44), Y(13), 32 * s, 17 * s, 3 * s, f == Family::Ps5 ? Color{214, 218, 226} : dark);
        if (f == Family::Ps4) c.rect(X(48), Y(11.4f), 24 * s, 2 * s, 1 * s, {70, 130, 255});
        if (f == Family::Ps5) for (float x : {42.f, 78.f}) c.line(X(x), Y(15), X(x), Y(29), 1.3f * s, {70, 130, 255});
        dpad(c, X(29), Y(27), 7.5f * s, f == Family::Ps5 ? Color{176, 182, 196} : dark, cross);
        faces(91, 27, 7.2f, 4.2f);
        stick(45, 43, false, {84, 88, 102});
        stick(75, 43, true, {84, 88, 102});
        for (int i : {0, 1}) c.rect(X(i ? 79.5f : 38.5f), Y(15), 2 * s, 5 * s, 1 * s, down(i ? 6 : 4) ? kLit : edge);
    } else {
        const bool offset = f == Family::Xbox || f == Family::Switch;
        if (offset) { stick(31, 26, false, {96, 100, 114}); dpad(c, X(45), Y(43), 7.5f * s, dark, cross); }
        else { dpad(c, X(31), Y(26), 7.5f * s, dark, cross); stick(45, 43, false, {84, 88, 102}); }
        stick(75, 43, true, {96, 100, 114});
        faces(90, 26, 7.2f, 4.2f);
        if (f == Family::Xbox) c.circle(X(60), Y(18), 4.2f * s, down(5) ? kLit : kPaper);
        for (int i : {0, 1}) {
            const float x = i ? 67.f : 53.f;
            const Color k = down(i ? 6 : 4) ? kLit : Color{206, 208, 214};
            if (f == Family::Switch) {
                c.line(X(x - 2.4f), Y(19), X(x + 2.4f), Y(19), 1.5f * s, k);
                if (i) c.line(X(x), Y(16.6f), X(x), Y(21.4f), 1.5f * s, k);
            } else c.circle(X(x), Y(27), 2 * s, k);
        }
    }
}

}  // namespace pad_icons
