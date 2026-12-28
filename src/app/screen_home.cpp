/*
 * screen_home.cpp — Inicio: selector de modo (rejilla 4x2).
 *
 * Tableta va primero: es la función principal (dibujar en otras apps).
 * Tele (F6): control remoto por teclado HID.
 * La sexta casilla es la de la PC: por dónde sale el HID (USB o Bluetooth)
 * y la dirección web, a la vista; al tocarla se abre Conexión PC.
 */
#include <Arduino.h>
#include <string.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../hid/hid.h"
#include "../hid/usb_link.h"
#include "../net/wifi_manager.h"
#include "../ui/icons.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int TILE_W = 70, TILE_H = 92;

struct Tile {
    int16_t x, y;
    ui::Icon icon;
    const char* title;
    const char* subtitle;
    bool enabled;
    bool contains(int px, int py) const { return px >= x && px < x + TILE_W && py >= y && py < y + TILE_H; }
};

enum TileId { T_TABLET = 0, T_NOTEBOOK, T_MOUSE, T_KEYBOARD, T_TV, T_SETTINGS, T_COUNT, T_LINK = T_COUNT };
const Tile TILES[T_COUNT] = {
    { 8,   36,  ui::ICON_TABLET,   "Tableta", "Dibuja PC", true },
    { 86,  36,  ui::ICON_PEN,      "Libreta", "En equipo", true },
    { 164, 36,  ui::ICON_MOUSE,    "Mouse",   "Touchpad",  true },
    { 242, 36,  ui::ICON_KEYBOARD, "Teclado", "Escribe",   true },
    { 8,   136, ui::ICON_TV,       "Tele",    "Control",   true },
    { 86,  136, ui::ICON_SLIDERS,  "Ajustes", "Wi-Fi...",  true },
};
/* La casilla de la PC ocupa las dos últimas columnas de la fila de abajo. */
const int STATUS_X = 164, STATUS_Y = 136, STATUS_W = 148;

class HomeScreen : public ui::Screen {
public:
    const char* name() const override { return "Inicio"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_HOME, 0, 0, 0, 0, 0 };
        events::publish(e);
        pressed_ = -1;
        display::gfx().fillScreen(theme::BG);
        ui::header(FW_NAME, "v" FW_VERSION);
        for (int i = 0; i < T_COUNT; i++) drawTile(i, false);
        lastLink_ = 0xFF;
        lastIp_[0] = 0;
        drawStatus();
    }

    void tick(uint32_t now) override {
        if (now - lastMs_ < 1000) return;
        lastMs_ = now;
        drawStatus();
    }

    void onTouch(const touch::Event& e) override {
        int hit = tileAt(e.x, e.y);
        if (e.type == touch::DOWN) {
            if (hit == T_LINK || (hit >= 0 && TILES[hit].enabled)) { pressed_ = hit; drawAny(hit, true); }
        } else if (e.type == touch::MOVE) {
            if (pressed_ >= 0 && hit != pressed_) { drawAny(pressed_, false); pressed_ = -1; }
        } else if (e.type == touch::UP && pressed_ >= 0) {
            int t = pressed_;
            pressed_ = -1;
            drawAny(t, false);
            if (hit == t) open(t);
        }
    }

private:
    int pressed_ = -1;
    uint32_t lastMs_ = 0;
    uint8_t lastLink_ = 0xFF;
    char lastIp_[16] = "";

    static int tileAt(int x, int y) {
        for (int i = 0; i < T_COUNT; i++) if (TILES[i].contains(x, y)) return i;
        if (x >= STATUS_X && x < STATUS_X + STATUS_W && y >= STATUS_Y && y < STATUS_Y + TILE_H) return T_LINK;
        return -1;
    }

    static void open(int i) {
        switch (i) {
            case T_TABLET:   ui::go(tabletScreen()); break;
            case T_NOTEBOOK: ui::go(drawScreen()); break;
            case T_MOUSE:    ui::go(mouseScreen()); break;
            case T_KEYBOARD: ui::go(keyboardScreen()); break;
            case T_TV:       ui::go(tvScreen()); break;
            case T_SETTINGS: ui::go(settingsScreen()); break;
            case T_LINK:     ui::go(linkScreen()); break;
            default: break;
        }
    }

    void drawAny(int i, bool pressed) {
        if (i == T_LINK) { lastLink_ = 0xFF; drawStatus(pressed); }
        else drawTile(i, pressed);
    }

    void drawTile(int i, bool pressed) {
        Adafruit_ILI9341& g = display::gfx();
        const Tile& t = TILES[i];
        uint16_t bg = pressed ? theme::SURFACE2 : theme::SURFACE;
        g.fillRoundRect(t.x, t.y, TILE_W, TILE_H, 12, bg);
        g.drawRoundRect(t.x, t.y, TILE_W, TILE_H, 12, pressed ? theme::ACCENT : theme::BORDER);
        uint16_t chip = t.enabled ? theme::ACCENT : theme::SURFACE2;
        int cx = t.x + TILE_W / 2;
        g.fillCircle(cx, t.y + 27, 17, chip);
        ui::icon(t.icon, cx, t.y + 27, t.enabled ? theme::INK : theme::TEXT_DIM, chip);
        ui::textCentered(ui::BODY_BOLD, cx, t.y + 68, t.enabled ? theme::TEXT : theme::TEXT_DIM, t.title);
        ui::textCentered(ui::SMALL, cx, t.y + 83, theme::TEXT_DIM, t.subtitle);
    }

    /* Casilla de la PC: "PC · <ruta>", el enlace en uso y la web. */
    void drawStatus(bool pressed = false) {
        uint8_t code = hid::statusCode();
        wifi::Status w = wifi::status();
        const char* ip = w.sta == wifi::STA_CONNECTED ? w.staIp : w.apIp;
        if (code == lastLink_ && strcmp(ip, lastIp_) == 0) return;
        lastLink_ = code;
        snprintf(lastIp_, sizeof(lastIp_), "%s", ip);
        Adafruit_ILI9341& g = display::gfx();
        g.fillRoundRect(STATUS_X, STATUS_Y, STATUS_W, TILE_H, 12, pressed ? theme::SURFACE2 : theme::BG);
        g.drawRoundRect(STATUS_X, STATUS_Y, STATUS_W, TILE_H, 12, pressed ? theme::ACCENT : theme::BORDER);
        hid::Route r = hid::route();
        ui::text(ui::SMALL, STATUS_X + 10, STATUS_Y + 18, theme::TEXT_DIM,
                 r == hid::ROUTE_USB ? "PC - solo USB" : r == hid::ROUTE_BLE ? "PC - solo BT" : "PC - auto");
        if (hid::usb::itf() == hid::usb::ITF_TV)
            ui::text(ui::SMALL, STATUS_X + 92, STATUS_Y + 18, theme::WARN, "USB: tele");
        hid::Link l = hid::link();
        ui::text(ui::BODY_BOLD, STATUS_X + 10, STATUS_Y + 38, l != hid::LINK_NONE ? theme::OK : theme::WARN,
                 l == hid::LINK_USB ? "USB" : l == hid::LINK_BLE ? "Bluetooth" : "Sin PC");
        ui::text(ui::SMALL, STATUS_X + 10, STATUS_Y + 60, theme::TEXT_DIM, "WEB");
        ui::text(ui::SMALL, STATUS_X + 10, STATUS_Y + 76, theme::ACCENT, lastIp_);
    }
};

HomeScreen s_home;

} /* namespace */

ui::Screen* homeScreen() { return &s_home; }

} /* namespace app */
