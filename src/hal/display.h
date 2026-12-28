/*
 * display.h — DisplayManager: ILI9341 320x240 sobre Adafruit_ILI9341.
 *
 * Misma librería, pines, frecuencia (40 MHz, la de Adafruit para ESP32) y
 * rotación que Calculadora_S3, que es lo que está probado en esta placa.
 * No se reutiliza su display.cpp: su MirrorTFT está atado a la superposición
 * del teclado de la calculadora.
 *
 * Toda llamada de dibujo ocurre en la tarea de UI, que es la única dueña del
 * bus SPI (la TFT y el XPT2046 lo comparten): no hace falta mutex.
 */
#ifndef S3TS_DISPLAY_H
#define S3TS_DISPLAY_H

#include <Adafruit_ILI9341.h>

namespace display {

struct Diag {
    uint8_t powerMode, madctl, pixFmt, selfDiag;   /* registros leídos por MISO */
    uint32_t fillScreenUs;                        /* coste medido de un borrado */
};

void begin();
Adafruit_ILI9341& gfx();
Diag diag();

} /* namespace display */

#endif /* S3TS_DISPLAY_H */
