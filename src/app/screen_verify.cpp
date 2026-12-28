/*
 * screen_verify.cpp — Verificación independiente de la calibración.
 *
 * Cinco cruces en posiciones que NO participaron en el ajuste (entre la
 * rejilla de calibración). Cada una se captura con el lápiz quieto y se
 * pasa por el modelo guardado: la distancia a la cruz es el error REAL que
 * verá el usuario. Se registra por el serial para que quede evidencia.
 * Umbrales de color: ≤ 3 px bueno, ≤ 6 px aceptable, más = recalibrar.
 */
#include <Arduino.h>
#include <math.h>
#include "screens.h"
#include "../config.h"
#include "../core/log.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"
#include "../ui/stable_sampler.h"

namespace app {
namespace {

const int N = 5;
const int VX[N] = { 90, 230, 160, 90, 230 };
const int VY[N] = { 70, 70, 170, 170, 120 };
const float GOOD_PX = 3.0f, FAIR_PX = 6.0f;

const ui::Button BTN_RECAL = { 16,  192, 136, 36, "Recalibrar", ui::SECONDARY };
const ui::Button BTN_OK    = { 168, 192, 136, 36, "Continuar",  ui::PRIMARY };

class VerifyScreen : public ui::Screen {
public:
    const char* name() const override { return "Verificacion"; }
    bool wantsTouchEvents() const override { return summary_; }

    void enter() override {
        idx_ = 0;
        summary_ = false;
        pressed_ = nullptr;
        sumErr_ = maxErr_ = 0;
        drawTarget();
        sampler_.start();
    }

    void tick(uint32_t now) override {
        if (summary_) return;
        ui::StableSampler::State st = sampler_.update(now);
        if (st == ui::StableSampler::DONE_OK) {
            float fx, fy;
            touchcal::apply(touch::calibration(), sampler_.rawX, sampler_.rawY, &fx, &fy);
            float err = hypotf(fx - VX[idx_], fy - VY[idx_]);
            err_[idx_] = err;
            sumErr_ += err;
            if (err > maxErr_) maxErr_ = err;
            LOG_I("VERIF %d objetivo=(%d,%d) medido=(%.1f,%.1f) error=%.2f px",
                  idx_ + 1, VX[idx_], VY[idx_], fx, fy, err);
            if (++idx_ < N) { drawTarget(); sampler_.start(); }
            else showSummary();
        } else if (st == ui::StableSampler::DONE_MOVED || st == ui::StableSampler::DONE_LIFTED) {
            sampler_.start();             /* misma cruz; el texto ya lo pide */
        }
    }

    void onTouch(const touch::Event& e) override {
        const ui::Button* hit = BTN_RECAL.contains(e.x, e.y) ? &BTN_RECAL
                              : BTN_OK.contains(e.x, e.y)    ? &BTN_OK : nullptr;
        if (e.type == touch::DOWN && hit) { pressed_ = hit; ui::drawButton(*hit, true); }
        else if (e.type == touch::UP && pressed_) {
            const ui::Button* b = pressed_;
            pressed_ = nullptr;
            ui::drawButton(*b, false);
            if (hit == b) ui::go(b == &BTN_RECAL ? calibrateScreen() : homeScreen());
        }
    }

private:
    ui::StableSampler sampler_;
    int   idx_ = 0;
    bool  summary_ = false;
    float err_[N] = {};
    float sumErr_ = 0, maxErr_ = 0;
    const ui::Button* pressed_ = nullptr;

    void drawTarget() {
        display::gfx().fillScreen(theme::BG);
        ui::header("Verificacion");
        ui::textCentered(ui::BODY, SCREEN_W / 2, 222, theme::TEXT_DIM,
                         "Toca el centro de la cruz, quieto");
        char b[16];
        snprintf(b, sizeof(b), "%d / %d", idx_ + 1, N);
        ui::text(ui::SMALL, SCREEN_W - 40, 17, theme::TEXT_DIM, b);
        ui::target(VX[idx_], VY[idx_], true);
    }

    static uint16_t colorFor(float e) {
        return e <= GOOD_PX ? theme::OK : e <= FAIR_PX ? theme::WARN : theme::ERR;
    }

    void showSummary() {
        summary_ = true;
        float mean = sumErr_ / N;
        LOG_I("VERIF resultado: error medio %.2f px, maximo %.2f px (%s)", mean, maxErr_,
              maxErr_ <= GOOD_PX ? "bueno" : maxErr_ <= FAIR_PX ? "aceptable" : "RECALIBRAR");

        Adafruit_ILI9341& g = display::gfx();
        g.fillScreen(theme::BG);
        ui::header("Calibracion lista", touch::calibrationSource(), theme::OK);
        g.fillRoundRect(16, 40, SCREEN_W - 32, 140, theme::RADIUS, theme::SURFACE);

        char b[48];
        snprintf(b, sizeof(b), "%.1f px", mean);
        ui::text(ui::DISPLAY_XL, 32, 86, colorFor(mean), b);
        ui::text(ui::BODY, 32, 108, theme::TEXT_DIM, "error medio en 5 puntos nuevos");
        snprintf(b, sizeof(b), "Maximo %.1f px", maxErr_);
        ui::text(ui::BODY_BOLD, 32, 134, colorFor(maxErr_), b);

        const CalReport& r = lastCalReport();
        if (r.valid) {
            snprintf(b, sizeof(b), "Modelo %s  |  LOOCV %.1f px",
                     r.order == touchcal::QUADRATIC ? "cuadratico" : "afin", r.q.cvMean);
            ui::text(ui::SMALL, 32, 160, theme::TEXT_DIM, b);
        }
        /* Barras por punto: se ve de un vistazo si el error se concentra. */
        for (int i = 0; i < N; i++) {
            int h = (int)fminf(err_[i] * 4.0f, 40.0f);
            g.fillRect(232 + i * 12, 170 - h, 8, h > 0 ? h : 1, colorFor(err_[i]));
        }
        ui::drawButton(BTN_RECAL);
        ui::drawButton(BTN_OK);
    }
};

VerifyScreen s_verify;

} /* namespace */

ui::Screen* verifyScreen() { return &s_verify; }

} /* namespace app */
