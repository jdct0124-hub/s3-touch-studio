/*
 * screen_calibrate.cpp — Calibración táctil de 9 puntos.
 *
 * Flujo: 9 cruces en rejilla 3x3 a 20 px del borde → ajuste AFIN y
 * CUADRATICO → se elige por LOOCV (touchcal.h). Criterio de aceptación:
 *   residuo máximo ≤ 6 px y LOOCV máximo ≤ 8 px  (los de la calculadora).
 * Si no se cumple, la LOOCV dice qué punto falló y se repite SOLO ese (hasta
 * 3 veces); después se repite la tanda entera (hasta 3 tandas).
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/log.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"
#include "../ui/stable_sampler.h"

namespace app {

static CalReport s_report = {};
const CalReport& lastCalReport() { return s_report; }

namespace {

const int N = 9;
const int M = 20;                                   /* margen al borde (px) */
const int PX[N] = { M, SCREEN_W / 2, SCREEN_W - 1 - M,
                    SCREEN_W - 1 - M, SCREEN_W / 2, M,
                    M, SCREEN_W / 2, SCREEN_W - 1 - M };      /* en "serpiente" */
const int PY[N] = { M, M, M,
                    SCREEN_H / 2, SCREEN_H / 2, SCREEN_H / 2,
                    SCREEN_H - 1 - M, SCREEN_H - 1 - M, SCREEN_H - 1 - M };
const float FIT_MAX = 6.0f, CV_MAX = 8.0f;
const int MAX_RECAPTURES = 3, MAX_ATTEMPTS = 3;

class CalibrateScreen : public ui::Screen {
public:
    const char* name() const override { return "Calibracion"; }
    bool wantsTouchEvents() const override { return false; }

    void enter() override {
        attempt_ = 1;
        resetRound();
        if (!touch::available()) { failUntil_ = millis() + 4000; drawNoTouch(); return; }
        failUntil_ = 0;
        drawAll("Toca el centro de cada cruz", "y manten el lapiz quieto");
        sampler_.start();
    }

    void tick(uint32_t now) override {
        if (failUntil_) { if ((int32_t)(now - failUntil_) >= 0) ui::go(diagScreen()); return; }
        if (msgUntil_) {
            if ((int32_t)(now - msgUntil_) < 0) return;
            msgUntil_ = 0;
            drawAll(hint1_, hint2_);
            sampler_.start();
            return;
        }
        switch (sampler_.update(now)) {
            case ui::StableSampler::DONE_OK:     onCaptured(); break;
            case ui::StableSampler::DONE_MOVED:  retryPoint("El lapiz se movio:", "toca y mantenlo quieto"); break;
            case ui::StableSampler::DONE_LIFTED: retryPoint("Manten el lapiz apoyado", "medio segundo"); break;
            default: break;
        }
    }

private:
    ui::StableSampler sampler_;
    int  rx_[N], ry_[N];
    bool have_[N];
    int  idx_ = 0, recaptures_ = 0, attempt_ = 1;
    uint32_t msgUntil_ = 0, failUntil_ = 0;
    const char* hint1_ = "";
    const char* hint2_ = "";

    void resetRound() {
        for (int i = 0; i < N; i++) have_[i] = false;
        idx_ = 0;
        recaptures_ = 0;
    }

    int done() const { int c = 0; for (int i = 0; i < N; i++) c += have_[i]; return c; }

    void drawAll(const char* l1, const char* l2) {
        Adafruit_ILI9341& g = display::gfx();
        g.fillScreen(theme::BG);
        for (int i = 0; i < N; i++) if (i != idx_) ui::target(PX[i], PY[i], false);
        ui::target(PX[idx_], PY[idx_], true);
        /* Texto en las bandas entre filas de cruces: no tapa ninguna. */
        ui::textCentered(ui::BODY_BOLD, SCREEN_W / 2, 66, theme::TEXT, l1);
        ui::textCentered(ui::BODY, SCREEN_W / 2, 86, theme::TEXT_DIM, l2);
        char b[32];
        snprintf(b, sizeof(b), "Punto %d de %d", done() + 1, N);
        ui::textCentered(ui::BODY, SCREEN_W / 2, 164, theme::TEXT_DIM, b);
        ui::progress(SCREEN_W / 2 - 60, 174, 120, done(), N);
        if (attempt_ > 1 || recaptures_ > 0) {
            snprintf(b, sizeof(b), "intento %d", attempt_);
            ui::textCentered(ui::SMALL, SCREEN_W / 2, 190, theme::TEXT_DIM, b);
        }
    }

    void drawNoTouch() {
        display::gfx().fillScreen(theme::BG);
        ui::textCentered(ui::BODY_BOLD, SCREEN_W / 2, 100, theme::ERR, "No se detecta el tactil");
        ui::textCentered(ui::BODY, SCREEN_W / 2, 124, theme::TEXT_DIM, "Revise T_CS (GPIO15) y VCC");
    }

    void message(const char* title, uint16_t color, const char* l1, const char* l2, uint32_t ms) {
        display::gfx().fillScreen(theme::BG);
        ui::textCentered(ui::BODY_BOLD, SCREEN_W / 2, 104, color, title);
        hint1_ = l1; hint2_ = l2;
        ui::textCentered(ui::BODY, SCREEN_W / 2, 128, theme::TEXT_DIM, l1);
        ui::textCentered(ui::BODY, SCREEN_W / 2, 148, theme::TEXT_DIM, l2);
        msgUntil_ = millis() + ms;
    }

    void retryPoint(const char* l1, const char* l2) {
        LOG_I("CAL punto %d: repetir (%s %s) disp=%d,%d", idx_ + 1, l1, l2,
              sampler_.spreadX, sampler_.spreadY);
        drawAll(l1, l2);
        sampler_.start();
    }

    void onCaptured() {
        rx_[idx_] = sampler_.rawX; ry_[idx_] = sampler_.rawY; have_[idx_] = true;
        LOG_I("CAL punto %d pantalla=(%d,%d) crudo=(%d,%d) disp=(%d,%d) z=%d", idx_ + 1,
              PX[idx_], PY[idx_], sampler_.rawX, sampler_.rawY,
              sampler_.spreadX, sampler_.spreadY, sampler_.z);
        ui::clearTarget(PX[idx_], PY[idx_]);
        ui::target(PX[idx_], PY[idx_], false);
        int next = -1;
        for (int i = 0; i < N; i++) if (!have_[i]) { next = i; break; }
        if (next >= 0) {
            idx_ = next;
            drawAll("Toca el centro de cada cruz", "y manten el lapiz quieto");
            sampler_.start();
            return;
        }
        evaluate();
    }

    void evaluate() {
        touchcal::Model ma, mq, best;
        touchcal::Quality qa = {}, qq = {}, qb = {};
        bool okA = touchcal::evaluate(rx_, ry_, PX, PY, N, touchcal::AFFINE, ma, qa);
        bool okQ = touchcal::evaluate(rx_, ry_, PX, PY, N, touchcal::QUADRATIC, mq, qq);
        bool ok = touchcal::solveBest(rx_, ry_, PX, PY, N, best, qb) &&
                  touchcal::plausible(best, SCREEN_W, SCREEN_H);
        LOG_I("CAL afin: %s ajuste max %.2f medio %.2f | LOOCV max %.2f medio %.2f px",
              okA ? "ok" : "FALLA", qa.fitMax, qa.fitMean, qa.cvMax, qa.cvMean);
        LOG_I("CAL cuadratico: %s ajuste max %.2f medio %.2f | LOOCV max %.2f medio %.2f px",
              okQ ? "ok" : "FALLA", qq.fitMax, qq.fitMean, qq.cvMax, qq.cvMean);

        if (ok && qb.fitMax <= FIT_MAX && qb.cvMax <= CV_MAX) {
            s_report = { true, best.order, qb, okA ? qa.cvMean : -1.0f, okQ ? qq.cvMean : -1.0f };
            LOG_I("CAL ACEPTADA: modelo %s, LOOCV max %.2f px",
                  best.order == touchcal::QUADRATIC ? "cuadratico" : "afin", qb.cvMax);
            touch::setCalibration(best);
            ui::go(verifyScreen());
            return;
        }
        if (ok && recaptures_ < MAX_RECAPTURES && qb.cvWorst >= 0) {
            recaptures_++;
            idx_ = qb.cvWorst;
            have_[idx_] = false;
            LOG_I("CAL punto %d desviado %.1f px: se repite solo ese", idx_ + 1, qb.cvMax);
            message("Un punto salio desviado", theme::WARN,
                    "Repite la cruz resaltada", "con el lapiz quieto", 1800);
            return;
        }
        if (++attempt_ > MAX_ATTEMPTS) {
            LOG_W("CAL FALLIDA tras %d tandas: panel o lapiz sin precision suficiente", MAX_ATTEMPTS);
            message("Calibracion fallida", theme::ERR,
                    "Se mantiene la anterior.", "Revise el panel y repita.", 3500);
            failUntil_ = millis() + 3500;
            return;
        }
        resetRound();
        message("Repitiendo calibracion", theme::WARN, "Toca el centro de cada cruz",
                "y manten el lapiz quieto", 1800);
    }
};

CalibrateScreen s_cal;

} /* namespace */

ui::Screen* calibrateScreen() { return &s_cal; }

} /* namespace app */
