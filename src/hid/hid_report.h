/*
 * hid_report.h — Informes HID comunes a USB y Bluetooth LE (lógica pura,
 * sin Arduino; probada en el self-test).
 *
 * Los dos transportes llevan los MISMOS bytes: el descriptor BLE se genera
 * con las mismas macros de TinyUSB que usa el core para el USB
 * (report_map.cpp), así que lo ya verificado en Windows por USB vale como
 * referencia para el Bluetooth.
 *   ID 1 teclado: modificadores, reservado, 6 teclas            (8 bytes)
 *   ID 2 puntero ABSOLUTO: botones, X, Y (0..32767), rueda, pan  (7 bytes)
 *   ID 3 puntero RELATIVO (solo Bluetooth): botones, dX, dY, rueda, pan
 *        (5 bytes). Android no mueve el cursor con un mouse absoluto; para
 *        el celular se convierten las posiciones en desplazamientos.
 */
#ifndef S3TS_HID_REPORT_H
#define S3TS_HID_REPORT_H

#include <stdint.h>

namespace hid {

static const uint8_t RID_KEYBOARD = 1, RID_MOUSE = 2;   /* = HID_REPORT_ID_* del core */
static const uint8_t RID_MOUSE_REL = 3;                  /* solo en el mapa BLE */
/* Ancho en cuentas relativas de todo el rango absoluto: el mismo 1920 del
 * cursor virtual del modo Mouse, así un píxel virtual = una cuenta. */
static const int32_t REL_SPAN = 1920;
static const int16_t ABS_MAX = 32767;

struct __attribute__((packed)) MouseReport {
    uint8_t buttons;
    int16_t x, y;
    int8_t  wheel, pan;
};

struct __attribute__((packed)) KbdReport {
    uint8_t mods;               /* bits de modificador HID (kb::MOD_*) */
    uint8_t reserved;
    uint8_t keys[6];
};

struct __attribute__((packed)) RelMouseReport {
    uint8_t buttons;
    int8_t  x, y, wheel, pan;
};

static_assert(sizeof(MouseReport) == 7, "informe de puntero: 7 bytes");
static_assert(sizeof(RelMouseReport) == 5, "informe de puntero relativo: 5 bytes");
static_assert(sizeof(KbdReport) == 8, "informe de teclado: 8 bytes");

/* Coordenada normalizada 0..1 (recortada) → 0..ABS_MAX. */
int16_t normToAbs(float n);

/* Código HID de una letra a..z / A..Z (posición QWERTY); 0 si no es letra. */
uint8_t letterKey(char c);

/* Pulsación completa de 'key' con 'mods', en el mismo orden que usaba el
 * USB con USBHIDKeyboard (press de cada modificador, tecla, releaseAll):
 * un informe por modificador añadido (Ctrl, Shift, Alt, AltGr), uno con la
 * tecla y uno de suelta. Devuelve cuántos informes escribió en 'out'. */
static const int MAX_KEY_SEQ = 6;
int keySequence(uint8_t mods, uint8_t key, KbdReport out[MAX_KEY_SEQ]);

/* Parte un desplazamiento en pasos de -127..127 (lo que cabe en un informe
 * relativo). Devuelve cuántos escribió; si no caben en 'max', el último
 * se queda corto (se pierde el resto: solo pasa con saltos enormes). */
int relSteps(int32_t delta, int8_t* out, int max);

} /* namespace hid */

#endif /* S3TS_HID_REPORT_H */
