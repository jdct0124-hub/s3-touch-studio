/*
 * screen_tablet.cpp — Modo Tableta PC: dibujar en cualquier aplicación.
 *
 *   ┌──────────── cabecera 28 px: USB o Bluetooth────────────┐
 *   │                                                        │
 *   │     área activa 320 x 180 (16:9) = monitor completo     │
 *   │                                                        │
 *   ├ Inicio│Dibujar│Apuntar│Clic der│Deshacer│Rehacer│Tinta│Borrar ┤
 *   └──────────────────── barra 30 px ───────────────────────┘
 *
 * Dibujar: apoyar = llevar el puntero ahí SIN clic y después pulsar el
 *   izquierdo (si no, la app trazaría una raya desde la posición anterior);
 *   mover = arrastrar; levantar = soltar.
 * Apuntar: el puntero sigue al lápiz sin pulsar; un toque corto = clic.
 * Deshacer/Rehacer envían Ctrl+Z / Ctrl+Y por el teclado HID (USB o BLE).
 * Tinta: copia local del trazo en la pantalla del equipo (solo referencia).
 *
 * Posición con decimales (calibración aplicada al dato crudo del ADC, que
 * tiene ~10x más resolución que la pantalla) y filtro One Euro.
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../hal/touchcal.h"
#include "../hid/one_euro.h"
#include "../hid/hid.h"
#include "../ui/icons.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int AREA_Y = 30, AREA_H = 180;                    /* 320x180 = 16:9 */
const int BAR_Y = AREA_Y + AREA_H;                      /* 210 */
const int SLOT_W = 40;
const uint32_t TAP_MS = 250;
const float TAP_PX = 6.0f;

enum Slot : int8_t { S_NONE = -1, S_HOME = 0, S_DRAW, S_POINT, S_RCLICK, S_UNDO, S_REDO, S_INK, S_WIPE, S_COUNT };

class TabletScreen : public ui::Screen {
public:
    const char* name() const override { return "Tableta PC"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_TABLET, 0, 0, 0, 0, 0 };
        events::publish(e);
        pressed_ = S_NONE;
        down_ = false;
        display::gfx().fillScreen(theme::BG);
        lastLink_ = 0xFF;
        drawHeader();
        wipeArea();
        for (int s = 0; s < S_COUNT; s++) drawSlot(s, false);
    }

    void tick(uint32_t now) override {
        (void)now;
        if (hid::statusCode() != lastLink_) drawHeader();
    }

    void onTouch(const touch::Event& e) override {
        if (e.type == touch::DOWN) {
            int s = slotAt(e.x, e.y);
            if (s != S_NONE) { pressed_ = (int8_t)s; drawSlot(s, true); return; }
            if (e.y >= AREA_Y && e.y < BAR_Y) penDown(e);
        } else if (e.type == touch::MOVE) {
            if (down_) penMove(e);
            else if (pressed_ != S_NONE && slotAt(e.x, e.y) != pressed_) { drawSlot(pressed_, false); pressed_ = S_NONE; }
        } else if (e.type == touch::UP) {
            if (down_) { penUp(e); return; }
            if (pressed_ != S_NONE) {
                int s = pressed_;
                pressed_ = S_NONE;
                drawSlot(s, false);
                if (slotAt(e.x, e.y) == s) act(s);
            }
        }
    }

private:
    bool     drawMode_ = true;      /* false = apuntar */
    bool     ink_ = true;
    bool     down_ = false;
    int8_t   pressed_ = S_NONE;
    uint8_t lastLink_ = 0xFF;
    hid::OneEuro fx_, fy_;
    float    x0_ = 0, y0_ = 0, maxTravel_ = 0;
    uint32_t t0_ = 0;
    int      inkX_ = 0, inkY_ = 0;

    static int slotAt(int x, int y) {
        if (y < BAR_Y) return S_NONE;
        int s = x / SLOT_W;
        return s >= 0 && s < S_COUNT ? s : S_NONE;
    }

    void drawHeader() {
        lastLink_ = hid::statusCode();
        char st[32];
        if (hid::ready()) snprintf(st, sizeof(st), "%s conectado", hid::statusName());
        else snprintf(st, sizeof(st), "%s", hid::statusName());
        ui::header("Tableta PC", st, hid::ready() ? theme::OK : theme::WARN);
    }

    void wipeArea() {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, AREA_Y, SCREEN_W, AREA_H, theme::CANVAS);
        g.drawRect(0, AREA_Y, SCREEN_W, AREA_H, theme::BORDER);
        /* Marcas de esquina: el área entera es el monitor entero. */
        const int L = 10;
        g.drawFastHLine(3, AREA_Y + 3, L, theme::TEXT_DIM);   g.drawFastVLine(3, AREA_Y + 3, L, theme::TEXT_DIM);
        g.drawFastHLine(SCREEN_W - 3 - L, AREA_Y + 3, L, theme::TEXT_DIM); g.drawFastVLine(SCREEN_W - 4, AREA_Y + 3, L, theme::TEXT_DIM);
        g.drawFastHLine(3, BAR_Y - 4, L, theme::TEXT_DIM);    g.drawFastVLine(3, BAR_Y - 3 - L, L, theme::TEXT_DIM);
        g.drawFastHLine(SCREEN_W - 3 - L, BAR_Y - 4, L, theme::TEXT_DIM); g.drawFastVLine(SCREEN_W - 4, BAR_Y - 3 - L, L, theme::TEXT_DIM);
        ui::textCentered(ui::SMALL, SCREEN_W / 2, AREA_Y + AREA_H / 2 + 3, theme::BORDER,
                         drawMode_ ? "Area = monitor de la PC  |  apoyar = dibujar" : "Area = monitor  |  toque = clic");
    }

    void drawSlot(int s, bool pressed) {
        Adafruit_ILI9341& g = display::gfx();
        const int x = s * SLOT_W + 2, y = BAR_Y + 2, w = SLOT_W - 4, h = 26;
        const int cx = s * SLOT_W + SLOT_W / 2, cy = BAR_Y + 15;
        bool active = (s == S_DRAW && drawMode_) || (s == S_POINT && !drawMode_) || (s == S_INK && ink_);
        uint16_t bg = active ? (pressed ? theme::ACCENT_D : theme::ACCENT) : (pressed ? theme::SURFACE2 : theme::SURFACE);
        uint16_t fg = active ? theme::INK : theme::TEXT;
        g.fillRect(s * SLOT_W, BAR_Y, SLOT_W, SCREEN_H - BAR_Y, theme::BG);
        g.fillRoundRect(x, y, w, h, 6, bg);
        static const ui::Icon ICONS[S_COUNT] = { ui::ICON_HOME, ui::ICON_PEN, ui::ICON_POINTER, ui::ICON_RCLICK,
                                                 ui::ICON_UNDO, ui::ICON_REDO, ui::ICON_EYE, ui::ICON_TRASH };
        ui::icon(ICONS[s], cx, cy, fg, bg);
    }

    void act(int s) {
        switch (s) {
            case S_HOME:   ui::go(homeScreen()); return;
            case S_DRAW:
            case S_POINT:
                drawMode_ = s == S_DRAW;
                drawSlot(S_DRAW, false); drawSlot(S_POINT, false);
                wipeArea();
                return;
            case S_RCLICK: hid::click(hid::BTN_RIGHT); return;
            case S_UNDO:   hid::shortcut(hid::MOD_CTRL, 'z'); return;
            case S_REDO:   hid::shortcut(hid::MOD_CTRL, 'y'); return;
            case S_INK:    ink_ = !ink_; drawSlot(S_INK, false); return;
            case S_WIPE:   wipeArea(); return;
        }
    }

    /* Posición del lápiz con decimales, en píxeles del área (0..319, 0..179). */
    static void areaPos(const touch::Event& e, float* x, float* y) {
        float fx, fy;
        touchcal::apply(touch::calibration(), e.rawX, e.rawY, &fx, &fy);
        *x = fx;
        *y = fy - AREA_Y;
    }

    void send(float x, float y) {
        hid::pointerTo(x / (SCREEN_W - 1), y / (AREA_H - 1));
    }

    void inkTo(float x, float y) {
        int ix = (int)lroundf(x), iy = (int)lroundf(y) + AREA_Y;
        if (iy < AREA_Y + 1) iy = AREA_Y + 1;
        if (iy > BAR_Y - 2) iy = BAR_Y - 2;
        if (ink_ && drawMode_) {
            Adafruit_ILI9341& g = display::gfx();
            g.drawLine(inkX_, inkY_, ix, iy, theme::INK);
            g.drawLine(inkX_ + 1, inkY_, ix + 1, iy, theme::INK);
        }
        inkX_ = ix; inkY_ = iy;
    }

    void penDown(const touch::Event& e) {
        float x, y;
        areaPos(e, &x, &y);
        fx_.reset(); fy_.reset();
        x = fx_.filter(x, e.ms);
        y = fy_.filter(y, e.ms);
        down_ = true;
        x0_ = x; y0_ = y; t0_ = e.ms; maxTravel_ = 0;
        inkX_ = (int)lroundf(x); inkY_ = (int)lroundf(y) + AREA_Y;
        send(x, y);                                   /* primero mover sin clic... */
        if (drawMode_) hid::buttons(hid::BTN_LEFT);   /* ...después pulsar */
        inkTo(x, y);
    }

    void penMove(const touch::Event& e) {
        float x, y;
        areaPos(e, &x, &y);
        x = fx_.filter(x, e.ms);
        y = fy_.filter(y, e.ms);
        float d = hypotf(x - x0_, y - y0_);
        if (d > maxTravel_) maxTravel_ = d;
        send(x, y);
        inkTo(x, y);
    }

    void penUp(const touch::Event& e) {
        down_ = false;
        if (drawMode_) hid::buttons(0);
        else if (e.ms - t0_ <= TAP_MS && maxTravel_ <= TAP_PX) hid::click(hid::BTN_LEFT);
    }
};

TabletScreen s_tablet;

} /* namespace */

ui::Screen* tabletScreen() { return &s_tablet; }

} /* namespace app */
