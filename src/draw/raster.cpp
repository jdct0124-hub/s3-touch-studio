#include "raster.h"
#include <stdlib.h>

namespace draw {

void Rect::add(int ax0, int ay0, int ax1, int ay1) {
    if (ax0 < x0) x0 = (int16_t)ax0;
    if (ay0 < y0) y0 = (int16_t)ay0;
    if (ax1 > x1) x1 = (int16_t)ax1;
    if (ay1 > y1) y1 = (int16_t)ay1;
}

/* Disco de diámetro d como tramos horizontales, relativos al píxel central.
 * Filas y columnas ocupan [lo, hi] con lo = -(d-1)/2, hi = d/2: así un
 * grosor par también ocupa exactamente d píxeles. Un píxel entra si su
 * centro está dentro del círculo de radio d/2 centrado en (lo+hi)/2; en
 * enteros, multiplicando por 2: (2dx-(lo+hi))² + (2dy-(lo+hi))² <= d².     */
struct Disc { int8_t lo, hi; int8_t l[MAX_BRUSH], r[MAX_BRUSH]; };

static const Disc& discOf(int d) {
    static Disc table[MAX_BRUSH + 1];
    static bool ready[MAX_BRUSH + 1] = {};
    if (d < 1) d = 1;
    if (d > MAX_BRUSH) d = MAX_BRUSH;
    Disc& D = table[d];
    if (!ready[d]) {
        D.lo = (int8_t)(-((d - 1) / 2));
        D.hi = (int8_t)(d / 2);
        const int c2 = D.lo + D.hi;
        for (int dy = D.lo; dy <= D.hi; dy++) {
            int8_t l = D.hi, r = D.lo;       /* tramo vacío si no entra nada */
            int ey = 2 * dy - c2;
            for (int dx = D.lo; dx <= D.hi; dx++) {
                int ex = 2 * dx - c2;
                if (ex * ex + ey * ey <= d * d) {
                    if (dx < l) l = (int8_t)dx;
                    if (dx > r) r = (int8_t)dx;
                }
            }
            D.l[dy - D.lo] = l;
            D.r[dy - D.lo] = r;
        }
        ready[d] = true;
    }
    return D;
}

int discArea(int width) {
    const Disc& D = discOf(width);
    int n = 0;
    for (int i = 0; i <= D.hi - D.lo; i++) if (D.r[i] >= D.l[i]) n += D.r[i] - D.l[i] + 1;
    return n;
}

void fill(Surface& s, uint16_t color) {
    const int n = s.w * s.h;
    for (int i = 0; i < n; i++) s.px[i] = color;
}

static void stamp(Surface& s, const Disc& D, int x, int y, uint16_t color) {
    for (int dy = D.lo; dy <= D.hi; dy++) {
        int yy = y + dy;
        if (yy < 0 || yy >= s.h) continue;
        int xl = x + D.l[dy - D.lo], xr = x + D.r[dy - D.lo];
        if (xl < 0) xl = 0;
        if (xr >= s.w) xr = s.w - 1;
        uint16_t* row = s.px + yy * s.w;
        for (int xx = xl; xx <= xr; xx++) row[xx] = color;
    }
}

static void addBounds(const Surface& s, const Disc& D, int ax, int ay, int bx, int by, Rect* dirty) {
    if (!dirty) return;
    int x0 = (ax < bx ? ax : bx) + D.lo, x1 = (ax > bx ? ax : bx) + D.hi;
    int y0 = (ay < by ? ay : by) + D.lo, y1 = (ay > by ? ay : by) + D.hi;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= s.w) x1 = s.w - 1;
    if (y1 >= s.h) y1 = s.h - 1;
    if (x1 >= x0 && y1 >= y0) dirty->add(x0, y0, x1, y1);
}

void dot(Surface& s, int x, int y, int width, uint16_t color, Rect* dirty) {
    const Disc& D = discOf(width);
    stamp(s, D, x, y, color);
    addBounds(s, D, x, y, x, y, dirty);
}

void segment(Surface& s, int x0, int y0, int x1, int y1, int width,
             uint16_t color, Rect* dirty) {
    const Disc& D = discOf(width);
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, x = x0, y = y0;
    while (x != x1 || y != y1) {
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
        stamp(s, D, x, y, color);
    }
    addBounds(s, D, x0, y0, x1, y1, dirty);
}

} /* namespace draw */
