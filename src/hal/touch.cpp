#include "touch.h"
#include <Arduino.h>
#include <SPI.h>
#include <Preferences.h>
#include <string.h>
#include "../config.h"
#include "../core/log.h"

namespace touch {

/* Comandos del XPT2046 (12 bits, diferencial, PD=00: PENIRQ activo entre
 * conversiones). Mismos valores que la calculadora. */
static const uint8_t CMD_X  = 0xD0;
static const uint8_t CMD_Y  = 0x90;
static const uint8_t CMD_Z1 = 0xB0;
static const uint8_t CMD_Z2 = 0xC0;

static bool  s_ok = false;
static touchcal::Model s_cal;
static const char* s_calSrc = "fabrica";
static Stats s_stats = {};

/* Aprendizaje de PENIRQ: veces que estaba LOW con presión real confirmada,
 * y veces que estaba HIGH aun habiendo presión (cable roto o sin pull-up). */
static uint16_t s_irqSi = 0, s_irqNo = 0;

static const char* KEY_CAL = "tcal";
static const uint8_t CAL_MAGIC = 0x54, CAL_VER = 1;
struct Stored { uint8_t magic, ver; touchcal::Model m; };

/* Calibración de fábrica = la de la calculadora (módulo rojo 2.8", rotación
 * 1, ejes intercambiados y Y invertida), expresada como afín:
 *   x = 0.0911·ry − 27.3      y = −0.0683·rx + 259.5                       */
static touchcal::Model defaultCal() {
    const float kx = (SCREEN_W - 1) / 3500.0f, ky = (SCREEN_H - 1) / 3500.0f;
    return touchcal::fromAffine(0, kx, -300 * kx, -ky, 0, (SCREEN_H - 1) + 300 * ky);
}

/* ── SPI ── El XPT2046 admite ~2 MHz y la TFT va a 40: cada lectura abre y
 * cierra su propia transacción para no corromper ninguna de las dos. */
static uint16_t xfer(uint8_t cmd) {
    SPI.beginTransaction(SPISettings(TOUCH_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_TOUCH_CS, LOW);
    SPI.transfer(cmd);
    uint8_t hi = SPI.transfer(0x00);
    uint8_t lo = SPI.transfer(0x00);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    SPI.endTransaction();
    return (uint16_t)(((hi << 8) | lo) >> 3);
}

/* Media recortada de TOUCH_SAMPLES lecturas; la primera tras cambiar de eje
 * se descarta (tiempo de asentamiento del panel, datasheet del XPT2046). */
static uint16_t filteredOf(uint8_t cmd) {
    static_assert(TOUCH_SAMPLES >= 4, "hacen falta al menos 4 muestras");
    uint16_t v[TOUCH_SAMPLES];
    (void)xfer(cmd);
    for (int i = 0; i < TOUCH_SAMPLES; i++) v[i] = xfer(cmd);
    for (int i = 1; i < TOUCH_SAMPLES; i++) {
        uint16_t k = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
        v[j + 1] = k;
    }
    const int lo = TOUCH_SAMPLES / 4, hi = TOUCH_SAMPLES - lo;
    uint32_t suma = 0;
    for (int i = lo; i < hi; i++) suma += v[i];
    return (uint16_t)((suma + (hi - lo) / 2) / (hi - lo));
}

static int pressure() {
    int z1 = xfer(CMD_Z1);
    int z2 = xfer(CMD_Z2);
    return z1 + 4095 - z2;
}

bool irqActive() { return digitalRead(PIN_TOUCH_IRQ) == LOW; }

bool readRaw(int* rawX, int* rawY, int* z) {
    if (!s_ok) return false;
    uint32_t t0 = micros();
    int p = pressure();
    if (p < TOUCH_MIN_Z) return false;
    int x = filteredOf(CMD_X);
    int y = filteredOf(CMD_Y);
    /* Segunda comprobación: si el lápiz se levantó a mitad de la conversión,
     * la lectura ya no es la del punto (calc v22.64). */
    int p2 = pressure();
    if (p2 < TOUCH_MIN_Z) return false;
    uint32_t us = micros() - t0;
    s_stats.lastReadUs = us;
    if (us > s_stats.maxReadUs) s_stats.maxReadUs = us;
    if (rawX) *rawX = x;
    if (rawY) *rawY = y;
    if (z) *z = (p + p2) / 2;
    return true;
}

/* ── Persistencia ── */
static void loadCal() {
    s_cal = defaultCal();
    s_calSrc = "fabrica";
    Preferences p;
    if (p.begin(NVS_NAMESPACE, true)) {
        Stored st;
        if (p.isKey(KEY_CAL) && p.getBytesLength(KEY_CAL) == sizeof(st) &&
            p.getBytes(KEY_CAL, &st, sizeof(st)) == sizeof(st) &&
            st.magic == CAL_MAGIC && st.ver == CAL_VER &&
            touchcal::plausible(st.m, SCREEN_W, SCREEN_H)) {
            s_cal = st.m;
            s_calSrc = "usuario";
        }
        p.end();
        if (s_calSrc[0] == 'u') return;
    }
    /* Sin calibración propia: se aprovecha la de la calculadora si existe
     * (mismo panel, misma rotación). Solo lectura: no se toca su NVS. */
    if (p.begin("calc", true)) {
        float k[6];
        if (p.isKey("tcaff") && p.getBytesLength("tcaff") == sizeof(k) &&
            p.getBytes("tcaff", k, sizeof(k)) == sizeof(k)) {
            touchcal::Model m = touchcal::fromAffine(k[0], k[1], k[2], k[3], k[4], k[5]);
            if (touchcal::plausible(m, SCREEN_W, SCREEN_H)) { s_cal = m; s_calSrc = "importada calc"; }
        }
        p.end();
    }
}

/* Detección ESTRICTA por repetibilidad (calc v21.5): un XPT2046 en reposo
 * da lecturas parecidas entre sí; un MISO al aire, dispersas. */
static bool probe(uint16_t* plo, uint16_t* phi) {
    uint16_t lo = 0xFFFF, hi = 0;
    for (int i = 0; i < 8; i++) {
        uint16_t a = xfer(CMD_X), b = xfer(CMD_Y);
        uint16_t v = (uint16_t)((a + b) / 2);
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        delay(1);
    }
    bool saturado = (lo == 0 && hi == 0) || (lo >= 4090);
    bool estable  = (hi - lo) < 400;
    *plo = lo;
    *phi = hi;
    return !saturado && estable;
}

bool begin() {
    pinMode(PIN_TOUCH_CS, OUTPUT);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    pinMode(PIN_TOUCH_IRQ, INPUT_PULLUP);
    delay(2);
    uint16_t lo, hi;
    s_ok = probe(&lo, &hi);
    loadCal();
    if (s_ok) LOG_I("Tactil XPT2046 detectado (reposo %u..%u), calibracion: %s", lo, hi, s_calSrc);
    else      LOG_W("Sin tactil (reposo %u..%u): revise T_CS=GPIO%d y alimentacion",
                    lo, hi, PIN_TOUCH_CS);
    return s_ok;
}

bool available() { return s_ok; }

static void mapToScreen(int rx, int ry, int16_t* sx, int16_t* sy) {
    float fx, fy;
    touchcal::apply(s_cal, rx, ry, &fx, &fy);
    int px = (int)lroundf(fx), py = (int)lroundf(fy);
    *sx = (int16_t)(px < 0 ? 0 : (px > SCREEN_W - 1 ? SCREEN_W - 1 : px));
    *sy = (int16_t)(py < 0 ? 0 : (py > SCREEN_H - 1 ? SCREEN_H - 1 : py));
}

/* Tubería de UNA muestra de retraso: cada muestra se retiene hasta que llega
 * la siguiente. Al levantar, la retenida (tomada mientras el lápiz ya se
 * separaba, calc v22.64) se descarta. Cuesta 10 ms de latencia y quita el
 * "rabito" que dejaba el final de cada trazo. */
static bool  s_down = false;
static bool  s_pend = false;
static Event s_pendEv;
static Event s_lastEmit;
static int   s_nDown = 0;

/* Un dedo o el lápiz apoyados durante el arranque dan lecturas dispersas y
 * la detección falla (visto 2026-11-03: reposo 2047..4095): sin esto, la
 * pantalla quedaba sin táctil hasta el siguiente reinicio. Se reintenta. */
static const uint32_t REPROBE_MS = 2000;

bool poll(Event& e) {
    uint32_t now = millis();
    if (!s_ok) {
        static uint32_t lastProbe = 0;
        if (now - lastProbe < REPROBE_MS) return false;
        lastProbe = now;
        uint16_t lo, hi;
        if (!probe(&lo, &hi)) return false;
        s_ok = true;
        LOG_I("Tactil XPT2046 detectado al reintentar (reposo %u..%u)", lo, hi);
        return false;
    }
    static uint32_t last = 0;
    if (now - last < TOUCH_POLL_MS) return false;
    last = now;

    bool irqLow = irqActive();
    if (s_stats.irqTrusted && !s_down && !irqLow) { s_stats.skippedByIrq++; return false; }

    s_stats.polls++;
    int rx, ry, z;
    bool down = readRaw(&rx, &ry, &z);
    if (down) {
        if (irqLow) { if (s_irqSi < 1000) s_irqSi++; } else s_irqNo++;
        bool fiable = s_irqSi >= 5 && s_irqNo == 0;
        if (fiable != s_stats.irqTrusted) {
            s_stats.irqTrusted = fiable;
            LOG_I("PENIRQ (GPIO%d) %s", PIN_TOUCH_IRQ, fiable ? "fiable: se usa para ahorrar SPI"
                                                               : "NO fiable: solo presion por SPI");
        }
        Event s;
        mapToScreen(rx, ry, &s.x, &s.y);
        s.rawX = (int16_t)rx; s.rawY = (int16_t)ry; s.z = (uint16_t)z; s.ms = now;
        if (!s_down) {                      /* aterrizaje */
            s_down = true; s_nDown = 1; s_pend = false;
            s.type = DOWN;
            e = s_lastEmit = s;
            return true;
        }
        s_nDown++;
        bool emitir = s_pend && (s_pendEv.x != s_lastEmit.x || s_pendEv.y != s_lastEmit.y);
        if (emitir) { e = s_pendEv; e.type = MOVE; s_lastEmit = e; }
        s_pendEv = s;
        s_pend = true;
        return emitir;
    }
    if (s_down) {                           /* despegue */
        s_down = false;
        e = s_lastEmit;
        if (s_pend && s_nDown < 3) { e.x = s_pendEv.x; e.y = s_pendEv.y; }
        s_pend = false;
        e.type = UP; e.z = 0; e.ms = now;
        return true;
    }
    return false;
}

const touchcal::Model& calibration() { return s_cal; }
bool hasCalibration() { return s_calSrc[0] != 'f'; }
const char* calibrationSource() { return s_calSrc; }

void setCalibration(const touchcal::Model& m) {
    s_cal = m;
    s_calSrc = "usuario";
    Preferences p;
    if (!p.begin(NVS_NAMESPACE, false)) { LOG_E("NVS: no se pudo guardar la calibracion"); return; }
    Stored st = { CAL_MAGIC, CAL_VER, m };
    size_t n = p.putBytes(KEY_CAL, &st, sizeof(st));
    p.end();
    if (n != sizeof(st)) LOG_E("NVS: calibracion escrita a medias (%u B)", (unsigned)n);
    else LOG_I("Calibracion guardada (%s)", m.order == touchcal::QUADRATIC ? "cuadratica" : "afin");
}

void resetCalibration() {
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { if (p.isKey(KEY_CAL)) p.remove(KEY_CAL); p.end(); }
    loadCal();
}

Stats stats() { return s_stats; }

} /* namespace touch */
