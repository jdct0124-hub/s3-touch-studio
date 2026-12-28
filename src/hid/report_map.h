/*
 * report_map.h — Descriptor de informes HID (teclado ID 1 + puntero
 * absoluto ID 2) para el servicio HID sobre GATT del Bluetooth LE.
 * Archivo aparte porque las macros de TinyUSB y las cabeceras BLE del core
 * definen nombres que chocan si se incluyen en la misma unidad.
 */
#ifndef S3TS_REPORT_MAP_H
#define S3TS_REPORT_MAP_H

#include <stddef.h>
#include <stdint.h>

namespace hid {

extern const uint8_t REPORT_MAP[];
extern const size_t REPORT_MAP_LEN;

} /* namespace hid */

#endif /* S3TS_REPORT_MAP_H */
