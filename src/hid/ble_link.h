/*
 * ble_link.h — Transporte Bluetooth LE del HID (HID sobre GATT, "HOGP").
 *
 * El ESP32-S3 solo tiene Bluetooth LE (no clásico). Pila NimBLE del core
 * esp32 3.3.11 (BLEHIDDevice), con los vínculos guardados en la NVS
 * (CONFIG_BT_NIMBLE_NVS_PERSIST): la PC emparejada se reconecta sola.
 *
 * Seguridad: es un TECLADO, así que nada sale hacia una PC sin un enlace
 * cifrado Y autenticado (MITM). El equipo tiene pantalla y botones
 * (capacidad "pantalla + sí/no", Secure Connections + vínculo):
 *   - comparación numérica (Android, iPhone, Windows con SC): el equipo y
 *     el otro muestran el mismo número y se confirma Sí en los dos;
 *   - emparejamiento antiguo: el equipo muestra un código que se escribe.
 * Un enlace "Just Works" (sin código) se rechaza y se borra.
 * (Hasta la primera prueba de F6 era "solo pantalla": Android no podía.)
 *
 * Hilos: las llamadas de la pila llegan en la tarea de NimBLE y solo
 * anotan estado (volátiles); todo lo demás va en la tarea de UI.
 * Los informes se notifican con ble_gatts_notify_custom (seguro entre
 * tareas y con código de error), no con BLECharacteristic::notify().
 */
#ifndef S3TS_BLE_LINK_H
#define S3TS_BLE_LINK_H

#include <stddef.h>
#include <stdint.h>
#include "hid_report.h"

namespace hid {
namespace ble {

enum State : uint8_t {
    OFF = 0,        /* pila sin arrancar o detenida (modo Solo USB)      */
    ADVERTISING,    /* visible, esperando a la PC                         */
    CONNECTED,      /* conectada, aún sin cifrar / sin suscribirse        */
    PAIRING,        /* hay un código en pantalla esperando a la PC        */
    READY,          /* cifrado + autenticado + informes suscritos         */
};

/* Resultado del último emparejamiento con código (para la pantalla). */
enum PairResult : uint8_t { PAIR_NONE = 0, PAIR_OK, PAIR_FAILED };

bool begin();                   /* arranca la pila y anuncia; idempotente  */
void stop();                    /* desconecta y deja de anunciar           */
void tick(uint32_t now);        /* tarea de UI: reanuncia tras desconexión */

State state();
const char* stateName(State s);
bool ready();
bool started();                 /* la pila está arrancada                  */

uint32_t passkey();             /* válido en PAIRING: código o número a comparar */
bool pairNeedsConfirm();        /* comparación numérica esperando Sí/No    */
void confirmPairing(bool accept);
PairResult takePairResult();    /* lo lee y lo borra                       */
void cancelPairing();           /* corta la conexión que está emparejando  */

/* critical = botón o tecla: se reintenta si la pila no tiene búferes
 * libres (un clic perdido dejaría el botón pulsado en la PC). */
bool sendMouse(const MouseReport& r, bool critical);
bool sendMouseRel(const RelMouseReport& r, bool critical);
bool sendKeys(const KbdReport& r);

/* Puntero relativo para el dispositivo conectado ("modo celular"):
 * Android no mueve el cursor con un mouse absoluto. Se recuerda por
 * dirección Bluetooth en la NVS; por defecto, absoluto (PC). */
bool pointerRelative();
bool setPointerRelative(bool rel);  /* false si no hay nada conectado */

const char* deviceName();       /* "S3 Touch XXXX", como el punto de acceso */
int  bondCount();               /* PCs emparejadas (caché de 2 s); -1 sin pila */
bool forgetAll();               /* borra los vínculos y desconecta         */
void peer(char* out, size_t n); /* dirección de la PC conectada o ""       */

struct Stats {
    uint32_t connects, pairOk, pairFail, rejected, notifyFail, retries;
    uint32_t repeatPair, subEvents;                 /* diagnóstico F6 */
};
Stats stats();

/* Estado fino del enlace actual (consola 'ble'). */
struct LinkDiag { bool secure, subKbd, subMouse, subRel, relMode; uint16_t hKbd, hMouse, hRel; };
LinkDiag linkDiag();

} /* namespace ble */
} /* namespace hid */

#endif /* S3TS_BLE_LINK_H */
