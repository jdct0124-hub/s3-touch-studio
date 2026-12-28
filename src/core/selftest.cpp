#include "selftest.h"
#include <Arduino.h>
#include <math.h>
#include "log.h"
#include "../config.h"
#include "../hal/touchcal.h"

namespace selftest {

static Result s_r;

static void check(bool ok, const char* name) {
    if (ok) s_r.passed++;
    else { s_r.failed++; LOG_E("SELFTEST [FALLO] %s", name); }
}

/* Rejilla de calibración real (3x3, margen 20) y su inversa sintética:
 * dado un "panel" conocido, se generan los crudos que daría cada cruz. */
static const int N = 9;
static const int SX[N] = { 20, 160, 299, 299, 160, 20, 20, 160, 299 };
static const int SY[N] = { 20, 20, 20, 120, 120, 120, 219, 219, 219 };

/* Panel sintético: ejes intercambiados, Y invertida, girado 1 grado y con
 * una distorsión cuadrática opcional 'k' (cuentas en las esquinas). */
static void panel(int sx, int sy, float k, int* rx, int* ry) {
    float u = (sx - 160) / 160.0f, v = (sy - 120) / 120.0f;
    float a = 1.0f * (float)M_PI / 180.0f;
    float pu = u * cosf(a) - v * sinf(a), pv = u * sinf(a) + v * cosf(a);
    *ry = (int)lroundf(2048 + 1750 * pu + k * pu * pu);
    *rx = (int)lroundf(2048 - 1750 * pv + k * pu * pv);
}

/* Ruido determinista en [-amp, amp] (LCG): mismo resultado en cada arranque. */
static int noise(uint32_t& s, int amp) {
    s = s * 1664525u + 1013904223u;
    return (int)((s >> 16) % (2 * amp + 1)) - amp;
}

Result runTouchCal() {
    s_r = Result{0, 0};
    int rx[N], ry[N];
    touchcal::Model m;
    touchcal::Quality q;

    /* 1. Panel lineal exacto → afín perfecta, y se elige la afín. */
    for (int i = 0; i < N; i++) panel(SX[i], SY[i], 0, &rx[i], &ry[i]);
    bool ok = touchcal::solveBest(rx, ry, SX, SY, N, m, q);
    check(ok, "lineal: resuelve");
    check(ok && m.order == touchcal::AFFINE, "lineal: elige afin");
    check(ok && q.cvMax < 0.5f, "lineal: LOOCV < 0.5 px");
    check(ok && touchcal::plausible(m, SCREEN_W, SCREEN_H), "lineal: plausible");

    /* 2. Panel abombado (150 cuentas) → el cuadrático gana claramente. */
    for (int i = 0; i < N; i++) panel(SX[i], SY[i], 150, &rx[i], &ry[i]);
    touchcal::Model ma; touchcal::Quality qa;
    bool okA = touchcal::evaluate(rx, ry, SX, SY, N, touchcal::AFFINE, ma, qa);
    ok = touchcal::solveBest(rx, ry, SX, SY, N, m, q);
    check(ok && m.order == touchcal::QUADRATIC, "abombado: elige cuadratico");
    check(ok && okA && q.cvMean < qa.cvMean * 0.5f, "abombado: LOOCV < mitad del afin");
    check(ok && touchcal::plausible(m, SCREEN_W, SCREEN_H), "abombado: plausible");

    /* 3. Panel lineal con ruido de ±6 cuentas (~0,5 px): afín, LOOCV < 3 px. */
    uint32_t seed = 12345;
    for (int i = 0; i < N; i++) {
        panel(SX[i], SY[i], 0, &rx[i], &ry[i]);
        rx[i] += noise(seed, 6); ry[i] += noise(seed, 6);
    }
    ok = touchcal::solveBest(rx, ry, SX, SY, N, m, q);
    check(ok && q.cvMax < 3.0f, "ruido: LOOCV max < 3 px");

    /* 4. Un toque desviado 200 cuentas (~18 px): LOOCV lo SEÑALA. */
    for (int i = 0; i < N; i++) panel(SX[i], SY[i], 0, &rx[i], &ry[i]);
    rx[6] += 200;
    ok = touchcal::solveBest(rx, ry, SX, SY, N, m, q);
    check(ok && q.cvWorst == 6, "desviado: identifica el punto 7");
    check(ok && q.cvMax > 8.0f, "desviado: supera el umbral de 8 px");

    /* 5. Panel muerto (misma lectura siempre) → degenerado. */
    for (int i = 0; i < N; i++) { rx[i] = 2047; ry[i] = 2047; }
    check(!touchcal::solveBest(rx, ry, SX, SY, N, m, q), "muerto: rechazado");

    /* 6. fromAffine reproduce la afín clásica de la calculadora. */
    touchcal::Model fa = touchcal::fromAffine(0.0f, 0.0911f, -27.3f, -0.0683f, 0.0f, 259.5f);
    float fx, fy;
    touchcal::apply(fa, 1000, 3000, &fx, &fy);
    check(fabsf(fx - (0.0911f * 3000 - 27.3f)) < 0.01f &&
          fabsf(fy - (-0.0683f * 1000 + 259.5f)) < 0.01f, "fromAffine equivalente");
    check(touchcal::plausible(fa, SCREEN_W, SCREEN_H), "fromAffine plausible");

    /* 7. Coeficientes absurdos → no plausibles. */
    touchcal::Model bad = fa;
    bad.kx[1] = NAN;
    check(!touchcal::plausible(bad, SCREEN_W, SCREEN_H), "NaN rechazado");
    bad = fa; bad.kx[2] = 0; bad.ky[1] = 0;
    check(!touchcal::plausible(bad, SCREEN_W, SCREEN_H), "escala cero rechazada");

    LOG_I("SELFTEST touchcal: %d OK / %d fallos", s_r.passed, s_r.failed);
    return s_r;
}

Result runAll() {
    Result t = runTouchCal();
    Result d = runDraw();
    Result k = runKb();
    Result h = runHid();
    return Result{ t.passed + d.passed + k.passed + h.passed, t.failed + d.failed + k.failed + h.failed };
}

} /* namespace selftest */
