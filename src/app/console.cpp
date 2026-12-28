#include "console.h"
#include <Arduino.h>
#include <string.h>
#include "screens.h"
#include "../config.h"
#include "../core/log.h"
#include "../core/psram.h"
#include "../core/resetinfo.h"
#include "../core/events.h"
#include "../core/selftest.h"
#include "../draw/engine.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../hid/ble_link.h"
#include "../hid/hid.h"
#include "../hid/usb_link.h"
#include "../net/wifi_manager.h"

namespace console {

static char s_line[128];   /* cabe "wifi <ssid 32> <clave 63>" */
static size_t s_len = 0;

void begin() { s_len = 0; }

void printInfo() {
    Serial.printf("== %s v%s ==\r\n", FW_NAME, FW_VERSION);
    Serial.printf("Chip %s rev %d, %d nucleos, %lu MHz | reinicio: %s\r\n", ESP.getChipModel(),
                  ESP.getChipRevision(), ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz(),
                  resetinfo::name(resetinfo::last()));
    Serial.printf("Heap interno libre %u B (mayor bloque %u, minimo %u) | malloc a PSRAM desde %u B\r\n",
                  (unsigned)psram::heapFree(), (unsigned)psram::heapLargest(), (unsigned)psram::heapMin(),
                  (unsigned)psram::mallocThreshold());
    Serial.printf("PSRAM libre %u KB de %u\r\n",
                  (unsigned)(psram::freeBytes() / 1024), (unsigned)(psram::size() / 1024));
    display::Diag d = display::diag();
    Serial.printf("ILI9341 power=0x%02X madctl=0x%02X pixfmt=0x%02X | borrado %lu us\r\n",
                  d.powerMode, d.madctl, d.pixFmt, (unsigned long)d.fillScreenUs);
    touch::Stats t = touch::stats();
    Serial.printf("Tactil: %s, calibracion %s | lecturas %lu, ahorradas por IRQ %lu, "
                  "ultima %lu us (max %lu) | PENIRQ %s\r\n",
                  touch::available() ? "detectado" : "NO detectado", touch::calibrationSource(),
                  (unsigned long)t.polls, (unsigned long)t.skippedByIrq, (unsigned long)t.lastReadUs,
                  (unsigned long)t.maxReadUs, t.irqTrusted ? "fiable" : "no usado");
    const touchcal::Model& m = touch::calibration();
    Serial.printf("Modelo %s kx=[", m.order == touchcal::QUADRATIC ? "cuadratico" : "afin");
    for (int i = 0; i < touchcal::terms(m.order); i++) Serial.printf("%s%.4f", i ? " " : "", m.kx[i]);
    Serial.print("] ky=[");
    for (int i = 0; i < touchcal::terms(m.order); i++) Serial.printf("%s%.4f", i ? " " : "", m.ky[i]);
    Serial.print("]\r\n");
    const app::CalReport& r = app::lastCalReport();
    if (r.valid)
        Serial.printf("Ultima calibracion: LOOCV medio afin %.2f / cuadratico %.2f px, elegido max %.2f\r\n",
                      r.cvMeanAffine, r.cvMeanQuad, r.q.cvMax);
    Serial.printf("Pila loopTask libre minima: %u B\r\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    printHid();
}

void printHid() {
    hid::Stats hs = hid::stats();
    Serial.printf("HID: ruta %s, enlace %s | informes %lu, fallidos %lu, cambios de enlace %lu\r\n",
                  hid::routeName(hid::route()), hid::statusName(), (unsigned long)hs.reports,
                  (unsigned long)hs.failed, (unsigned long)hs.linkChanges);
    Serial.printf("  USB: %s | tipo %s | modo %s | protocolo %s\r\n", hid::usb::stateName(hid::usb::state()),
                  hid::usb::itfName(hid::usb::itf()),
                  hid::usb::pointerRelative() ? "celular" : "PC",
                  hid::usb::bootProtocol() ? "arranque (solo teclado)" : "informe");
    hid::ble::Stats bs = hid::ble::stats();
    char peer[20];
    hid::ble::peer(peer, sizeof(peer));
    Serial.printf("  BLE: %s '%s' %s | vinculos %d | conexiones %lu, emparejados %lu, fallidos %lu, "
                  "rechazados %lu | notif. fallidas %lu, reintentos %lu\r\n",
                  hid::ble::stateName(hid::ble::state()), hid::ble::deviceName(), peer,
                  hid::ble::bondCount(), (unsigned long)bs.connects, (unsigned long)bs.pairOk,
                  (unsigned long)bs.pairFail, (unsigned long)bs.rejected, (unsigned long)bs.notifyFail,
                  (unsigned long)bs.retries);
    hid::ble::LinkDiag ld = hid::ble::linkDiag();
    Serial.printf("  BLE enlace: seguro %u | suscrito teclado %u (attr %u), puntero %u (attr %u), "
                  "relativo %u (attr %u) | modo %s | eventos suscr. %lu, re-emparejar %lu\r\n",
                  ld.secure, ld.subKbd, ld.hKbd, ld.subMouse, ld.hMouse, ld.subRel, ld.hRel,
                  ld.relMode ? "celular" : "PC", (unsigned long)bs.subEvents, (unsigned long)bs.repeatPair);
}

/* Traza de eventos del bus: la misma información que recibirá la web. */
static void printEvent(const events::Event& e) {
    switch (e.type) {
        case events::DRAW_START:
            Serial.printf("EV %s id=%u tool=%u w=%u rgb=%06lX x=%d y=%d\r\n", events::typeName(e.type),
                          e.stroke, e.tool, e.width, (unsigned long)e.rgb, e.x, e.y);
            break;
        case events::DRAW_MOVE:
            Serial.printf("EV %s id=%u x=%d y=%d\r\n", events::typeName(e.type), e.stroke, e.x, e.y);
            break;
        case events::DRAW_INFO:
            Serial.printf("EV %s w=%d h=%d\r\n", events::typeName(e.type), e.x, e.y);
            break;
        case events::MODE_CHANGE:
            Serial.printf("EV %s mode=%u\r\n", events::typeName(e.type), e.tool);
            break;
        default:
            Serial.printf("EV %s id=%u\r\n", events::typeName(e.type), e.stroke);
            break;
    }
}

static void printDraw() {
    const draw::StrokeLog& lg = draw::strokes();
    Serial.printf("Dibujo: %s | operaciones %u visibles / %u (max %u) | puntos %lu / %lu | %s\r\n",
                  draw::ready() ? "listo" : "SIN MEMORIA", lg.visible(), lg.total(), lg.opCapacity(),
                  (unsigned long)lg.pointsUsed(), (unsigned long)lg.pointCapacity(),
                  draw::dirtySinceSave() ? "sin guardar" : "guardado");
}

static void run(const char* c) {
    if (!strcmp(c, "help")) {
        Serial.print("Comandos: info | home | draw | diag | cal | verify | calreset | ev on|off | "
                     "replay | save | wifi [<ssid> [clave] | forget] | ble [forget] | modo pc|cel | usb pc|tele | "
                     "route auto|usb|ble | xmem <bytes> | selftest | reboot\r\n");
    } else if (!strcmp(c, "info"))    { printInfo(); printDraw(); }
    else if (!strcmp(c, "home"))        ui::go(app::homeScreen());
    else if (!strcmp(c, "tablet"))      ui::go(app::tabletScreen());
    else if (!strcmp(c, "mouse"))       ui::go(app::mouseScreen());
    else if (!strcmp(c, "keyboard"))    ui::go(app::keyboardScreen());
    else if (!strcmp(c, "draw"))      { ui::go(app::drawScreen()); printDraw(); }
    else if (!strcmp(c, "ev on"))     { events::subscribe(printEvent); Serial.print("Traza de eventos ON\r\n"); }
    else if (!strcmp(c, "ev off"))    { events::unsubscribe(printEvent); Serial.print("Traza de eventos OFF\r\n"); }
    else if (!strcmp(c, "replay"))      draw::replay(printEvent);
    else if (!strcmp(c, "save"))      { if (!draw::save()) Serial.print("Guardar: FALLO\r\n"); printDraw(); }
    else if (!strcmp(c, "cal"))         ui::go(app::calibrateScreen());
    else if (!strcmp(c, "verify"))      ui::go(app::verifyScreen());
    else if (!strcmp(c, "diag"))        ui::go(app::diagScreen());
    else if (!strcmp(c, "calreset"))  { touch::resetCalibration();
                                        LOG_I("Calibracion borrada; activa: %s", touch::calibrationSource()); }
    else if (!strcmp(c, "wifi forget"))   wifi::forget();
    else if (!strncmp(c, "wifi ", 5)) {
        /* wifi <ssid> [clave]: SSID sin espacios (con espacios, desde la web). */
        char ssid[33] = "", pass[65] = "";
        if (sscanf(c + 5, "%32s %64s", ssid, pass) >= 1 && wifi::setCredentials(ssid, pass))
            Serial.printf("WiFi: conectando a '%s'\r\n", ssid);
        else
            Serial.print("Uso: wifi <ssid> [clave de 8-63]\r\n");
    } else if (!strcmp(c, "wifi")) {
        wifi::Status w = wifi::status();
        Serial.printf("AP %s en %s (%u clientes) | casa: %s '%s' %s %d dBm\r\n", w.apSsid, w.apIp,
                      w.apClients, wifi::staStateName(w.sta), w.staSsid, w.staIp, w.rssi);
    }
    else if (!strcmp(c, "ble"))         printHid();
    else if (!strncmp(c, "xmem ", 5)) {
        if (psram::setMallocThreshold((size_t)atoi(c + 5)))
            Serial.printf("malloc a PSRAM desde %u B (guardado; 'reboot' para medir desde cero)\r\n",
                          (unsigned)psram::mallocThreshold());
        else Serial.print("xmem: 0 (defecto 1024) o 64..4096 (4096 = valor del core)\r\n");
    }
    else if (!strcmp(c, "ble forget"))  hid::ble::forgetAll();
    else if (!strcmp(c, "usb tele"))    hid::usb::setItfAndRestart(hid::usb::ITF_TV);
    else if (!strcmp(c, "usb pc"))      hid::usb::setItfAndRestart(hid::usb::ITF_PC);
    else if (!strcmp(c, "modo cel"))    Serial.print(hid::setPointerRelative(true) ? "Modo celular\r\n" : "Sin enlace\r\n");
    else if (!strcmp(c, "modo pc"))     Serial.print(hid::setPointerRelative(false) ? "Modo PC\r\n" : "Sin enlace\r\n");
    else if (!strcmp(c, "route auto"))  hid::setRoute(hid::ROUTE_AUTO);
    else if (!strcmp(c, "route usb"))   hid::setRoute(hid::ROUTE_USB);
    else if (!strcmp(c, "route ble"))   hid::setRoute(hid::ROUTE_BLE);
    else if (!strcmp(c, "selftest"))    selftest::runAll();
    else if (!strcmp(c, "reboot"))      ESP.restart();
    else if (c[0])                      Serial.printf("Comando desconocido: '%s' (help)\r\n", c);
}

void tick() {
    while (Serial.available()) {
        int ch = Serial.read();
        if (ch == '\r' || ch == '\n') {
            s_line[s_len] = 0;
            run(s_line);
            s_len = 0;
        } else if (s_len < sizeof(s_line) - 1) {
            s_line[s_len++] = (char)ch;
        }
    }
}

} /* namespace console */
