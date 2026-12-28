/*
 * ble_hid_service.h — Servicio HID (0x1812) registrado directamente con la
 * API GATT de NimBLE, sin la librería BLE del core.
 *
 * Por qué: en el core esp32 3.3.11 (modo NimBLE), BLEService::addCharacteristic
 * NO registra una segunda característica con un UUID ya usado (solo
 * "reactiva" la primera). HID sobre GATT necesita una característica Report
 * (0x2A4D) POR CADA informe: con BLEHIDDevice solo existía la del teclado
 * (ID 1) y el puntero (ID 2) quedaba sin handle (0xFFFF). Windows creaba
 * el "Mouse compatible con HID" a partir del mapa de informes, pero nunca le
 * llegaba nada. Comprobado el 2026-11-03 (consola 'ble': attr 65535).
 *
 * Llamar a registerService() después de BLEDevice::createServer() (que
 * reinicia el GATT) y antes de BLEServer::start() (ble_gatts_start).
 */
#ifndef S3TS_BLE_HID_SERVICE_H
#define S3TS_BLE_HID_SERVICE_H

#include <stdint.h>

namespace hid {
namespace ble {

/* Handles de valor de las características Report; 0 hasta registrar. */
struct HidHandles { uint16_t kbdIn, kbdOut, mouseIn, mouseRelIn; };

int registerService();          /* código de NimBLE; 0 = bien */
const HidHandles& hidHandles();
uint8_t keyboardLeds();         /* último informe de LED escrito por la PC */

} /* namespace ble */
} /* namespace hid */

#endif /* S3TS_BLE_HID_SERVICE_H */
