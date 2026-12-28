#include "touchcal.h"
#include <math.h>
#include <string.h>

namespace touchcal {

/* Centro y semiescala del ADC de 12 bits: u = (crudo - 2048) / 2048. */
static const double RAW_C = 2048.0;
static const double RAW_S = 2048.0;

int terms(uint8_t order) { return order == QUADRATIC ? 6 : 3; }

static void basis(int rx, int ry, int nt, double* b) {
    double u = (rx - RAW_C) / RAW_S, v = (ry - RAW_C) / RAW_S;
    b[0] = 1.0; b[1] = u; b[2] = v;
    if (nt > 3) { b[3] = u * u; b[4] = u * v; b[5] = v * v; }
}

/* Resuelve M·[cx cy] = [bx by] (nt×nt, dos lados derechos a la vez) por
 * eliminación gaussiana con pivoteo parcial. M se destruye. */
static bool solveNormal(double M[MAX_TERMS][MAX_TERMS], double* bx, double* by, int nt) {
    double escala = 0;
    for (int i = 0; i < nt; i++) escala = fmax(escala, fabs(M[i][i]));
    if (escala <= 0) return false;
    for (int c = 0; c < nt; c++) {
        int piv = c;
        for (int r = c + 1; r < nt; r++) if (fabs(M[r][c]) > fabs(M[piv][c])) piv = r;
        /* Pivote ~0 relativo a la diagonal = puntos alineados o repetidos
         * (lo que da un panel que no responde y repite siempre la lectura). */
        if (fabs(M[piv][c]) < 1e-9 * escala) return false;
        if (piv != c) {
            for (int k = 0; k < nt; k++) { double t = M[c][k]; M[c][k] = M[piv][k]; M[piv][k] = t; }
            double t = bx[c]; bx[c] = bx[piv]; bx[piv] = t;
            t = by[c]; by[c] = by[piv]; by[piv] = t;
        }
        for (int r = c + 1; r < nt; r++) {
            double f = M[r][c] / M[c][c];
            for (int k = c; k < nt; k++) M[r][k] -= f * M[c][k];
            bx[r] -= f * bx[c];
            by[r] -= f * by[c];
        }
    }
    for (int r = nt - 1; r >= 0; r--) {
        for (int k = r + 1; k < nt; k++) { bx[r] -= M[r][k] * bx[k]; by[r] -= M[r][k] * by[k]; }
        bx[r] /= M[r][r];
        by[r] /= M[r][r];
    }
    return true;
}

bool fit(const int* rx, const int* ry, const int* sx, const int* sy, int n,
         uint8_t order, Model& out, int skip) {
    const int nt = terms(order);
    if (n > MAX_POINTS || n - (skip >= 0 ? 1 : 0) < nt) return false;
    double M[MAX_TERMS][MAX_TERMS] = {};
    double bx[MAX_TERMS] = {}, by[MAX_TERMS] = {};
    for (int i = 0; i < n; i++) {
        if (i == skip) continue;
        double b[MAX_TERMS];
        basis(rx[i], ry[i], nt, b);
        for (int r = 0; r < nt; r++) {
            for (int c = 0; c < nt; c++) M[r][c] += b[r] * b[c];
            bx[r] += b[r] * sx[i];
            by[r] += b[r] * sy[i];
        }
    }
    if (!solveNormal(M, bx, by, nt)) return false;
    memset(&out, 0, sizeof(out));
    out.order = order;
    for (int k = 0; k < nt; k++) {
        out.kx[k] = (float)bx[k];
        out.ky[k] = (float)by[k];
        if (!isfinite(out.kx[k]) || !isfinite(out.ky[k])) return false;
    }
    return true;
}

void apply(const Model& m, int rx, int ry, float* sx, float* sy) {
    const int nt = terms(m.order);
    double b[MAX_TERMS];
    basis(rx, ry, nt, b);
    double x = 0, y = 0;
    for (int k = 0; k < nt; k++) { x += m.kx[k] * b[k]; y += m.ky[k] * b[k]; }
    *sx = (float)x;
    *sy = (float)y;
}

static float dist(const Model& m, int rx, int ry, int sx, int sy) {
    float px, py;
    apply(m, rx, ry, &px, &py);
    return hypotf(px - sx, py - sy);
}

bool evaluate(const int* rx, const int* ry, const int* sx, const int* sy, int n,
              uint8_t order, Model& out, Quality& q) {
    if (n < terms(order) + 2) return false;
    if (!fit(rx, ry, sx, sy, n, order, out)) return false;
    q = Quality{0, 0, 0, 0, -1};
    for (int i = 0; i < n; i++) {
        float e = dist(out, rx[i], ry[i], sx[i], sy[i]);
        q.fitMean += e;
        if (e > q.fitMax) q.fitMax = e;
        Model fuera;                  /* ajustado SIN el punto i */
        if (!fit(rx, ry, sx, sy, n, order, fuera, i)) return false;
        float cv = dist(fuera, rx[i], ry[i], sx[i], sy[i]);
        q.cvMean += cv;
        if (cv > q.cvMax) { q.cvMax = cv; q.cvWorst = i; }
    }
    q.fitMean /= n;
    q.cvMean  /= n;
    return true;
}

bool solveBest(const int* rx, const int* ry, const int* sx, const int* sy, int n,
               Model& out, Quality& q) {
    Model ma, mq;
    Quality qa, qq;
    bool okA = evaluate(rx, ry, sx, sy, n, AFFINE, ma, qa);
    bool okQ = evaluate(rx, ry, sx, sy, n, QUADRATIC, mq, qq);
    /* Se compara por error MEDIO de LOOCV: el máximo lo domina un único
     * toque malo, que estropea a los dos modelos por igual. */
    if (okQ && (!okA || qq.cvMean < 0.85f * qa.cvMean)) { out = mq; q = qq; return true; }
    if (okA) { out = ma; q = qa; return true; }
    return false;
}

bool plausible(const Model& m, int w, int h) {
    if (m.order != AFFINE && m.order != QUADRATIC) return false;
    const int nt = terms(m.order);
    for (int k = 0; k < nt; k++) if (!isfinite(m.kx[k]) || !isfinite(m.ky[k])) return false;
    /* Jacobiano analítico en u, v ∈ {-0.8, 0, 0.8}, convertido a píxeles por
     * cuenta cruda (÷ RAW_S). Escala aceptada como en la calculadora: el
     * panel debe ocupar entre 400 y 8192 cuentas en cada sentido. */
    const double area = (double)w * h;
    const double detMin = area / (8192.0 * 8192.0), detMax = area / (400.0 * 400.0);
    int signo = 0;
    for (int i = -1; i <= 1; i++) {
        for (int j = -1; j <= 1; j++) {
            double u = 0.8 * i, v = 0.8 * j;
            double xu = m.kx[1], xv = m.kx[2], yu = m.ky[1], yv = m.ky[2];
            if (nt > 3) {
                xu += 2 * m.kx[3] * u + m.kx[4] * v;  xv += m.kx[4] * u + 2 * m.kx[5] * v;
                yu += 2 * m.ky[3] * u + m.ky[4] * v;  yv += m.ky[4] * u + 2 * m.ky[5] * v;
            }
            double det = (xu * yv - xv * yu) / (RAW_S * RAW_S);
            if (fabs(det) < detMin || fabs(det) > detMax) return false;
            int s = det > 0 ? 1 : -1;
            if (signo == 0) signo = s;
            else if (s != signo) return false;
        }
    }
    return true;
}

Model fromAffine(float a, float b, float c, float d, float e, float f) {
    /* rx = RAW_S·u + RAW_C  ⇒  x = (a·RAW_C + b·RAW_C + c) + a·RAW_S·u + b·RAW_S·v */
    Model m;
    memset(&m, 0, sizeof(m));
    m.order = AFFINE;
    m.kx[0] = (float)(a * RAW_C + b * RAW_C + c);
    m.kx[1] = (float)(a * RAW_S);
    m.kx[2] = (float)(b * RAW_S);
    m.ky[0] = (float)(d * RAW_C + e * RAW_C + f);
    m.ky[1] = (float)(d * RAW_S);
    m.ky[2] = (float)(e * RAW_S);
    return m;
}

} /* namespace touchcal */
