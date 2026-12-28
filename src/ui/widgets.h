/*
 * widgets.h — Componentes de interfaz comunes de la pantalla del equipo.
 *
 * Tipografía: FreeSans (Adafruit GFX) para títulos y botones; la fuente
 * 5x7 de serie solo para lecturas numéricas pequeñas. Solo ASCII: las
 * fuentes GFX no traen acentos (se escribe "Calibracion", no "Calibración").
 */
#ifndef S3TS_WIDGETS_H
#define S3TS_WIDGETS_H

#include <stdint.h>

namespace ui {

enum Font : uint8_t { SMALL = 0, BODY, BODY_BOLD, TITLE, DISPLAY_XL };
enum Style : uint8_t { PRIMARY = 0, SECONDARY, DANGER };

struct Button {
    int16_t x, y, w, h;
    const char* label;
    Style style;
    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

void setFont(Font f);
int  textWidth(Font f, const char* s);
/* Texto con la línea BASE en 'baseline' (convención de las fuentes GFX). */
void text(Font f, int x, int baseline, uint16_t color, const char* s);
void textCentered(Font f, int cx, int baseline, uint16_t color, const char* s);
void textf(Font f, int x, int baseline, uint16_t color, const char* fmt, ...);

/* Barra superior: título a la izquierda, estado opcional a la derecha. */
void header(const char* title, const char* status = nullptr, uint16_t statusColor = 0);
void drawButton(const Button& b, bool pressed = false);
/* Marca de calibración: cruz con anillo; 'activa' la dibuja en acento. */
void target(int x, int y, bool activa);
void clearTarget(int x, int y);
/* Barra de progreso fina (0..total). */
void progress(int x, int y, int w, int done, int total);

} /* namespace ui */

#endif /* S3TS_WIDGETS_H */
