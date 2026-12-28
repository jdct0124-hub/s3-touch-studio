#include "usb_link.h"
#include <Arduino.h>
#include <USB.h>
#include <USBHIDMouse.h>
#include <USBHIDKeyboard.h>
#include <Preferences.h>
#include <string.h>
#include "../config.h"
#include "../core/log.h"

namespace hid {
namespace usb {

/* Se crean en begin(), no como estáticos: el PRIMER USBHID que se construye
 * fija el protocolo de la interfaz (genérica o "teclado de arranque") y ese
 * tipo se lee de la NVS. El core admite UNA sola interfaz HID
 * (CFG_TUD_HID = 1): el teclado no puede ir en una interfaz aparte.
 * Teclado y mouse del core solo registran su descriptor: los informes se
 * envían por s_hid con los bytes que arma la fachada. Objetos de por vida. */
static USBHID*              s_hid = nullptr;
static USBHIDAbsoluteMouse* s_mouse = nullptr;
static USBHIDKeyboard*      s_kbd = nullptr;
static volatile State       s_state = IDLE;
static bool                 s_rel = false;
static Itf                  s_itf = ITF_PC;

/* Ratón relativo (ID 3). No se usa USBHIDRelativeMouse del core: comparte
 * el ID 2 y un "ya inicializado" estático con el absoluto. */
static const uint8_t REL_DESC[] = { TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(RID_MOUSE_REL)) };

class RelMouse : public USBHIDDevice {
public:
    uint16_t _onGetDescriptor(uint8_t* dst) override {
        memcpy(dst, REL_DESC, sizeof(REL_DESC));
        return sizeof(REL_DESC);
    }
};
static RelMouse s_relMouse;

/* Llega en la tarea de eventos del sistema: solo se anota el estado. */
static void onUsbEvent(void*, esp_event_base_t base, int32_t id, void*) {
    if (base != ARDUINO_USB_EVENTS) return;
    switch (id) {
        case ARDUINO_USB_STARTED_EVENT: s_state = READY; break;
        case ARDUINO_USB_STOPPED_EVENT: s_state = IDLE; break;
        case ARDUINO_USB_SUSPEND_EVENT: s_state = SUSPENDED; break;
        case ARDUINO_USB_RESUME_EVENT:  s_state = READY; break;
        default: break;
    }
}

void begin() {
    Preferences p;
    if (p.begin(NVS_NAMESPACE, true)) {
        s_rel = p.getUChar("usbrel", 0) != 0;
        s_itf = p.getUChar("usbitf", ITF_PC) == ITF_TV ? ITF_TV : ITF_PC;
        p.end();
    }
    s_hid = new USBHID(s_itf == ITF_TV ? HID_ITF_PROTOCOL_KEYBOARD : HID_ITF_PROTOCOL_NONE);
    /* El relativo va PRIMERO en el descriptor: Linux (Android, teles) junta
     * las colecciones de puntero y solo el primero recibe los códigos
     * normales de botón y rueda. Windows las ve como mouse separados (COL01,
     * COL02...) y no le importa el orden. Se registra antes de USB.begin(),
     * que es cuando se arma el descriptor. */
    if (!s_hid->addDevice(&s_relMouse, sizeof(REL_DESC))) LOG_W("USB HID: sin raton relativo");
    s_mouse = new USBHIDAbsoluteMouse();
    s_kbd = new USBHIDKeyboard();
    USB.onEvent(onUsbEvent);
    USB.productName(FW_NAME);
    USB.manufacturerName("S3 Touch Studio");
    s_mouse->begin();
    s_kbd->begin();
    if (USB.begin())
        LOG_I("USB HID: tipo %s (conector USB nativo, GPIO19/20)", itfName(s_itf));
    else LOG_E("USB HID: no arranca el stack USB");
}

State state() { return s_state; }

const char* stateName(State s) {
    switch (s) {
        case READY:     return "conectado";
        case SUSPENDED: return "PC en reposo";
        default:        return "sin conexion";
    }
}

Itf itf() { return s_itf; }

const char* itfName(Itf i) { return i == ITF_TV ? "tele (teclado)" : "PC"; }

void setItfAndRestart(Itf i) {
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("usbitf", i); p.end(); }
    LOG_I("USB: tipo %s; reiniciando para aplicarlo", itfName(i));
    Serial.flush();
    delay(100);
    ESP.restart();
}

/* Comprobar antes de enviar: SendReport con la PC ausente registra un
 * error por cada llamada ("not ready") y llenaría el log. */
bool ready() { return s_hid && s_state == READY && s_hid->ready(); }

/* En modo de arranque el core envía SIN ID de informe: un informe de mouse
 * llegaría como pulsaciones de teclas al azar. Solo sale el teclado. */
bool bootProtocol() { return ready() && tud_hid_n_get_protocol(0) == HID_PROTOCOL_BOOT; }

bool sendMouse(const MouseReport& r) {
    return ready() && !bootProtocol() && s_hid->SendReport(RID_MOUSE, &r, sizeof(r));
}

bool sendMouseRel(const RelMouseReport& r) {
    return ready() && !bootProtocol() && s_hid->SendReport(RID_MOUSE_REL, &r, sizeof(r));
}

bool pointerRelative() { return s_rel; }

void setPointerRelative(bool rel) {
    s_rel = rel;
    Preferences p;
    if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("usbrel", rel ? 1 : 0); p.end(); }
    LOG_I("USB: puntero %s", rel ? "relativo (celular / tele)" : "absoluto (PC)");
}

bool sendKeys(const KbdReport& r) {
    return ready() && s_hid->SendReport(RID_KEYBOARD, &r, sizeof(r));
}

} /* namespace usb */
} /* namespace hid */
