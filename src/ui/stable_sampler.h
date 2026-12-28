/*
 * stable_sampler.h — Captura de UN punto con el lápiz quieto, sin bloquear.
 *
 * Procedimiento de la calculadora (app_settings.cpp v22.64), pasado a
 * máquina de estados: se descartan las primeras lecturas (el lápiz aún se
 * asienta), se toman 24, se ordenan y se exige que la dispersión central
 * quepa en 40 cuentas (~3,5 px). Si el lápiz se movió o se levantó antes
 * de tiempo, el resultado lo dice y quien llama repite el punto.
 */
#ifndef S3TS_STABLE_SAMPLER_H
#define S3TS_STABLE_SAMPLER_H

#include <stdint.h>

namespace ui {

class StableSampler {
public:
    enum State : uint8_t { WAITING, SAMPLING, RELEASING, DONE_OK, DONE_MOVED, DONE_LIFTED };

    static const int DISCARD   = 4;    /* lecturas del aterrizaje           */
    static const int SAMPLES   = 24;   /* lecturas promediadas              */
    static const int MAX_SPREAD = 40;  /* cuentas: más = el lápiz se movió  */
    static const uint32_t PERIOD_MS = 8;

    void  start();
    State update(uint32_t now);        /* llamar en cada tick */
    State state() const { return st_; }

    int rawX = 0, rawY = 0;            /* resultado (DONE_OK)               */
    int spreadX = 0, spreadY = 0;      /* dispersión medida, para el log    */
    int z = 0;                         /* presión media                     */

private:
    State    st_ = WAITING;
    State    result_ = DONE_OK;
    uint32_t last_ = 0;
    int      n_ = 0, ups_ = 0;
    long     zSum_ = 0;
    int      xs_[DISCARD + SAMPLES];
    int      ys_[DISCARD + SAMPLES];
    void finish();
};

} /* namespace ui */

#endif /* S3TS_STABLE_SAMPLER_H */
