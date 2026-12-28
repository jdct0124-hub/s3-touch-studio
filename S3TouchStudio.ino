/*
 * ════════════════════════════════════════════════════════════════
 *  S3 TOUCH STUDIO — tableta de dibujo, mouse y teclado sobre ESP32-S3
 * ════════════════════════════════════════════════════════════════
 *  Punto de entrada delgado; la lógica vive en src/ (ver docs/ARQUITECTURA.md).
 *
 *  Hardware: ESP32-S3-WROOM-1-N16R8 + ILI9341 320x240 SPI + XPT2046
 *  (resistivo). Pinout idéntico a Calculadora_S3 — ver src/config.h.
 *
 *  Placa: ESP32S3 Dev Module — FQBN completo en tools/build.ps1:
 *    PSRAM=opi  FlashSize=16M  PartitionScheme=app3M_fat9M_16MB
 *    USBMode=default (TinyUSB)  CDCOnBoot=default
 *  Con CDCOnBoot desactivado, Serial = UART0 → CH343 → COM15 (consola y
 *  carga) y el USB nativo queda libre para HID (fase F4).
 *
 *  Fase actual: F6 — el puntero y el teclado salen también por Bluetooth
 *  LE (NimBLE, emparejamiento con código en pantalla), con ruta Auto /
 *  Solo USB / Solo BT. Sobre F5 (teclado), F4 (Tableta y Mouse por USB),
 *  F3 (Wi-Fi + web), F2 (libreta) y F1 (táctil calibrado).
 *  Consola serie a 115200: escriba 'help'.
 * ════════════════════════════════════════════════════════════════
 */

#include "src/config.h"
#include "src/core/log.h"
#include "src/core/psram.h"
#include "src/core/resetinfo.h"
#include "src/core/selftest.h"
#include "src/draw/engine.h"
#include "src/hal/display.h"
#include "src/hal/touch.h"
#include "src/ui/screen.h"
#include "src/ui/theme.h"
#include "src/ui/widgets.h"
#include "src/app/screens.h"
#include "src/app/console.h"
#include "src/app/remote.h"
#include "src/hid/hid.h"
#include "src/net/bridge.h"
#include "src/net/web_server.h"
#include "src/net/wifi_manager.h"

/* 16 KB: la LOOCV anida 9 ajustes con matrices 6x6 en double (~600 B cada
 * uno). Holgado; la cifra real se mide con 'info' (high-water mark). */
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static void splash() {
    Adafruit_ILI9341& g = display::gfx();
    g.fillScreen(theme::BG);
    g.fillRoundRect(SCREEN_W / 2 - 22, 52, 44, 44, 12, theme::ACCENT);
    g.fillRoundRect(SCREEN_W / 2 - 10, 64, 20, 20, 5, theme::BG);
    ui::textCentered(ui::TITLE, SCREEN_W / 2, 132, theme::TEXT, "S3 Touch Studio");
    ui::textCentered(ui::BODY, SCREEN_W / 2, 156, theme::TEXT_DIM, "Dibujo  -  Mouse  -  Teclado");
    ui::textCentered(ui::SMALL, SCREEN_W / 2, 214, theme::TEXT_DIM, "v" FW_VERSION);
}

void setup() {
    Serial.begin(115200);
    LOG_I("%s v%s arrancando", FW_NAME, FW_VERSION);
    resetinfo::begin();             /* antes que nada que pueda reiniciar */
    psram::begin();

    display::begin();
    splash();
    touch::begin();
    draw::begin();                  /* puede formatear FFat la 1.a vez: antes del WDT */

    uint32_t t0 = millis();
    selftest::Result r = selftest::runAll();
    Serial.printf("SELF-TEST: %d OK / %d fallos (%lu ms)\r\n", r.passed, r.failed,
                  (unsigned long)(millis() - t0));
    if (r.failed) ui::textCentered(ui::BODY_BOLD, SCREEN_W / 2, 190, theme::ERR, "Self-test con fallos");
    delay(900);                     /* el splash se ve; aún no hay WDT de loop */

    hid::begin();                   /* puntero absoluto + teclado: USB nativo y/o BLE */
    wifi::begin();                  /* AP siempre + red de casa si está guardada */
    web::begin();
    bridge::begin();

    console::begin();
    /* Sin calibración propia (ni importada de la calculadora) se empieza por
     * calibrar: con la de fábrica, los botones podrían no acertarse. */
    if (touch::available() && !touch::hasCalibration()) ui::go(app::calibrateScreen());
    else ui::go(app::startScreen());

    enableLoopWDT();                /* WDT de tarea sobre loop(): 5 s por defecto */
    LOG_I("Listo. Heap interno %u B | PSRAM libre %u KB",
          (unsigned)psram::heapFree(), (unsigned)(psram::freeBytes() / 1024));
    Serial.print("Consola: escriba 'help'\r\n");
}

void loop() {
    console::tick();
    wifi::tick();
    hid::tick(millis());
    remote::tick();
    app::watchPairing();
    ui::tick();
}
