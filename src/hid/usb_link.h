/*
 * usb_link.h — Transporte USB del HID: el USB NATIVO del ESP32-S3
 * (GPIO19/20, el segundo conector USB-C; el del CH343 sigue siendo la
 * consola y la carga del firmware).
 *
 * Dispositivo compuesto: USBHIDKeyboard (ID 1) + USBHIDAbsoluteMouse (ID 2)
 * del core + un ratón relativo propio (ID 3) para celulares y teles, que
 * ignoran el puntero absoluto (como por Bluetooth). Se envían los informes
 * ya armados por la fachada (hid.cpp), con USBHID::SendReport, que sí dice
 * si salieron.
 *
 * Requiere USBMode=default (TinyUSB) y CDCOnBoot=default (tools/build.ps1).
 * Llamar solo desde la tarea de UI.
 */
#ifndef S3TS_USB_LINK_H
#define S3TS_USB_LINK_H

#include <stdint.h>
#include "hid_report.h"

namespace hid {
namespace usb {

enum State : uint8_t { IDLE = 0, READY, SUSPENDED };

/* Tipo de interfaz, fijado al arrancar (NVS "usbitf"):
 *   ITF_PC  genérica: Windows y Android leen todo (teclado + punteros).
 *   ITF_TV  "teclado de arranque": las teles Samsung (Tizen) eligen UNA
 *           cosa según cómo se anuncia la interfaz; así toman el teclado
 *           (flechas, OK, texto). Comprobado 2026-11-03: con la genérica la
 *           Samsung solo movía el mouse; con la de teclado, solo escribía. */
enum Itf : uint8_t { ITF_PC = 0, ITF_TV = 1 };
Itf itf();
const char* itfName(Itf i);
void setItfAndRestart(Itf i);   /* lo guarda y reinicia: no vuelve */

void begin();
State state();
const char* stateName(State s);
bool ready();                   /* enumerado por la PC y no en reposo */
/* El anfitrión pidió el modo "de arranque" (teles, BIOS): solo funciona el
 * teclado; los informes de mouse no se envían. Windows y Android usan el
 * modo completo. */
bool bootProtocol();

bool sendMouse(const MouseReport& r);
bool sendMouseRel(const RelMouseReport& r);
bool sendKeys(const KbdReport& r);

/* "Modo celular" del USB: uno solo (no hay dirección con la que distinguir
 * a quién se conecta). NVS "usbrel"; por defecto absoluto (PC). */
bool pointerRelative();
void setPointerRelative(bool rel);

} /* namespace usb */
} /* namespace hid */

#endif /* S3TS_USB_LINK_H */
