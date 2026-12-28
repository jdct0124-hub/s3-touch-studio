/*
 * screen_keyboard.cpp — Modo Teclado: teclado virtual por USB HID.
 *
 *   cabecera 28 px  ·  franja de texto e indicadores 22 px
 *   fila de funciones: Esc Tab Ctrl Alt ← ↑ ↓ → Supr Distribución
 *   4 filas de la página activa (letras / números / símbolos)
 *
 * - Teclas de 32x35 px (10 por fila): el error medido del táctil es ≤ 5 px.
 * - Shift: un toque = una mayúscula; dos toques seguidos = bloqueo.
 * - Ctrl y Alt quedan fijos para la SIGUIENTE tecla (Ctrl+C, Alt+Tab...).
 * - ´ y ¨ son teclas muertas, como en un teclado real: ´ y luego a = á.
 * - ⌫, Supr y flechas se repiten al mantenerlas; el resto se envía al
 *   soltar (deslizar fuera de la tecla la cancela).
 * - Distribución: LA (la de la PC del usuario) / ES / US, guardada en NVS.
 * Cada pulsación se publica (KEY_PRESS) para que la web la muestre.
 */
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../hid/kb_layouts.h"
#include "../hid/hid.h"
#include "../ui/icons.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int STRIP_Y = theme::HEADER_H, STRIP_H = 22;
const int ROWS_Y = 52, ROW_H = 37, KEY_H = 35, UNIT = 16;      /* ancho en medias teclas */
const uint32_t REPEAT_DELAY = 450, REPEAT_EVERY = 70, SHIFT_DOUBLE_MS = 400;

enum Type : uint8_t { T_CHAR, T_SPECIAL, T_KEY, T_SHIFT, T_PAGE, T_CTRL, T_ALT, T_LAYOUT, T_HOME };
enum Glyph : uint8_t { G_NONE, G_LEFT, G_UP, G_DOWN, G_RIGHT, G_BACK, G_ENTER, G_SHIFT, G_HOME, G_SPACE,
                       G_NTILDE, G_ACUTE, G_DIAER, G_DEGREE, G_IEXCL, G_IQUEST };

struct Key { const char* label; uint8_t type, val, w2, glyph; };
#define C(ch)   { ch, T_CHAR, (uint8_t)(ch)[0], 2, G_NONE }

const Key FN[] = {
    { "Esc", T_KEY, kb::K_ESC, 2, G_NONE }, { "Tab", T_KEY, kb::K_TAB, 2, G_NONE },
    { "Ctrl", T_CTRL, 0, 2, G_NONE },       { "Alt", T_ALT, 0, 2, G_NONE },
    { "", T_KEY, kb::K_LEFT, 2, G_LEFT },   { "", T_KEY, kb::K_UP, 2, G_UP },
    { "", T_KEY, kb::K_DOWN, 2, G_DOWN },   { "", T_KEY, kb::K_RIGHT, 2, G_RIGHT },
    { "Supr", T_KEY, kb::K_DELETE, 2, G_NONE }, { "", T_LAYOUT, 0, 2, G_NONE },
};
const Key BACK  = { "", T_KEY, kb::K_BACKSPACE, 3, G_BACK };
const Key ENTER = { "", T_KEY, kb::K_ENTER, 4, G_ENTER };
const Key HOME  = { "", T_HOME, 0, 2, G_HOME };
const Key SPACE = { " ", T_CHAR, ' ', 5, G_SPACE };
const Key COMMA = C(","), DOT = C(".");

/* Página 0: letras */
const Key L1[] = { C("q"), C("w"), C("e"), C("r"), C("t"), C("y"), C("u"), C("i"), C("o"), C("p") };
const Key L2[] = { C("a"), C("s"), C("d"), C("f"), C("g"), C("h"), C("j"), C("k"), C("l"),
                   { "", T_SPECIAL, kb::SP_NTILDE, 2, G_NTILDE } };
const Key L3[] = { { "", T_SHIFT, 0, 3, G_SHIFT }, C("z"), C("x"), C("c"), C("v"), C("b"), C("n"), C("m"), BACK };
const Key L4[] = { HOME, { "123", T_PAGE, 1, 3, G_NONE }, { "", T_SPECIAL, kb::SP_DEAD_ACUTE, 2, G_ACUTE },
                   COMMA, SPACE, DOT, ENTER };
/* Página 1: números */
const Key N1[] = { C("1"), C("2"), C("3"), C("4"), C("5"), C("6"), C("7"), C("8"), C("9"), C("0") };
const Key N2[] = { C("@"), C("#"), C("$"), C("%"), C("&"), C("*"), C("-"), C("+"), C("("), C(")") };
const Key N3[] = { { "#+=", T_PAGE, 2, 3, G_NONE }, C("!"), C("\""), C("'"), C(":"), C(";"), C("/"), C("?"), BACK };
const Key N4[] = { HOME, { "ABC", T_PAGE, 0, 3, G_NONE }, { "", T_SPECIAL, kb::SP_IQUEST, 2, G_IQUEST },
                   COMMA, SPACE, DOT, ENTER };
/* Página 2: símbolos */
const Key S1[] = { C("["), C("]"), C("{"), C("}"), C("<"), C(">"), C("="), C("_"), C("\\"), C("|") };
const Key S2[] = { C("~"), C("^"), C("`"), { "", T_SPECIAL, kb::SP_DEGREE, 2, G_DEGREE },
                   { "", T_SPECIAL, kb::SP_IEXCL, 2, G_IEXCL }, { "", T_SPECIAL, kb::SP_IQUEST, 2, G_IQUEST },
                   { "", T_SPECIAL, kb::SP_DEAD_DIAERESIS, 2, G_DIAER }, C("\""), C("'"), C("%") };
const Key S3[] = { { "123", T_PAGE, 1, 3, G_NONE }, C("!"), C("?"), C("@"), C("#"), C("&"), C("*"), C("-"), BACK };
#undef C

struct Row { const Key* keys; uint8_t n; };
#define ROW(a) { a, (uint8_t)(sizeof(a) / sizeof(a[0])) }
const Row PAGES[3][4] = {
    { ROW(L1), ROW(L2), ROW(L3), ROW(L4) },
    { ROW(N1), ROW(N2), ROW(N3), ROW(N4) },
    { ROW(S1), ROW(S2), ROW(S3), ROW(N4) },
};
const Row FN_ROW = ROW(FN);
#undef ROW

enum Shift : uint8_t { SH_OFF, SH_ONCE, SH_LOCK };

class KeyboardScreen : public ui::Screen {
public:
    const char* name() const override { return "Teclado"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_KEYBOARD, 0, 0, 0, 0, 0 };
        events::publish(e);
        Preferences p;
        uint8_t l = kb::LAYOUT_LA;
        if (p.begin(NVS_NAMESPACE, true)) { l = p.getUChar("kblay", kb::LAYOUT_LA); p.end(); }
        hid::setLayout(l < kb::LAYOUT_COUNT ? (kb::Layout)l : kb::LAYOUT_LA);
        page_ = 0; shift_ = SH_OFF; ctrl_ = alt_ = accent_ = false;
        pRow_ = pIdx_ = -1;
        display::gfx().fillScreen(theme::BG);
        lastLink_ = 0xFF;
        drawHeader();
        drawStrip();
        drawAllKeys();
    }

    void tick(uint32_t now) override {
        if (hid::statusCode() != lastLink_) drawHeader();
        if (pRow_ >= 0 && repeatAt_ && (int32_t)(now - repeatAt_) >= 0) {
            send(keyAt(pRow_, pIdx_));
            repeatAt_ = now + REPEAT_EVERY;
        }
    }

    void onTouch(const touch::Event& e) override {
        int r, i;
        bool hit = find(e.x, e.y, &r, &i);
        if (e.type == touch::DOWN) {
            if (!hit) return;
            pRow_ = (int8_t)r; pIdx_ = (int8_t)i;
            drawKey(r, i, true);
            const Key& k = keyAt(r, i);
            if (repeatable(k)) { send(k); repeatAt_ = millis() + REPEAT_DELAY; }
            else repeatAt_ = 0;
        } else if (e.type == touch::MOVE) {
            if (pRow_ >= 0 && (!hit || r != pRow_ || i != pIdx_)) cancelPress();
        } else if (e.type == touch::UP && pRow_ >= 0) {
            int pr = pRow_, pi = pIdx_;
            bool rep = repeatAt_ != 0;
            cancelPress();
            if (!rep && hit && r == pr && i == pi) activate(keyAt(pr, pi));
        }
    }

private:
    uint8_t page_ = 0;
    Shift   shift_ = SH_OFF;
    bool    ctrl_ = false, alt_ = false, accent_ = false;
    int8_t  pRow_ = -1, pIdx_ = -1;
    uint32_t repeatAt_ = 0, lastShiftTap_ = 0;
    uint8_t lastLink_ = 0xFF;
    char    text_[64] = "";
    const char* note_ = nullptr;

    /* ── Geometría ── */
    const Row& row(int r) const { return r == 0 ? FN_ROW : PAGES[page_][r - 1]; }
    const Key& keyAt(int r, int i) const { return row(r).keys[i]; }

    void keyRect(int r, int i, int* x, int* y, int* w) const {
        const Row& rw = row(r);
        int xx = 0;
        for (int k = 0; k < i; k++) xx += rw.keys[k].w2 * UNIT;
        *x = xx; *y = ROWS_Y + r * ROW_H; *w = rw.keys[i].w2 * UNIT;
    }

    bool find(int px, int py, int* r, int* i) const {
        if (py < ROWS_Y) return false;
        int rr = (py - ROWS_Y) / ROW_H;
        if (rr > 4) return false;
        const Row& rw = row(rr);
        int xx = 0;
        for (int k = 0; k < rw.n; k++) {
            int w = rw.keys[k].w2 * UNIT;
            if (px >= xx && px < xx + w) { *r = rr; *i = k; return true; }
            xx += w;
        }
        return false;
    }

    static bool repeatable(const Key& k) {
        return k.type == T_KEY && (k.val == kb::K_BACKSPACE || k.val == kb::K_DELETE ||
                                   (k.val >= kb::K_RIGHT && k.val <= kb::K_UP));
    }

    void cancelPress() {
        if (pRow_ >= 0) drawKey(pRow_, pIdx_, false);
        pRow_ = pIdx_ = -1;
        repeatAt_ = 0;
    }

    /* ── Dibujo ── */
    void drawHeader() {
        lastLink_ = hid::statusCode();
        char b[40];
        snprintf(b, sizeof(b), "%s  |  %s", hid::statusName(), kb::layoutName(hid::layout()));
        ui::header("Teclado", b, hid::ready() ? theme::OK : theme::WARN);
    }

    void pill(int* x, const char* s, uint16_t bg) {
        Adafruit_ILI9341& g = display::gfx();
        int w = (int)strlen(s) * 6 + 10;
        *x -= w;
        g.fillRoundRect(*x, STRIP_Y + 4, w, 14, 7, bg);
        ui::text(ui::SMALL, *x + 5, STRIP_Y + 15, theme::INK, s);
        *x -= 4;
    }

    void drawStrip() {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, STRIP_Y, SCREEN_W, STRIP_H, theme::SURFACE);
        int x = SCREEN_W - 4;
        if (shift_ != SH_OFF) pill(&x, shift_ == SH_LOCK ? "MAYUS" : "Shift", theme::ACCENT);
        if (ctrl_)   pill(&x, "Ctrl", theme::ACCENT);
        if (alt_)    pill(&x, "Alt", theme::ACCENT);
        if (accent_) pill(&x, "acento", theme::WARN);
        if (note_) { ui::text(ui::SMALL, 6, STRIP_Y + 15, theme::ERR, note_); return; }
        int maxChars = (x - 8) / 6;
        int len = (int)strlen(text_);
        const char* shown = len > maxChars ? text_ + (len - maxChars) : text_;
        ui::text(ui::SMALL, 6, STRIP_Y + 15, theme::TEXT, shown);
        int cx = 6 + (int)strlen(shown) * 6;
        g.fillRect(cx, STRIP_Y + 5, 2, 12, theme::ACCENT);           /* cursor */
    }

    void drawAllKeys() {
        display::gfx().fillRect(0, ROWS_Y, SCREEN_W, SCREEN_H - ROWS_Y, theme::BG);
        for (int r = 0; r < 5; r++)
            for (int i = 0; i < row(r).n; i++) drawKey(r, i, false);
    }

    bool keyActive(const Key& k) const {
        return (k.type == T_SHIFT && shift_ != SH_OFF) || (k.type == T_CTRL && ctrl_) ||
               (k.type == T_ALT && alt_) || (k.type == T_SPECIAL && k.val == kb::SP_DEAD_ACUTE && accent_);
    }

    void drawKey(int r, int i, bool pressed) {
        Adafruit_ILI9341& g = display::gfx();
        const Key& k = keyAt(r, i);
        int x, y, w;
        keyRect(r, i, &x, &y, &w);
        bool act = keyActive(k);
        bool mod = k.type != T_CHAR && k.type != T_SPECIAL;
        uint16_t bg = pressed ? theme::ACCENT_D : act ? theme::ACCENT : mod ? theme::SURFACE2 : theme::SURFACE;
        if (k.type == T_KEY && k.val == kb::K_ENTER && !pressed) bg = theme::ACCENT;
        uint16_t fg = (act || pressed || (k.type == T_KEY && k.val == kb::K_ENTER)) ? theme::INK : theme::TEXT;
        g.fillRect(x, y, w, KEY_H + 1, theme::BG);
        g.fillRoundRect(x + 1, y, w - 2, KEY_H, 6, bg);
        const int cx = x + w / 2, cy = y + KEY_H / 2;
        if (k.glyph) { glyph(k.glyph, cx, cy, fg, bg); return; }
        if (k.type == T_LAYOUT) { ui::textCentered(ui::BODY_BOLD, cx, cy + 6, fg, kb::layoutName(hid::layout())); return; }
        char s[2] = { (char)k.val, 0 };
        const char* lab = k.label;
        if (k.type == T_CHAR && k.label[1] == 0) {
            if (shift_ != SH_OFF && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32);
            lab = s;
        }
        ui::textCentered(strlen(lab) > 1 ? ui::SMALL : ui::BODY, cx, cy + (strlen(lab) > 1 ? 4 : 6), fg, lab);
    }

    void glyph(uint8_t gl, int cx, int cy, uint16_t fg, uint16_t bg) {
        Adafruit_ILI9341& g = display::gfx();
        switch (gl) {
            case G_LEFT:  g.fillTriangle(cx - 6, cy, cx + 4, cy - 6, cx + 4, cy + 6, fg); break;
            case G_RIGHT: g.fillTriangle(cx + 6, cy, cx - 4, cy - 6, cx - 4, cy + 6, fg); break;
            case G_UP:    g.fillTriangle(cx, cy - 6, cx - 6, cy + 4, cx + 6, cy + 4, fg); break;
            case G_DOWN:  g.fillTriangle(cx, cy + 6, cx - 6, cy - 4, cx + 6, cy - 4, fg); break;
            case G_BACK:
                g.fillTriangle(cx - 12, cy, cx - 5, cy - 7, cx - 5, cy + 7, fg);
                g.fillRect(cx - 5, cy - 7, 16, 15, fg);
                g.drawLine(cx - 1, cy - 3, cx + 6, cy + 4, bg); g.drawLine(cx, cy - 3, cx + 7, cy + 4, bg);
                g.drawLine(cx - 1, cy + 4, cx + 6, cy - 3, bg); g.drawLine(cx, cy + 4, cx + 7, cy - 3, bg);
                break;
            case G_ENTER:
                g.fillRect(cx + 6, cy - 7, 3, 10, fg);
                g.fillRect(cx - 6, cy + 1, 15, 3, fg);
                g.fillTriangle(cx - 12, cy + 2, cx - 5, cy - 4, cx - 5, cy + 8, fg);
                break;
            case G_SHIFT:
                g.drawTriangle(cx, cy - 9, cx - 8, cy, cx + 8, cy, fg);
                g.drawRect(cx - 4, cy, 9, 7, fg);
                if (shift_ != SH_OFF) { g.fillTriangle(cx, cy - 9, cx - 8, cy, cx + 8, cy, fg); g.fillRect(cx - 4, cy, 9, 7, fg); }
                if (shift_ == SH_LOCK) g.fillRect(cx - 8, cy + 9, 17, 2, fg);
                break;
            case G_HOME:  ui::icon(ui::ICON_HOME, cx, cy, fg, bg); break;
            case G_SPACE:
                g.fillRect(cx - 14, cy + 5, 29, 2, fg);
                g.fillRect(cx - 14, cy + 1, 2, 5, fg); g.fillRect(cx + 13, cy + 1, 2, 5, fg);
                break;
            case G_NTILDE: {
                bool up = shift_ != SH_OFF;
                ui::textCentered(ui::BODY, cx, cy + 7, fg, up ? "N" : "n");
                int ty = up ? cy - 10 : cy - 6;
                g.drawLine(cx - 4, ty + 1, cx - 2, ty - 1, fg); g.drawLine(cx - 2, ty - 1, cx + 1, ty + 1, fg);
                g.drawLine(cx + 1, ty + 1, cx + 3, ty - 1, fg);
                break;
            }
            case G_ACUTE:  g.drawLine(cx - 2, cy + 4, cx + 3, cy - 4, fg); g.drawLine(cx - 1, cy + 4, cx + 4, cy - 4, fg); break;
            case G_DIAER:  g.fillCircle(cx - 4, cy, 2, fg); g.fillCircle(cx + 4, cy, 2, fg); break;
            case G_DEGREE: g.drawCircle(cx, cy - 2, 4, fg); g.drawCircle(cx, cy - 2, 3, fg); break;
            case G_IEXCL:  g.fillCircle(cx, cy - 7, 2, fg); g.fillRect(cx - 1, cy - 2, 3, 11, fg); break;
            case G_IQUEST:
                g.fillCircle(cx, cy - 8, 2, fg);
                g.fillRect(cx - 1, cy - 4, 3, 5, fg);
                g.drawCircleHelper(cx + 1, cy + 4, 5, 2 | 4 | 8, fg);   /* gancho invertido */
                g.drawCircleHelper(cx + 1, cy + 4, 4, 2 | 4 | 8, fg);
                break;
            default: break;
        }
    }

    /* ── Acciones ── */
    void flash(const char* msg) { note_ = msg; drawStrip(); note_ = nullptr; }

    void appendText(char c) {
        size_t n = strlen(text_);
        if (n >= sizeof(text_) - 1) { memmove(text_, text_ + 16, n - 15); n -= 16; }
        text_[n] = c;
        text_[n + 1] = 0;
    }

    void publish(uint8_t kind, uint8_t code, uint8_t mods) {
        events::Event e = { events::KEY_PRESS, kind, 0, 0, code, mods, 0 };
        events::publish(e);
    }

    uint8_t oneShotMods() const { return (uint8_t)((ctrl_ ? kb::MOD_CTRL : 0) | (alt_ ? kb::MOD_ALT : 0)); }

    /* Tras enviar: los modificadores de un solo uso se consumen. */
    void consumeMods() {
        bool redraw = ctrl_ || alt_ || accent_ || shift_ == SH_ONCE;
        ctrl_ = alt_ = accent_ = false;
        if (shift_ == SH_ONCE) { shift_ = SH_OFF; drawAllKeys(); }
        else if (redraw) for (int i = 0; i < FN_ROW.n; i++) drawKey(0, i, false);
    }

    void send(const Key& k) {
        if (!hid::ready()) { flash("Sin PC: conecta USB o Bluetooth"); return; }
        uint8_t mods = oneShotMods();
        bool ok = true;
        if (k.type == T_CHAR) {
            char c = (char)k.val;
            if (shift_ != SH_OFF && c >= 'a' && c <= 'z') c = (char)(c - 32);
            ok = hid::typeChar(c, mods);
            if (ok) { publish(0, (uint8_t)c, mods); if (!mods) appendText(c); }
        } else if (k.type == T_SPECIAL) {
            kb::Special s = (kb::Special)k.val;
            if (s == kb::SP_NTILDE && shift_ != SH_OFF) s = kb::SP_NTILDE_UP;
            ok = hid::typeSpecial(s, mods);
            if (ok) {
                publish(1, s, mods);
                static const char APPROX[] = { 0, 'n', 'N', '?', '!', 'o', 0, 0 };
                if (APPROX[s]) appendText(APPROX[s]);
                if (s == kb::SP_DEAD_ACUTE || s == kb::SP_DEAD_DIAERESIS) {
                    /* Tecla muerta: se combina en la PC con la siguiente letra. */
                    ctrl_ = alt_ = false;
                    accent_ = true;
                    drawStrip();
                    drawAllKeys();
                    return;
                }
            }
        } else if (k.type == T_KEY) {
            ok = hid::tapKey(k.val, mods);
            if (ok) {
                publish(2, k.val, mods);
                size_t n = strlen(text_);
                if (k.val == kb::K_BACKSPACE && n) text_[n - 1] = 0;
                if (k.val == kb::K_ENTER) text_[0] = 0;
            }
        }
        if (!ok) { flash(hid::layout() == kb::LAYOUT_US ? "Ese caracter no existe en la distribucion US"
                                                         : "Caracter no disponible"); return; }
        consumeMods();
        drawStrip();
    }

    void activate(const Key& k) {
        switch (k.type) {
            case T_HOME: ui::go(homeScreen()); return;
            case T_PAGE: page_ = k.val; drawAllKeys(); return;
            case T_SHIFT: {
                uint32_t now = millis();
                if (shift_ == SH_OFF) shift_ = SH_ONCE;
                else if (shift_ == SH_ONCE) shift_ = (now - lastShiftTap_ <= SHIFT_DOUBLE_MS) ? SH_LOCK : SH_OFF;
                else shift_ = SH_OFF;
                lastShiftTap_ = now;
                drawAllKeys();
                drawStrip();
                return;
            }
            case T_CTRL: ctrl_ = !ctrl_; drawKey(0, 2, false); drawStrip(); return;
            case T_ALT:  alt_ = !alt_;   drawKey(0, 3, false); drawStrip(); return;
            case T_LAYOUT: {
                kb::Layout l = (kb::Layout)((hid::layout() + 1) % kb::LAYOUT_COUNT);
                hid::setLayout(l);
                Preferences p;
                if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("kblay", l); p.end(); }
                drawHeader();
                drawKey(0, 9, false);
                return;
            }
            default: send(k); return;
        }
    }
};

KeyboardScreen s_keyboard;

} /* namespace */

ui::Screen* keyboardScreen() { return &s_keyboard; }

} /* namespace app */
