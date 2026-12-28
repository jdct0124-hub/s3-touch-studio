#include "stable_sampler.h"
#include "../hal/touch.h"

namespace ui {

static void sortInts(int* v, int n) {
    for (int i = 1; i < n; i++) {
        int k = v[i], j = i - 1;
        while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
        v[j + 1] = k;
    }
}

/* Media de la mitad central de n valores ya ordenados. */
static int centralMean(const int* v, int n) {
    int lo = n / 4, hi = n - lo;
    long s = 0;
    for (int i = lo; i < hi; i++) s += v[i];
    return (int)((s + (hi - lo) / 2) / (hi - lo));
}

void StableSampler::start() {
    st_ = WAITING;
    n_ = 0;
    ups_ = 0;
    zSum_ = 0;
}

void StableSampler::finish() {
    int* x = xs_ + DISCARD;
    int* y = ys_ + DISCARD;
    sortInts(x, SAMPLES);
    sortInts(y, SAMPLES);
    /* Dispersión sin los dos extremos de cada lado: un pico suelto del ADC
     * no debe obligar a repetir. */
    spreadX = x[SAMPLES - 3] - x[2];
    spreadY = y[SAMPLES - 3] - y[2];
    rawX = centralMean(x, SAMPLES);
    rawY = centralMean(y, SAMPLES);
    z = (int)(zSum_ / (DISCARD + SAMPLES));
    result_ = (spreadX <= MAX_SPREAD && spreadY <= MAX_SPREAD) ? DONE_OK : DONE_MOVED;
}

StableSampler::State StableSampler::update(uint32_t now) {
    if (st_ >= DONE_OK) return st_;
    if (now - last_ < PERIOD_MS) return st_;
    last_ = now;

    int a, b, p;
    bool down = touch::readRaw(&a, &b, &p);
    switch (st_) {
        case WAITING:
            if (!down) break;
            st_ = SAMPLING;
            [[fallthrough]];              /* esta lectura ya cuenta como la primera */
        case SAMPLING:
            if (!down) { result_ = DONE_LIFTED; st_ = RELEASING; ups_ = 0; break; }
            xs_[n_] = a; ys_[n_] = b; zSum_ += p; n_++;
            if (n_ == DISCARD + SAMPLES) { finish(); st_ = RELEASING; ups_ = 0; }
            break;
        case RELEASING:
            /* Tres lecturas seguidas sin presión (~24 ms) = lápiz levantado:
             * así un rebote al soltar no inicia el punto siguiente. */
            ups_ = down ? 0 : ups_ + 1;
            if (ups_ >= 3) st_ = result_;
            break;
        default:
            break;
    }
    return st_;
}

} /* namespace ui */
