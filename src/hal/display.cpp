#include "display.h"
#include <Arduino.h>
#include "../config.h"
#include "../core/log.h"
#include "../ui/theme.h"

namespace display {

static Adafruit_ILI9341 s_tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static Diag s_diag = {};

void begin() {
    /* Todos los CS del bus en ALTO antes del primer reloj: un XPT2046 o una
     * microSD con el CS flotando contestarían a la vez que la TFT. */
    pinMode(PIN_TOUCH_CS, OUTPUT); digitalWrite(PIN_TOUCH_CS, HIGH);
    pinMode(PIN_SD_CS, OUTPUT);    digitalWrite(PIN_SD_CS, HIGH);

    s_tft.begin();                 /* SPI por defecto del S3: SCK12 MOSI11 MISO13 */
    s_tft.setRotation(TFT_ROTATION);

    /* Lectura de registros: demuestra que el ILI9341 contesta (y que MISO,
     * que también usa el táctil, está conectado). 0x9C en power mode =
     * booster, sleep-out, display on: lo esperado tras begin(). */
    s_diag.powerMode = s_tft.readcommand8(ILI9341_RDMODE);
    s_diag.madctl    = s_tft.readcommand8(ILI9341_RDMADCTL);
    s_diag.pixFmt    = s_tft.readcommand8(ILI9341_RDPIXFMT);
    s_diag.selfDiag  = s_tft.readcommand8(ILI9341_RDSELFDIAG);

    uint32_t t0 = micros();
    s_tft.fillScreen(theme::BG);
    s_diag.fillScreenUs = micros() - t0;

    LOG_I("ILI9341: power=0x%02X madctl=0x%02X pixfmt=0x%02X diag=0x%02X, borrado %lu us",
          s_diag.powerMode, s_diag.madctl, s_diag.pixFmt, s_diag.selfDiag,
          (unsigned long)s_diag.fillScreenUs);
    if (s_diag.powerMode == 0x00 || s_diag.powerMode == 0xFF)
        LOG_W("ILI9341 no contesta por MISO (GPIO%d): la pantalla puede ir igual, "
              "pero el tactil comparte esa linea", PIN_SPI_MISO);
}

Adafruit_ILI9341& gfx() { return s_tft; }
Diag diag() { return s_diag; }

} /* namespace display */
