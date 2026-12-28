/*
 * touch.h — Táctil resistivo XPT2046 (TouchManager).
 *
 * Base: Calculadora_S3/src/hal/touch.cpp (v22.64): transacción SPI propia a
 * 2 MHz por lectura, media recortada, presión comprobada antes y después de
 * convertir, y detección estricta (un bus al aire NO se toma por táctil).
 *
 * Cambios para una tableta de dibujo:
 *   - Eventos DOWN / MOVE / UP con marca de tiempo, en vez de solo "tap":
 *     un trazo necesita la trayectoria completa, no solo dónde se soltó.
 *   - 100 Hz (TOUCH_POLL_MS) en vez de 50 Hz.
 *   - PENIRQ (GPIO16) como filtro previo OPCIONAL y APRENDIDO: solo se usa
 *     para ahorrar SPI después de verlo bajar durante toques reales
 *     confirmados por presión. Si el cable de T_IRQ falla, nunca se activa
 *     y el táctil sigue funcionando exactamente como en la calculadora.
 *   - Calibración de 9 puntos con modelo afín o cuadrático (touchcal.h).
 */
#ifndef S3TS_TOUCH_H
#define S3TS_TOUCH_H

#include <stdint.h>
#include "touchcal.h"

namespace touch {

enum EventType : uint8_t { NONE = 0, DOWN, MOVE, UP };

struct Event {
    EventType type = NONE;
    int16_t   x = 0, y = 0;     /* píxeles de pantalla calibrados        */
    int16_t   rawX = 0, rawY = 0;
    uint16_t  z = 0;            /* presión (0 en UP)                     */
    uint32_t  ms = 0;           /* millis() de la muestra                */
};

/* Estadística de rendimiento, para diagnóstico y para el informe. */
struct Stats {
    uint32_t polls;             /* lecturas SPI hechas                   */
    uint32_t skippedByIrq;      /* lecturas ahorradas por PENIRQ         */
    uint32_t lastReadUs;        /* coste de la última lectura completa   */
    uint32_t maxReadUs;
    bool     irqTrusted;
};

bool begin();                   /* detecta el XPT2046 y carga calibración */
bool available();

/* Llamar desde el bucle de UI tantas veces como se quiera: internamente
 * respeta TOUCH_POLL_MS. Devuelve true y rellena 'e' si hay evento. */
bool poll(Event& e);

/* Lectura cruda con la presión comprobada antes y después (calibración). */
bool readRaw(int* rawX, int* rawY, int* z = nullptr);

/* Nivel actual de PENIRQ (true = LOW = apoyado), solo diagnóstico. */
bool irqActive();

const touchcal::Model& calibration();
bool  hasCalibration();         /* ¿del usuario o de fábrica?             */
const char* calibrationSource();/* "usuario", "importada calc", "fabrica" */
void  setCalibration(const touchcal::Model& m);
void  resetCalibration();

Stats stats();

} /* namespace touch */

#endif /* S3TS_TOUCH_H */
