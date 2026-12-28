/*
 * screen_diag.cpp — Diagnóstico del táctil y prueba de continuidad de trazos.
 *
 * Arriba: lecturas en vivo (crudo X/Y, presión Z, PENIRQ, posición
 * calibrada, frecuencia real de muestreo y coste de una lectura SPI).
 * Centro: lienzo; cada trazo se dibuja y, al levantar, se registra por el
 * serial con sus estadísticas → evidencia medible de "trazos continuos".
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/log.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int INFO_Y = theme::HEADER_H;          /* banda de lecturas */
const int INFO_H = 24;
const int CANVAS_Y0 = INFO_Y + INFO_H;       /* 52  */
const int CANVAS_Y1 = 196;                   /* exclusivo */

const ui::Button BTN_HOME  = { 6,   202, 74, 32, "Inicio",    ui::SECONDARY };
const ui::Button BTN_CAL   = { 84,  202, 74, 32, "Calibrar",  ui::SECONDARY };
const ui::Button BTN_VER   = { 162, 202, 74, 32, "Verificar", ui::SECONDARY };
const ui::Button BTN_CLEAR = { 240, 202, 74, 32, "Limpiar",   ui::PRIMARY };
const ui::Button* const BUTTONS[] = { &BTN_HOME, &BTN_CAL, &BTN_VER, &BTN_CLEAR };

class DiagScreen : public ui::Screen {
public:
    const char* name() const override { return "Diagnostico"; }

    void enter() override {
        Adafruit_ILI9341& g = display::gfx();
        g.fillScreen(theme::BG);
        ui::header("Diagnostico tactil", touch::available() ? touch::calibrationSource() : "SIN TACTIL",
                   touch::available() ? (touch::hasCalibration() ? theme::OK : theme::WARN) : theme::ERR);
        g.fillRect(0, INFO_Y, SCREEN_W, INFO_H, theme::SURFACE);
        g.drawFastHLine(0, CANVAS_Y1, SCREEN_W, theme::BORDER);
        for (const ui::Button* b : BUTTONS) ui::drawButton(*b);
        if (!touch::available())
            ui::textCentered(ui::BODY, SCREEN_W / 2, 128, theme::ERR, "XPT2046 no detectado al arrancar");
        else
            ui::textCentered(ui::BODY, SCREEN_W / 2, 128, theme::TEXT_DIM, "Dibuja aqui con el lapiz");
        hint_ = true;
        pressed_ = nullptr;
        inStroke_ = false;
        lastInfo_ = 0;
        winPolls_ = touch::stats().polls;
        winStart_ = millis();
    }

    void onTouch(const touch::Event& e) override {
        last_ = e;
        if (e.type == touch::DOWN) {
            pressed_ = buttonAt(e.x, e.y);
            if (pressed_) { ui::drawButton(*pressed_, true); return; }
            if (!inCanvas(e.y)) return;
            if (hint_) { display::gfx().fillRect(0, CANVAS_Y0, SCREEN_W, CANVAS_Y1 - CANVAS_Y0, theme::BG); hint_ = false; }
            startStroke(e);
        } else if (e.type == touch::MOVE) {
            if (pressed_) {
                if (buttonAt(e.x, e.y) != pressed_) { ui::drawButton(*pressed_, false); pressed_ = nullptr; }
                return;
            }
            if (inStroke_) extendStroke(e);
        } else if (e.type == touch::UP) {
            if (pressed_) { const ui::Button* b = pressed_; pressed_ = nullptr; ui::drawButton(*b, false); act(b); return; }
            if (inStroke_) endStroke(e);
        }
    }

    void tick(uint32_t now) override {
        if (now - lastInfo_ < 200) return;              /* lecturas a 5 Hz */
        lastInfo_ = now;
        touch::Stats st = touch::stats();
        if (now - winStart_ >= 1000) {
            hz_ = (int)((st.polls - winPolls_) * 1000UL / (now - winStart_));
            winPolls_ = st.polls;
            winStart_ = now;
        }
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, INFO_Y, SCREEN_W, INFO_H, theme::SURFACE);
        bool down = inStroke_ || pressed_;
        ui::textf(ui::SMALL, 8, INFO_Y + 11, down ? theme::TEXT : theme::TEXT_DIM,
                  "X%4d Y%4d Z%4d  IRQ:%s%s", last_.rawX, last_.rawY, last_.z,
                  touch::irqActive() ? "LOW" : "hi ", st.irqTrusted ? "*" : " ");
        ui::textf(ui::SMALL, 8, INFO_Y + 21, theme::TEXT_DIM, "pos %3d,%3d  muestreo %3d Hz  lectura %lu us",
                  last_.x, last_.y, hz_, (unsigned long)st.lastReadUs);
    }

private:
    touch::Event last_;
    const ui::Button* pressed_ = nullptr;
    bool  hint_ = true, inStroke_ = false;
    int   prevX_ = 0, prevY_ = 0;
    uint32_t lastInfo_ = 0, winStart_ = 0, winPolls_ = 0;
    int   hz_ = 0;
    /* Estadística del trazo en curso */
    uint32_t sStart_ = 0, sPrevMs_ = 0, sMaxGap_ = 0, sPolls0_ = 0;
    int   sEvents_ = 0;
    float sLen_ = 0;
    int   strokes_ = 0;

    static bool inCanvas(int y) { return y >= CANVAS_Y0 + 2 && y < CANVAS_Y1 - 2; }

    static const ui::Button* buttonAt(int x, int y) {
        for (const ui::Button* b : BUTTONS) if (b->contains(x, y)) return b;
        return nullptr;
    }

    void act(const ui::Button* b) {
        if (b == &BTN_HOME) ui::go(homeScreen());
        else if (b == &BTN_CAL) ui::go(calibrateScreen());
        else if (b == &BTN_VER) ui::go(verifyScreen());
        else { display::gfx().fillRect(0, CANVAS_Y0, SCREEN_W, CANVAS_Y1 - CANVAS_Y0, theme::BG); }
    }

    void dot(int x, int y) { display::gfx().fillCircle(x, y, 1, theme::INK); }

    void startStroke(const touch::Event& e) {
        inStroke_ = true;
        prevX_ = e.x; prevY_ = e.y;
        dot(e.x, e.y);
        sStart_ = sPrevMs_ = e.ms;
        sMaxGap_ = 0; sEvents_ = 1; sLen_ = 0;
        sPolls0_ = touch::stats().polls;
    }

    void extendStroke(const touch::Event& e) {
        if (!inCanvas(e.y)) return;                    /* se recorta al lienzo */
        Adafruit_ILI9341& g = display::gfx();
        /* 2 px de grosor: dos líneas desplazadas + punto redondo en el nudo. */
        g.drawLine(prevX_, prevY_, e.x, e.y, theme::INK);
        g.drawLine(prevX_ + 1, prevY_, e.x + 1, e.y, theme::INK);
        dot(e.x, e.y);
        sLen_ += hypotf((float)(e.x - prevX_), (float)(e.y - prevY_));
        uint32_t gap = e.ms - sPrevMs_;
        if (gap > sMaxGap_) sMaxGap_ = gap;
        sPrevMs_ = e.ms;
        sEvents_++;
        prevX_ = e.x; prevY_ = e.y;
    }

    void endStroke(const touch::Event& e) {
        inStroke_ = false;
        uint32_t dur = e.ms - sStart_;
        uint32_t polls = touch::stats().polls - sPolls0_;
        strokes_++;
        LOG_I("TRAZO %d: %lu ms, %d eventos, %lu lecturas (%lu Hz), hueco max entre movimientos %lu ms, %.0f px",
              strokes_, (unsigned long)dur, sEvents_, (unsigned long)polls,
              dur ? (unsigned long)(polls * 1000UL / dur) : 0UL,
              (unsigned long)sMaxGap_, sLen_);
    }
};

DiagScreen s_diag;

} /* namespace */

ui::Screen* diagScreen() { return &s_diag; }

} /* namespace app */
