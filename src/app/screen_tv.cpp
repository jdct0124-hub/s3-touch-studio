/*
 * screen_tv.cpp — Modo Tele: control remoto por teclado HID.
 *
 *   ┌ Tele ───────────────────────────── USB / Bluetooth ┐
 *   │                 [   ▲   ]                          │
 *   │       [  ◄  ]   [  OK   ]   [  ►  ]                │
 *   │                 [   ▼   ]                          │
 *   │ [ Salir ] [ Atras ] [ Inicio ] [ Teclado ]         │
 *   └────────────────────────────────────────────────────┘
 *
 * Por qué teclado y no mouse: la tele Samsung (Tizen) usa UNA sola parte
 * del dispositivo USB según cómo se anuncia la interfaz (usb_link.h). Con
 * la interfaz de teclado, flechas + Enter recorren sus menús y el Teclado
 * escribe en el buscador. Al entrar, si el USB no está en tipo "tele", se
 * cambia y el equipo se reinicia (≈3 s) directamente en esta pantalla.
 *
 * Las teclas se MANTIENEN mientras el dedo está apoyado: la tele repite
 * sola, como con un teclado real. Atrás = Esc e Inicio = tecla Windows
 * [hipótesis: sin documentación de Samsung; ajustar si no responden].
 */
#include <Arduino.h>
#include <Preferences.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../core/log.h"
#include "../hal/display.h"
#include "../hid/hid.h"
#include "../hid/kb_layouts.h"
#include "../hid/usb_link.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

enum KeyId { K_UP = 0, K_LEFT, K_OK, K_RIGHT, K_DOWN, K_EXIT, K_BACK, K_HOME, K_TEXT, K_COUNT };
enum Arrow : uint8_t { A_NONE = 0, A_UP, A_DOWN, A_LEFT, A_RIGHT };

struct Key {
    ui::Button b;
    Arrow arrow;
    uint8_t hid;            /* tecla HID (0 = ninguna) */
    uint8_t mods;           /* modificadores HID (0x08 = Windows izquierda) */
};

const uint8_t MOD_GUI = 0x08;
const Key KEYS[K_COUNT] = {
    { { 122, 34,  76, 44, "",        ui::SECONDARY }, A_UP,    kb::K_UP,     0 },
    { { 38,  84,  80, 52, "",        ui::SECONDARY }, A_LEFT,  kb::K_LEFT,   0 },
    { { 122, 84,  76, 52, "OK",      ui::PRIMARY   }, A_NONE,  kb::K_ENTER,  0 },
    { { 202, 84,  80, 52, "",        ui::SECONDARY }, A_RIGHT, kb::K_RIGHT,  0 },
    { { 122, 140, 76, 44, "",        ui::SECONDARY }, A_DOWN,  kb::K_DOWN,   0 },
    { { 6,   196, 74, 38, "Salir",   ui::SECONDARY }, A_NONE,  0,            0 },
    { { 84,  196, 74, 38, "Atras",   ui::SECONDARY }, A_NONE,  kb::K_ESC,    0 },
    { { 162, 196, 74, 38, "Inicio",  ui::SECONDARY }, A_NONE,  0,            MOD_GUI },
    { { 240, 196, 74, 38, "Teclado", ui::SECONDARY }, A_NONE,  0,            0 },
};
const uint32_t SWITCH_DELAY_MS = 900;     /* que se lea el aviso antes de reiniciar */

class TvScreen : public ui::Screen {
public:
    const char* name() const override { return "Tele"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_TV, 0, 0, 0, 0, 0 };
        events::publish(e);
        hid::buttons(0);
        hid::keyUp();
        pressed_ = -1;
        switchAt_ = 0;
        display::gfx().fillScreen(theme::BG);
        /* Por Bluetooth no hace falta tocar el USB. */
        if (hid::route() != hid::ROUTE_BLE && hid::usb::itf() != hid::usb::ITF_TV) {
            ui::header("Tele", "Preparando USB", theme::WARN);
            ui::textCentered(ui::BODY_BOLD, SCREEN_W / 2, 100, theme::TEXT, "Cambiando el USB al tipo tele");
            ui::textCentered(ui::BODY, SCREEN_W / 2, 126, theme::TEXT_DIM, "El equipo se reinicia y vuelve aqui");
            ui::textCentered(ui::SMALL, SCREEN_W / 2, 160, theme::TEXT_DIM, "Para la PC: Inicio > PC > USB: PC");
            switchAt_ = millis() + SWITCH_DELAY_MS;
            return;
        }
        lastLink_ = 0xFF;
        for (int i = 0; i < K_COUNT; i++) drawKey(i, false);
        drawHeader();
    }

    void tick(uint32_t now) override {
        if (switchAt_) {
            if ((int32_t)(now - switchAt_) >= 0) {
                requestBootHere();
                hid::usb::setItfAndRestart(hid::usb::ITF_TV);     /* no vuelve */
            }
            return;
        }
        if (hid::statusCode() != lastLink_) drawHeader();
    }

    void onTouch(const touch::Event& e) override {
        if (switchAt_) return;
        int hit = keyAt(e.x, e.y);
        if (e.type == touch::DOWN) {
            if (hit < 0) return;
            pressed_ = hit;
            drawKey(hit, true);
            press(hit);
        } else if (e.type == touch::MOVE) {
            if (pressed_ >= 0 && hit != pressed_) { release(); }
        } else if (e.type == touch::UP && pressed_ >= 0) {
            int k = pressed_;
            release();
            if (hit != k) return;
            if (k == K_EXIT) ui::go(homeScreen());
            else if (k == K_TEXT) ui::go(keyboardScreen());
        }
    }

private:
    int pressed_ = -1;
    uint32_t switchAt_ = 0;
    uint8_t lastLink_ = 0xFF;

    static int keyAt(int x, int y) {
        for (int i = 0; i < K_COUNT; i++) if (KEYS[i].b.contains(x, y)) return i;
        return -1;
    }

    /* La tecla baja al apoyar y sube al levantar (o al salirse del botón). */
    static void press(int k) {
        const Key& key = KEYS[k];
        if (key.hid || key.mods) hid::keyDown(key.hid, key.mods);
    }

    void release() {
        hid::keyUp();
        drawKey(pressed_, false);
        pressed_ = -1;
    }

    void drawHeader() {
        lastLink_ = hid::statusCode();
        char b[32];
        if (hid::ready()) snprintf(b, sizeof(b), "%s conectado", hid::statusName());
        else snprintf(b, sizeof(b), "Conecta la tele");
        ui::header("Tele", b, hid::ready() ? theme::OK : theme::WARN);
    }

    void drawKey(int i, bool pressed) {
        const Key& k = KEYS[i];
        ui::drawButton(k.b, pressed);
        if (k.arrow == A_NONE) return;
        Adafruit_ILI9341& g = display::gfx();
        int cx = k.b.x + k.b.w / 2, cy = k.b.y + k.b.h / 2;
        uint16_t c = theme::TEXT;
        switch (k.arrow) {
            case A_UP:    g.fillTriangle(cx - 10, cy + 6, cx + 10, cy + 6, cx, cy - 8, c); break;
            case A_DOWN:  g.fillTriangle(cx - 10, cy - 6, cx + 10, cy - 6, cx, cy + 8, c); break;
            case A_LEFT:  g.fillTriangle(cx + 6, cy - 10, cx + 6, cy + 10, cx - 8, cy, c); break;
            case A_RIGHT: g.fillTriangle(cx - 6, cy - 10, cx - 6, cy + 10, cx + 8, cy, c); break;
            default: break;
        }
    }

    static void requestBootHere() {
        Preferences p;
        if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("bootscr", MODE_TV); p.end(); }
    }
};

TvScreen s_tv;

} /* namespace */

ui::Screen* tvScreen() { return &s_tv; }

/* Pantalla de arranque: Inicio, o la que pidió un reinicio (una sola vez). */
ui::Screen* startScreen() {
    Preferences p;
    uint8_t m = MODE_HOME;
    if (p.begin(NVS_NAMESPACE, false)) {
        m = p.getUChar("bootscr", MODE_HOME);
        if (m != MODE_HOME) p.remove("bootscr");
        p.end();
    }
    return m == MODE_TV ? tvScreen() : homeScreen();
}

} /* namespace app */
