/*
 * screen_pair.cpp — Emparejamiento Bluetooth.
 *
 * Aparece SOLA, encima de cualquier pantalla, cuando la PC o el celular
 * piden emparejar (watchPairing(), en cada vuelta del loop) y vuelve a la
 * pantalla de antes al terminar. Dos métodos, según lo que negocie el otro:
 *   COMPARAR  (Android, iPhone, Windows): los dos muestran el mismo número;
 *             se toca "Si" aquí y "Vincular"/"Sí" allí. La pila espera la
 *             respuesta como mucho 25 s (ble_link.cpp).
 *   CÓDIGO    (emparejamiento antiguo): se escribe en la PC el código de
 *             aquí. Si nadie lo escribe en PAIR_TIMEOUT_MS se corta.
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/log.h"
#include "../hal/display.h"
#include "../hid/ble_link.h"
#include "../hid/hid.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const ui::Button BTN_CANCEL = { 96, 198, 128, 34, "Cancelar", ui::SECONDARY };
const ui::Button BTN_NO     = { 20, 198, 130, 34, "No",       ui::SECONDARY };
const ui::Button BTN_YES    = { 170, 198, 130, 34, "Si, coincide", ui::PRIMARY };
const uint32_t PAIR_TIMEOUT_MS = 60000;
const uint32_t RESULT_MS = 1800;

class PairScreen : public ui::Screen {
public:
    const char* name() const override { return "Emparejar BT"; }

    void back() { ui::go(prev_ ? prev_ : homeScreen()); }
    void setPrevious(ui::Screen* s) { prev_ = s; }

    void enter() override {
        hid::buttons(0);                    /* nada queda pulsado en la PC */
        hid::ble::takePairResult();         /* descarta un resultado viejo */
        compare_ = hid::ble::pairNeedsConfirm();
        t0_ = millis();
        doneAt_ = 0;
        pressed_ = nullptr;
        answered_ = false;
        Adafruit_ILI9341& g = display::gfx();
        g.fillScreen(theme::BG);
        ui::header("Bluetooth", "Emparejar", theme::ACCENT);
        if (compare_) {
            ui::textCentered(ui::BODY, SCREEN_W / 2, 64, theme::TEXT, "Debe salir el MISMO numero");
            ui::textCentered(ui::BODY, SCREEN_W / 2, 84, theme::TEXT_DIM, "en la PC o el celular");
        } else {
            ui::textCentered(ui::BODY, SCREEN_W / 2, 64, theme::TEXT, "Escribe este codigo en la PC");
            ui::textCentered(ui::BODY, SCREEN_W / 2, 84, theme::TEXT_DIM, "y pulsa Conectar");
        }
        g.fillRoundRect(40, 100, SCREEN_W - 80, 60, theme::RADIUS, theme::SURFACE);
        uint32_t pk = hid::ble::passkey();
        char b[12];
        snprintf(b, sizeof(b), "%03lu %03lu", (unsigned long)(pk / 1000), (unsigned long)(pk % 1000));
        ui::textCentered(ui::DISPLAY_XL, SCREEN_W / 2, 143, theme::INK, b);
        ui::textCentered(ui::SMALL, SCREEN_W / 2, 182, theme::TEXT_DIM, hid::ble::deviceName());
        drawButtons();
        LOG_I("BLE: emparejando (%s)", compare_ ? "comparar numero" : "codigo en pantalla");
    }

    void tick(uint32_t now) override {
        if (doneAt_) {
            if (now - doneAt_ >= RESULT_MS) back();
            return;
        }
        if (hid::ble::state() == hid::ble::PAIRING) {
            if (!compare_ && now - t0_ >= PAIR_TIMEOUT_MS) { LOG_W("BLE: nadie escribio el codigo"); hid::ble::cancelPairing(); }
            return;
        }
        hid::ble::PairResult r = hid::ble::takePairResult();
        bool ok = r == hid::ble::PAIR_OK;
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, 96, SCREEN_W, SCREEN_H - 96, theme::BG);
        ui::textCentered(ui::TITLE, SCREEN_W / 2, 140, ok ? theme::OK : theme::ERR,
                         ok ? "Emparejado" : "No se emparejo");
        if (!ok) ui::textCentered(ui::BODY, SCREEN_W / 2, 170, theme::TEXT_DIM, "Rechazado, cancelado o sin respuesta");
        LOG_I("BLE: emparejamiento %s", ok ? "OK" : "fallido");
        doneAt_ = now ? now : 1;
    }

    void onTouch(const touch::Event& e) override {
        if (doneAt_ || answered_) return;
        const ui::Button* hit = nullptr;
        for (const ui::Button* b : buttons()) if (b && b->contains(e.x, e.y)) hit = b;
        if (e.type == touch::DOWN && hit) { pressed_ = hit; ui::drawButton(*hit, true); }
        else if (e.type == touch::MOVE && pressed_ && hit != pressed_) { ui::drawButton(*pressed_); pressed_ = nullptr; }
        else if (e.type == touch::UP && pressed_) {
            const ui::Button* b = pressed_;
            pressed_ = nullptr;
            ui::drawButton(*b);
            if (hit != b) return;
            if (b == &BTN_YES) { hid::ble::confirmPairing(true); answered_ = true; waiting(); }
            else hid::ble::cancelPairing();         /* No / Cancelar */
        }
    }

private:
    ui::Screen* prev_ = nullptr;
    uint32_t t0_ = 0, doneAt_ = 0;
    const ui::Button* pressed_ = nullptr;
    bool compare_ = false, answered_ = false;

    struct Set { const ui::Button* b[2]; const ui::Button* const* begin() const { return b; }
                 const ui::Button* const* end() const { return b + 2; } };
    Set buttons() const { return compare_ ? Set{ { &BTN_NO, &BTN_YES } } : Set{ { &BTN_CANCEL, nullptr } }; }

    void drawButtons() { for (const ui::Button* b : buttons()) if (b) ui::drawButton(*b); }

    /* Tras "Si" falta que el otro lado confirme también. */
    void waiting() {
        display::gfx().fillRect(0, 192, SCREEN_W, SCREEN_H - 192, theme::BG);
        ui::textCentered(ui::BODY, SCREEN_W / 2, 220, theme::TEXT_DIM, "Confirma tambien en la PC o el celular");
    }
};

PairScreen s_pair;

} /* namespace */

void watchPairing() {
    if (hid::ble::state() != hid::ble::PAIRING || ui::current() == &s_pair) return;
    s_pair.setPrevious(ui::current());
    ui::go(&s_pair);
}

} /* namespace app */
