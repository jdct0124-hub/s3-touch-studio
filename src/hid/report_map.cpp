#include "report_map.h"
#include <USBHID.h>             /* trae class/hid/hid_device.h: TUD_HID_REPORT_DESC_* */
#include "hid_report.h"

static_assert(HID_REPORT_ID_KEYBOARD == hid::RID_KEYBOARD && HID_REPORT_ID_MOUSE == hid::RID_MOUSE,
              "los ID de informe deben coincidir con los del USB del core");
static_assert(sizeof(hid_abs_mouse_report_t) == sizeof(hid::MouseReport),
              "el puntero BLE debe tener el formato del absoluto USB");
static_assert(sizeof(hid_mouse_report_t) == sizeof(hid::RelMouseReport),
              "el puntero relativo BLE debe tener el formato del de TinyUSB");

namespace hid {

/* Teclado y puntero absoluto: byte a byte los mismos descriptores que
 * USBHIDKeyboard y USBHIDAbsoluteMouse registran en el USB. Más el ratón
 * relativo estándar de TinyUSB (ID 3) para el celular. */
const uint8_t REPORT_MAP[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(HID_REPORT_ID_KEYBOARD)),
    TUD_HID_REPORT_DESC_ABSMOUSE(HID_REPORT_ID(HID_REPORT_ID_MOUSE)),
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(hid::RID_MOUSE_REL)),
};
const size_t REPORT_MAP_LEN = sizeof(REPORT_MAP);

} /* namespace hid */
