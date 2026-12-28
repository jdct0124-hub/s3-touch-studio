#include "icons.h"
#include "../hal/display.h"

namespace ui {

/* Arco de 2 px: dos cuartos de circunferencia concéntricos. */
static void arc2(Adafruit_ILI9341& g, int x, int y, int r, uint8_t quadrants, uint16_t c) {
    g.drawCircleHelper(x, y, r, quadrants, c);
    g.drawCircleHelper(x, y, r - 1, quadrants, c);
}

static void roundRect2(Adafruit_ILI9341& g, int x, int y, int w, int h, int r, uint16_t c) {
    g.drawRoundRect(x, y, w, h, r, c);
    g.drawRoundRect(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 1, c);
}

static void undoArrow(Adafruit_ILI9341& g, int cx, int cy, bool mirror, uint16_t c) {
    const int s = mirror ? -1 : 1;
    /* Arco superior (cuadrantes 1 y 2 de drawCircleHelper) y flecha en el
     * extremo izquierdo (derecho si es rehacer) apuntando hacia abajo. */
    arc2(g, cx + s, cy + 2, 7, 1 | 2, c);
    g.fillTriangle(cx - s * 10, cy, cx - s * 2, cy, cx - s * 6, cy + 6, c);
    g.fillRect(mirror ? cx - 9 : cx + 7, cy + 2, 2, 5, c);
}

void icon(Icon i, int cx, int cy, uint16_t fg, uint16_t bg) {
    Adafruit_ILI9341& g = display::gfx();
    switch (i) {
        case ICON_HOME:
            g.fillRoundRect(cx - 8, cy - 8, 7, 7, 2, fg);
            g.fillRoundRect(cx + 1, cy - 8, 7, 7, 2, fg);
            g.fillRoundRect(cx - 8, cy + 1, 7, 7, 2, fg);
            g.fillRoundRect(cx + 1, cy + 1, 7, 7, 2, fg);
            break;
        case ICON_PEN:
            /* Lápiz en diagonal: cuerpo, corte y punta. */
            g.fillTriangle(cx - 6, cy + 2, cx - 2, cy + 6, cx + 8, cy - 4, fg);
            g.fillTriangle(cx - 6, cy + 2, cx + 4, cy - 8, cx + 8, cy - 4, fg);
            g.drawLine(cx + 1, cy - 5, cx + 5, cy - 1, bg);
            g.fillTriangle(cx - 7, cy + 3, cx - 3, cy + 7, cx - 9, cy + 9, fg);
            break;
        case ICON_ERASER:
            /* Bloque inclinado: mitad delantera llena, trasera en contorno. */
            g.fillTriangle(cx - 9, cy + 1, cx - 4, cy - 4, cx + 3, cy + 3, fg);
            g.fillTriangle(cx - 9, cy + 1, cx + 3, cy + 3, cx - 2, cy + 8, fg);
            g.drawLine(cx - 4, cy - 4, cx + 1, cy - 9, fg);
            g.drawLine(cx + 1, cy - 9, cx + 8, cy - 2, fg);
            g.drawLine(cx + 8, cy - 2, cx + 3, cy + 3, fg);
            g.drawLine(cx - 3, cy - 4, cx + 1, cy - 8, fg);
            g.drawLine(cx + 1, cy - 8, cx + 7, cy - 2, fg);
            g.drawFastHLine(cx - 2, cy + 9, 11, fg);
            break;
        case ICON_UNDO:
            undoArrow(g, cx, cy, false, fg);
            break;
        case ICON_REDO:
            undoArrow(g, cx, cy, true, fg);
            break;
        case ICON_TRASH:
            g.fillRect(cx - 3, cy - 9, 6, 2, fg);
            g.fillRoundRect(cx - 8, cy - 7, 16, 3, 1, fg);
            roundRect2(g, cx - 6, cy - 3, 12, 12, 2, fg);
            g.drawFastVLine(cx - 2, cy, 6, fg);
            g.drawFastVLine(cx + 1, cy, 6, fg);
            break;
        case ICON_MOUSE:
            roundRect2(g, cx - 6, cy - 9, 12, 18, 6, fg);
            g.drawFastVLine(cx, cy - 8, 6, fg);
            g.drawFastHLine(cx - 5, cy - 2, 11, fg);
            break;
        case ICON_KEYBOARD:
            roundRect2(g, cx - 10, cy - 7, 20, 14, 3, fg);
            for (int k = 0; k < 4; k++) {
                g.fillRect(cx - 6 + k * 4, cy - 3, 2, 2, fg);
                g.fillRect(cx - 6 + k * 4, cy + 0, 2, 2, fg);
            }
            g.fillRect(cx - 4, cy + 3, 9, 2, fg);
            break;
        case ICON_TABLET:
            /* Tableta apaisada con un lápiz cruzado. */
            roundRect2(g, cx - 10, cy - 7, 18, 14, 3, fg);
            g.drawLine(cx - 2, cy + 3, cx + 9, cy - 8, fg);
            g.drawLine(cx - 1, cy + 3, cx + 10, cy - 8, fg);
            g.fillTriangle(cx - 4, cy + 5, cx - 1, cy + 4, cx - 3, cy + 2, fg);
            break;
        case ICON_TV:
            /* Tele: pantalla ancha sobre un pie. */
            roundRect2(g, cx - 10, cy - 8, 20, 13, 2, fg);
            g.fillRect(cx - 1, cy + 5, 2, 3, fg);
            g.fillRoundRect(cx - 6, cy + 7, 12, 2, 1, fg);
            break;
        case ICON_RCLICK:
            /* Ratón con el botón derecho relleno. */
            roundRect2(g, cx - 6, cy - 9, 12, 18, 6, fg);
            g.drawFastHLine(cx - 5, cy - 2, 11, fg);
            g.fillRect(cx + 1, cy - 7, 4, 5, fg);
            g.fillRect(cx + 1, cy - 8, 2, 1, fg);
            break;
        case ICON_LCLICK:
            roundRect2(g, cx - 6, cy - 9, 12, 18, 6, fg);
            g.drawFastHLine(cx - 5, cy - 2, 11, fg);
            g.fillRect(cx - 4, cy - 7, 4, 5, fg);
            g.fillRect(cx - 2, cy - 8, 2, 1, fg);
            break;
        case ICON_EYE:
            g.drawCircleHelper(cx, cy + 6, 11, 1 | 2, fg);
            g.drawCircleHelper(cx, cy - 6, 11, 4 | 8, fg);
            g.fillCircle(cx, cy, 4, fg);
            g.fillCircle(cx, cy, 1, bg);
            break;
        case ICON_POINTER:
            /* Flecha de cursor. */
            g.fillTriangle(cx - 6, cy - 9, cx - 6, cy + 6, cx + 5, cy + 2, fg);
            g.fillTriangle(cx - 2, cy + 2, cx + 1, cy + 1, cx + 4, cy + 9, fg);
            g.drawLine(cx - 1, cy + 2, cx + 3, cy + 9, fg);
            break;
        case ICON_SLIDERS:
            for (int k = 0; k < 3; k++) {
                int y = cy - 6 + k * 6;
                g.fillRect(cx - 9, y, 18, 2, fg);
                int kx = cx + (k == 1 ? -4 : 4);
                g.fillCircle(kx, y + 1, 3, fg);
                g.fillCircle(kx, y + 1, 1, bg);
            }
            break;
    }
}

} /* namespace ui */
