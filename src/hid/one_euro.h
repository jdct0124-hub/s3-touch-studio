/*
 * one_euro.h — Filtro "One Euro" (Casiez, Roussel y Vogel, CHI 2012).
 *
 * Paso bajo cuya frecuencia de corte sube con la velocidad:
 *   lento  → corte bajo  → se elimina el temblor del panel resistivo;
 *   rápido → corte alto  → casi sin retraso en el trazo.
 * Es el filtro de referencia para punteros; aquí trabaja en píxeles del
 * equipo (float) y se reinicia en cada apoyo del lápiz.
 */
#ifndef S3TS_ONE_EURO_H
#define S3TS_ONE_EURO_H

#include <math.h>
#include <stdint.h>

namespace hid {

class OneEuro {
public:
    float minCutoff = 2.0f;     /* Hz con el lápiz quieto           */
    float beta = 0.05f;         /* Hz extra por px/s de velocidad   */
    float dCutoff = 1.0f;       /* Hz del filtro de la velocidad    */

    void reset() { init_ = false; }

    float filter(float x, uint32_t ms) {
        if (!init_) { init_ = true; x_ = x; dx_ = 0; ms_ = ms; return x; }
        float dt = (ms - ms_) / 1000.0f;
        ms_ = ms;
        if (dt <= 0.0f) dt = 0.001f;
        float dx = (x - x_) / dt;
        dx_ += alpha(dCutoff, dt) * (dx - dx_);
        float cutoff = minCutoff + beta * fabsf(dx_);
        x_ += alpha(cutoff, dt) * (x - x_);
        return x_;
    }

private:
    bool     init_ = false;
    float    x_ = 0, dx_ = 0;
    uint32_t ms_ = 0;

    static float alpha(float cutoff, float dt) {
        float tau = 1.0f / (2.0f * 3.14159265f * cutoff);
        return 1.0f / (1.0f + tau / dt);
    }
};

} /* namespace hid */

#endif /* S3TS_ONE_EURO_H */
