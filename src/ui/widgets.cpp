#include "widgets.h"
#include <Arduino.h>
#include <stdarg.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include "../config.h"
#include "../hal/display.h"
#include "theme.h"

namespace ui {

static const GFXfont* fontOf(Font f) {
    switch (f) {
        case BODY:       return &FreeSans9pt7b;
        case BODY_BOLD:  return &FreeSansBold9pt7b;
        case TITLE:      return &FreeSansBold12pt7b;
        case DISPLAY_XL: return &FreeSansBold18pt7b;
        default:         return nullptr;          /* 5x7 de serie */
    }
}

void setFont(Font f) {
    Adafruit_ILI9341& g = display::gfx();
    g.setFont(fontOf(f));
    g.setTextSize(1);
    g.setTextWrap(false);
}

int textWidth(Font f, const char* s) {
    setFont(f);
    int16_t x1, y1;
    uint16_t w, h;
    display::gfx().getTextBounds(s, 0, 100, &x1, &y1, &w, &h);
    return (int)w;
}

void text(Font f, int x, int baseline, uint16_t color, const char* s) {
    Adafruit_ILI9341& g = display::gfx();
    setFont(f);
    g.setTextColor(color);
    /* La 5x7 se posiciona por la esquina superior; las GFX por la base. */
    g.setCursor(x, f == SMALL ? baseline - 7 : baseline);
    g.print(s);
}

void textCentered(Font f, int cx, int baseline, uint16_t color, const char* s) {
    text(f, cx - textWidth(f, s) / 2, baseline, color, s);
}

void textf(Font f, int x, int baseline, uint16_t color, const char* fmt, ...) {
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    text(f, x, baseline, color, buf);
}

void header(const char* title, const char* status, uint16_t statusColor) {
    Adafruit_ILI9341& g = display::gfx();
    g.fillRect(0, 0, SCREEN_W, theme::HEADER_H, theme::SURFACE);
    g.drawFastHLine(0, theme::HEADER_H - 1, SCREEN_W, theme::BORDER);
    g.fillRoundRect(8, 9, 10, 10, 3, theme::ACCENT);      /* marca de producto */
    text(BODY_BOLD, 26, 19, theme::TEXT, title);
    if (status) {
        int w = textWidth(SMALL, status);
        text(SMALL, SCREEN_W - 10 - w, 17, statusColor ? statusColor : theme::TEXT_DIM, status);
    }
}

void drawButton(const Button& b, bool pressed) {
    Adafruit_ILI9341& g = display::gfx();
    uint16_t bg, fg, bd;
    switch (b.style) {
        case PRIMARY: bg = pressed ? theme::ACCENT_D : theme::ACCENT; fg = theme::INK; bd = bg; break;
        case DANGER:  bg = pressed ? theme::SURFACE : theme::SURFACE2; fg = theme::ERR; bd = theme::ERR; break;
        default:      bg = pressed ? theme::SURFACE : theme::SURFACE2; fg = theme::TEXT; bd = theme::BORDER; break;
    }
    g.fillRoundRect(b.x, b.y, b.w, b.h, theme::RADIUS, bg);
    g.drawRoundRect(b.x, b.y, b.w, b.h, theme::RADIUS, bd);
    /* Centrado vertical para FreeSans 9pt: la x-height ronda 9 px. */
    textCentered(BODY_BOLD, b.x + b.w / 2, b.y + b.h / 2 + 6, fg, b.label);
}

void target(int x, int y, bool activa) {
    Adafruit_ILI9341& g = display::gfx();
    uint16_t c = activa ? theme::ACCENT : theme::BORDER;
    g.drawCircle(x, y, 9, c);
    if (activa) g.drawCircle(x, y, 10, c);
    g.drawFastHLine(x - 14, y, 29, activa ? theme::TEXT : theme::BORDER);
    g.drawFastVLine(x, y - 14, 29, activa ? theme::TEXT : theme::BORDER);
    if (activa) g.fillCircle(x, y, 2, theme::ACCENT);
}

void clearTarget(int x, int y) {
    display::gfx().fillRect(x - 15, y - 15, 31, 31, theme::BG);
}

void progress(int x, int y, int w, int done, int total) {
    Adafruit_ILI9341& g = display::gfx();
    g.fillRoundRect(x, y, w, 4, 2, theme::SURFACE2);
    int fw = total > 0 ? (w * done) / total : 0;
    if (fw > 0) g.fillRoundRect(x, y, fw, 4, 2, theme::ACCENT);
}

} /* namespace ui */
