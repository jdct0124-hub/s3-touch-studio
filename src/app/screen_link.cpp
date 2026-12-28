/*
 * screen_link.cpp — Conexión PC: por dónde salen el puntero y el teclado.
 *
 *   ┌ cabecera: enlace en uso ─────────────────────────────┐
 *   │ USB (conector nativo)       estado     [ USB: PC/tele ]│
 *   │ BLUETOOTH  "S3 Touch XXXX"  estado + qué hacer        │
 *   │ [ Auto ] [ Solo USB ] [ Solo BT ]   ← ruta (NVS)      │
 *   │ [ Inicio ] [ Modo PC / Modo cel. ] [ Olvidar PCs ]    │
 *   └───────────────────────────────────────────────────────┘
 *
 * Modo PC / celular: puntero absoluto (Windows) o relativo (Android y las
 * teles no mueven el cursor con uno absoluto). Actúa sobre el enlace en
 * uso: por USB hay un único modo; por Bluetooth, uno por dispositivo. Sin
 * enlace el botón no hace nada.
 * USB: PC / tele: tipo de interfaz USB (usb_link.h); cambiarlo reinicia.
 * Olvidar PCs borra los vínculos Bluetooth guardados: pide un segundo
 * toque en 3 s. Después hay que quitar también el equipo en la PC
 * (Configuración > Bluetooth), o la PC seguirá intentando la clave vieja.
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../hid/ble_link.h"
#include "../hid/hid.h"
#include "../hid/usb_link.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const ui::Button BTN_AUTO   = { 8,   156, 98, 34, "Auto",     ui::SECONDARY };
const ui::Button BTN_USB    = { 111, 156, 98, 34, "Solo USB", ui::SECONDARY };
const ui::Button BTN_BLE    = { 214, 156, 98, 34, "Solo BT",  ui::SECONDARY };
const ui::Button BTN_HOME   = { 8,   202, 98, 32, "Inicio",   ui::SECONDARY };
const ui::Button BTN_PTR    = { 111, 202, 98, 32, "Modo PC",  ui::SECONDARY };
const ui::Button BTN_PTR_C  = { 111, 202, 98, 32, "Modo cel.", ui::PRIMARY };
const ui::Button BTN_FORGET = { 214, 202, 98, 32, "Olvidar PCs", ui::DANGER };
const ui::Button BTN_SURE   = { 214, 202, 98, 32, "Seguro?",  ui::DANGER };
const ui::Button BTN_ITF    = { 214, 38,  92, 32, "USB: PC",  ui::SECONDARY };
const ui::Button BTN_ITF_TV = { 214, 38,  92, 32, "USB: tele", ui::PRIMARY };
const ui::Button* const ROUTES[hid::ROUTE_COUNT] = { &BTN_AUTO, &BTN_USB, &BTN_BLE };
const ui::Button* const BUTTONS[] = { &BTN_AUTO, &BTN_USB, &BTN_BLE, &BTN_HOME, &BTN_PTR, &BTN_FORGET, &BTN_ITF };
const uint32_t CONFIRM_MS = 3000;

class LinkScreen : public ui::Screen {
public:
    const char* name() const override { return "Conexion PC"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_SETTINGS, 0, 0, 0, 0, 0 };
        events::publish(e);
        pressed_ = nullptr;
        confirmUntil_ = 0;
        lastCode_ = 0xFF;
        lastBonds_ = -2;
        display::gfx().fillScreen(theme::BG);
        drawButtons();
        refresh();
    }

    void tick(uint32_t now) override {
        if (confirmUntil_ && (int32_t)(now - confirmUntil_) >= 0) { confirmUntil_ = 0; ui::drawButton(BTN_FORGET); }
        if (now - lastMs_ < 500) return;
        lastMs_ = now;
        refresh();
    }

    void onTouch(const touch::Event& e) override {
        const ui::Button* hit = nullptr;
        for (const ui::Button* b : BUTTONS) if (b->contains(e.x, e.y)) hit = b;
        if (e.type == touch::DOWN && hit) { pressed_ = hit; drawOne(hit, true); }
        else if (e.type == touch::MOVE && pressed_ && hit != pressed_) { drawOne(pressed_, false); pressed_ = nullptr; }
        else if (e.type == touch::UP && pressed_) {
            const ui::Button* b = pressed_;
            pressed_ = nullptr;
            drawOne(b, false);
            if (hit == b) act(b);
        }
    }

private:
    const ui::Button* pressed_ = nullptr;
    uint32_t lastMs_ = 0, confirmUntil_ = 0;
    uint8_t lastCode_ = 0xFF;
    int lastBonds_ = -2;

    void act(const ui::Button* b) {
        if (b == &BTN_HOME) { ui::go(homeScreen()); return; }
        if (b == &BTN_ITF) {
            bool tv = hid::usb::itf() == hid::usb::ITF_TV;
            ui::header("Conexion PC", "Reiniciando...", theme::WARN);
            hid::usb::setItfAndRestart(tv ? hid::usb::ITF_PC : hid::usb::ITF_TV);   /* no vuelve */
        }
        if (b == &BTN_PTR) {
            if (hid::setPointerRelative(!hid::pointerIsRelative())) { lastCode_ = 0xFF; refresh(); }
            drawOne(&BTN_PTR, false);
            return;
        }
        if (b == &BTN_FORGET) {
            if (!confirmUntil_) { confirmUntil_ = millis() + CONFIRM_MS; ui::drawButton(BTN_SURE); return; }
            confirmUntil_ = 0;
            hid::ble::forgetAll();
            ui::drawButton(BTN_FORGET);
            lastBonds_ = -2;
            refresh();
            return;
        }
        for (int r = 0; r < hid::ROUTE_COUNT; r++) {
            if (b != ROUTES[r]) continue;
            hid::setRoute((hid::Route)r);
            drawButtons();
            lastCode_ = 0xFF;
            refresh();
        }
    }

    /* La ruta elegida se pinta como botón principal. */
    void drawOne(const ui::Button* b, bool pressed) {
        for (int r = 0; r < hid::ROUTE_COUNT; r++) {
            if (b != ROUTES[r]) continue;
            ui::Button s = *b;
            if (hid::route() == r) s.style = ui::PRIMARY;
            ui::drawButton(s, pressed);
            return;
        }
        if (b == &BTN_PTR) { ui::drawButton(hid::pointerIsRelative() ? BTN_PTR_C : BTN_PTR, pressed); return; }
        if (b == &BTN_ITF) {
            ui::drawButton(hid::usb::itf() == hid::usb::ITF_TV ? BTN_ITF_TV : BTN_ITF, pressed);
            return;
        }
        ui::drawButton(b == &BTN_FORGET && confirmUntil_ ? BTN_SURE : *b, pressed);
    }

    void drawButtons() { for (const ui::Button* b : BUTTONS) drawOne(b, false); }

    void refresh() {
        uint8_t code = hid::statusCode();
        int bonds = hid::ble::bondCount();
        if (code == lastCode_ && bonds == lastBonds_) return;
        lastCode_ = code;
        lastBonds_ = bonds;
        drawOne(&BTN_PTR, false);           /* el modo cambia con el dispositivo conectado */
        ui::header("Conexion PC", hid::statusName(), hid::ready() ? theme::OK : theme::WARN);
        drawUsb();
        drawBle(bonds);
    }

    void drawUsb() {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRoundRect(8, 34, SCREEN_W - 16, 40, theme::RADIUS, theme::SURFACE);
        ui::text(ui::SMALL, 18, 49, theme::TEXT_DIM, "USB (CONECTOR NATIVO)");
        bool off = hid::route() == hid::ROUTE_BLE;
        hid::usb::State u = hid::usb::state();
        uint16_t c = off ? theme::TEXT_DIM : u == hid::usb::READY ? theme::OK : theme::WARN;
        ui::text(ui::BODY_BOLD, 18, 68, c, off ? "No se usa (Solo BT)" : hid::usb::stateName(u));
        if (!off && hid::usb::bootProtocol()) ui::text(ui::SMALL, 110, 64, theme::WARN, "(arranque)");
        drawOne(&BTN_ITF, false);           /* el fondo de la tarjeta lo tapó */
    }

    void drawBle(int bonds) {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRoundRect(8, 80, SCREEN_W - 16, 70, theme::RADIUS, theme::SURFACE);
        ui::text(ui::SMALL, 18, 95, theme::TEXT_DIM, "BLUETOOTH LE");
        if (bonds >= 0)
            ui::textf(ui::SMALL, SCREEN_W - 120, 95, theme::TEXT_DIM, "%d/3 PC emparejada%s", bonds, bonds == 1 ? "" : "s");
        hid::ble::State s = hid::ble::state();
        char peer[20];
        hid::ble::peer(peer, sizeof(peer));
        switch (s) {
            case hid::ble::OFF:
                ui::text(ui::BODY_BOLD, 18, 116, theme::TEXT_DIM, "Apagado (Solo USB)");
                ui::text(ui::BODY, 18, 138, theme::TEXT_DIM, "Elige Auto o Solo BT para usarlo");
                break;
            case hid::ble::ADVERTISING:
                ui::textf(ui::BODY_BOLD, 18, 116, theme::WARN, "Visible: %s", hid::ble::deviceName());
                ui::text(ui::BODY, 18, 138, theme::TEXT, bonds > 0 ? "Esperando a la PC emparejada"
                                                                   : "PC: Bluetooth > Agregar dispositivo");
                break;
            case hid::ble::CONNECTED:
            case hid::ble::PAIRING:
                ui::text(ui::BODY_BOLD, 18, 116, theme::WARN, s == hid::ble::PAIRING ? "Emparejando..." : "Conectando...");
                ui::textf(ui::BODY, 18, 138, theme::TEXT_DIM, "PC %s", peer);
                break;
            case hid::ble::READY:
                ui::text(ui::BODY_BOLD, 18, 116, theme::OK,
                         hid::ble::pointerRelative() ? "Conectado (modo celular)" : "Conectado (modo PC)");
                ui::textf(ui::BODY, 18, 138, theme::TEXT_DIM, "PC %s", peer);
                break;
        }
    }
};

LinkScreen s_link;

} /* namespace */

ui::Screen* linkScreen() { return &s_link; }

} /* namespace app */
