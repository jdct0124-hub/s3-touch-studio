/*
 * hid.h — El equipo como puntero y teclado de la PC, por USB o Bluetooth.
 *
 * Fachada única para las pantallas: arman QUÉ enviar (posición, botones,
 * teclas) y esta capa decide POR DÓNDE (usb_link / ble_link), con los
 * mismos informes en los dos (hid_report.h).
 *   - puntero ABSOLUTO: cada punto del área táctil es un punto fijo del
 *     monitor, como una tableta gráfica; el modo Mouse lo usa con un
 *     cursor virtual (el relativo sufriría la aceleración de Windows).
 *   - teclado: distribución LA/ES/US (kb_layouts) y atajos Ctrl+Z / Ctrl+Y.
 *
 * Ruta (se guarda en la NVS, clave "hidrt"):
 *   AUTO  USB si la PC lo ha enumerado; si no, Bluetooth si está listo.
 *   USB   solo el cable; el Bluetooth no se anuncia.
 *   BLE   solo Bluetooth, aunque el cable esté puesto.
 * "Modo celular" (por USB: uno; por Bluetooth: por dispositivo): el puntero
 * sale como desplazamientos relativos (Android y las teles ignoran el
 * absoluto). Windows va en "modo PC" (absoluto).
 * Si el enlace cambia a mitad de un trazo, el estado de botones se da por
 * suelto: la PC nueva nunca recibe un "botón pulsado" que no vio empezar.
 *
 * Llamar solo desde la tarea de UI.
 */
#ifndef S3TS_HID_H
#define S3TS_HID_H

#include <stdint.h>
#include "kb_layouts.h"

namespace hid {

enum Route : uint8_t { ROUTE_AUTO = 0, ROUTE_USB, ROUTE_BLE, ROUTE_COUNT };
enum Link : uint8_t { LINK_NONE = 0, LINK_USB, LINK_BLE };

static const uint8_t BTN_LEFT = 0x01, BTN_RIGHT = 0x02;
static const uint8_t MOD_CTRL = kb::MOD_CTRL, MOD_SHIFT = kb::MOD_SHIFT;

void begin();                   /* USB siempre; BLE si la ruta no es USB */
void tick(uint32_t now);        /* en cada vuelta del loop */

Route route();
void setRoute(Route r);         /* la guarda y arranca/para el BLE */
const char* routeName(Route r);

Link link();                    /* por dónde saldría un informe ahora */
bool ready();                   /* link() != LINK_NONE */
/* Texto corto del estado ("USB", "Bluetooth", "Sin PC"...) y un código
 * que cambia cuando cambia algo visible (para repintar cabeceras). */
const char* statusName();
uint8_t statusCode();

/* Posición normalizada 0..1 sobre el monitor (se envía solo si cambia). */
void pointerTo(float nx, float ny);
/* Modo celular: el puntero es relativo, así que la posición solo cuenta
 * como referencia. rebasePointer() la cambia SIN mover nada (para que un
 * cursor virtual no choque con bordes que el celular no tiene). */
bool pointerIsRelative();
void rebasePointer(float nx, float ny);
/* Cambia el modo del enlace en uso; false si no hay enlace. */
bool setPointerRelative(bool rel);
void buttons(uint8_t b);        /* estado completo de botones */
void click(uint8_t b);          /* pulsa y suelta en la posición actual */
void wheel(int8_t w);           /* rueda vertical en la posición actual */
bool shortcut(uint8_t mods, char letter);   /* p. ej. (MOD_CTRL, 'z') */

/* Teclado. 'mods' extra (kb::MOD_CTRL / MOD_ALT) se suman a los que pida
 * la distribución. false si el carácter no existe en la distribución o
 * no hay enlace. */
void setLayout(kb::Layout l);
kb::Layout layout();
bool typeChar(char c, uint8_t mods = 0);
bool typeSpecial(kb::Special s, uint8_t mods = 0);
bool tapKey(uint8_t hidKey, uint8_t mods = 0);
/* Tecla MANTENIDA (cruceta del modo Tele): mientras está pulsada la tele o
 * la PC repiten solas, como con un teclado real. keyUp() la suelta. */
bool keyDown(uint8_t hidKey, uint8_t mods = 0);
void keyUp();

struct Stats { uint32_t reports, failed, linkChanges; };
Stats stats();

} /* namespace hid */

#endif /* S3TS_HID_H */
