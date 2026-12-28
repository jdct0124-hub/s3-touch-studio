/*
 * screen_settings.cpp — Ajustes: cómo conectarse desde la PC o el celular.
 *
 * Muestra la red propia del equipo (nombre, clave, dirección) y el estado de
 * la red de casa, y da acceso a calibración y diagnóstico. La clave del
 * punto de acceso solo se ve aquí, en el equipo: no viaja por la web.
 */
#include <Arduino.h>
#include <string.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../net/web_server.h"
#include "../net/wifi_manager.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const ui::Button BTN_HOME = { 8,   202, 98, 32, "Inicio",     ui::SECONDARY };
const ui::Button BTN_CAL  = { 111, 202, 98, 32, "Calibrar",   ui::SECONDARY };
const ui::Button BTN_DIAG = { 214, 202, 98, 32, "Diagnostico", ui::SECONDARY };
const ui::Button* const BUTTONS[] = { &BTN_HOME, &BTN_CAL, &BTN_DIAG };

class SettingsScreen : public ui::Screen {
public:
    const char* name() const override { return "Ajustes"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_SETTINGS, 0, 0, 0, 0, 0 };
        events::publish(e);
        pressed_ = nullptr;
        memset(&last_, 0xFF, sizeof(last_));    /* fuerza el primer repintado */
        lastWs_ = -1;
        display::gfx().fillScreen(theme::BG);
        for (const ui::Button* b : BUTTONS) ui::drawButton(*b);
        refresh();
    }

    void tick(uint32_t now) override {
        if (now - lastMs_ < 1000) return;
        lastMs_ = now;
        refresh();
    }

    void onTouch(const touch::Event& e) override {
        const ui::Button* hit = nullptr;
        for (const ui::Button* b : BUTTONS) if (b->contains(e.x, e.y)) hit = b;
        if (e.type == touch::DOWN && hit) { pressed_ = hit; ui::drawButton(*hit, true); }
        else if (e.type == touch::MOVE && pressed_ && hit != pressed_) { ui::drawButton(*pressed_, false); pressed_ = nullptr; }
        else if (e.type == touch::UP && pressed_) {
            const ui::Button* b = pressed_;
            pressed_ = nullptr;
            ui::drawButton(*b, false);
            if (hit != b) return;
            if (b == &BTN_HOME) ui::go(homeScreen());
            else if (b == &BTN_CAL) ui::go(calibrateScreen());
            else ui::go(diagScreen());
        }
    }

private:
    const ui::Button* pressed_ = nullptr;
    wifi::Status last_;
    int lastWs_ = -1;
    uint32_t lastMs_ = 0;

    void refresh() {
        wifi::Status st = wifi::status();
        int ws = web::clientCount();
        if (ws != lastWs_) {
            char b[24];
            snprintf(b, sizeof(b), ws ? "Web: %d conectado%s" : "Web: sin clientes", ws, ws > 1 ? "s" : "");
            ui::header("Ajustes", b, ws ? theme::OK : theme::TEXT_DIM);
            lastWs_ = ws;
        }
        if (memcmp(&st, &last_, sizeof(st)) == 0) return;
        last_ = st;
        drawAp(st);
        drawSta(st);
    }

    void drawAp(const wifi::Status& st) {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRoundRect(8, 36, SCREEN_W - 16, 92, theme::RADIUS, theme::SURFACE);
        ui::text(ui::SMALL, 20, 52, theme::TEXT_DIM, "RED DEL EQUIPO (siempre activa)");
        ui::text(ui::BODY_BOLD, 20, 72, theme::TEXT, st.apSsid);
        ui::textf(ui::BODY, 20, 94, theme::TEXT, "Clave: %s", st.apPass);
        ui::textf(ui::BODY_BOLD, 20, 118, theme::ACCENT, "http://%s", st.apIp);
        if (st.apClients)
            ui::textf(ui::SMALL, SCREEN_W - 92, 52, theme::OK, "%u equipo%s", st.apClients, st.apClients > 1 ? "s" : "");
    }

    void drawSta(const wifi::Status& st) {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRoundRect(8, 134, SCREEN_W - 16, 60, theme::RADIUS, theme::SURFACE);
        ui::text(ui::SMALL, 20, 150, theme::TEXT_DIM, "WI-FI DE CASA");
        switch (st.sta) {
            case wifi::STA_CONNECTED:
                ui::textf(ui::BODY_BOLD, 20, 170, theme::OK, "%s  %d dBm", st.staSsid, st.rssi);
                ui::textf(ui::BODY, 20, 188, theme::TEXT, "http://%s  o  s3touch.local", st.staIp);
                break;
            case wifi::STA_CONNECTING:
                ui::textf(ui::BODY_BOLD, 20, 170, theme::WARN, "Conectando a %s...", st.staSsid);
                break;
            case wifi::STA_WAITING:
                ui::textf(ui::BODY_BOLD, 20, 170, theme::ERR, "%s no responde", st.staSsid);
                ui::textf(ui::BODY, 20, 188, theme::TEXT_DIM, "Reintento en %lu s", (unsigned long)st.retryInS);
                break;
            default:
                ui::text(ui::BODY, 20, 170, theme::TEXT, "Sin configurar.");
                ui::text(ui::BODY, 20, 188, theme::TEXT_DIM, "Se configura desde la web.");
                break;
        }
    }
};

SettingsScreen s_settings;

} /* namespace */

ui::Screen* settingsScreen() { return &s_settings; }

} /* namespace app */
