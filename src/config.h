/*
 * config.h â€” ConfiguraciÃ³n centralizada de S3 TOUCH STUDIO.
 *
 * El MAPA DE PINES estÃ¡ copiado LITERAL de la fuente de verdad del hardware:
 *   ../CALCULADORA 74HC165/Calculadora_S3/src/config.h   (v22.72-S3)
 * No se cambia ningÃºn GPIO. Si el cableado cambia allÃ­, hay que cambiarlo aquÃ­.
 *
 * Hardware verificado el 2026-11-02 con esptool sobre COM15:
 *   ESP32-S3 (QFN56) rev v0.2, PSRAM embebida 8 MB (octal), flash 16 MB.
 *   COM15 = puente CH343 (VID 1A86:55D3) â†’ UART0. El USB nativo (GPIO19/20)
 *   es el OTRO conector USB-C de la placa y queda libre para HID.
 */
#ifndef S3TS_CONFIG_H
#define S3TS_CONFIG_H

#include <stdint.h>

/* â”€â”€ Identidad â”€â”€ */
#define FW_NAME     "S3 Touch Studio"
#define FW_VERSION  "0.7.0-F6"

/* Red de seguridad: el mapa de pines es el del S3 N16R8. */
#if !defined(S3TS_HOST_BUILD) && !defined(ARDUINO_ESP32S3_DEV)
#error "Compile con la placa ESP32S3 Dev Module (ver tools/build.ps1)."
#endif

/* â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•
 *  MAPA DE PINES â€” ESP32-S3-WROOM-1-N16R8  (idÃ©ntico a Calculadora_S3)
 *  Prohibidos en esta variante: 26..32 flash, 33..37 PSRAM octal,
 *  19/20 USB nativo, 43/44 UART0, 0/3/45/46 strapping.
 * â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â•â• */
/* Bus SPI compartido por TFT, tÃ¡ctil y microSD (pines FSPI del S3). */
#define PIN_SPI_SCK     12
#define PIN_SPI_MOSI    11
#define PIN_SPI_MISO    13

/* ILI9341 2.8" 320x240. La retroiluminaciÃ³n (LED) va a 3V3 FIJA: no hay
 * GPIO de brillo. No se puede atenuar ni apagar la luz por software. */
#define PIN_TFT_CS      10
#define PIN_TFT_DC      14
#define PIN_TFT_RST      9

/* TÃ¡ctil resistivo XPT2046, en el mismo mÃ³dulo, CS e IRQ propios. */
#define PIN_TOUCH_CS    15
#define PIN_TOUCH_IRQ   16      /* PENIRQ, activo a LOW. En el S3 tiene pull-up */

/* microSD (opcional): mismo bus. Su CS se deja en ALTO al arrancar para
 * que una tarjeta insertada no conteste en el bus mientras se usa la TFT. */
#define PIN_SD_CS       21

/* I2C del teclado fÃ­sico de la calculadora (PCF8575). NO se usa aquÃ­; se
 * documenta para no reasignar estos GPIO por error. */
#define PIN_I2C_SDA      4
#define PIN_I2C_SCL      5
#define PIN_KEYPAD_INT   6

/* â”€â”€ Pantalla â”€â”€ */
#define SCREEN_W        320
#define SCREEN_H        240
#define TFT_ROTATION    1       /* apaisada, igual que la calculadora */

/* â”€â”€ TÃ¡ctil â”€â”€ */
#define TOUCH_SPI_HZ    2000000 /* el XPT2046 no admite mÃ¡s de ~2 MHz      */
#define TOUCH_SAMPLES   8       /* lecturas por eje â†’ media recortada      */
#define TOUCH_MIN_Z     300     /* presiÃ³n mÃ­nima (misma escala que la calc) */
#define TOUCH_POLL_MS   10      /* 100 Hz: el doble que la calculadora, para
                                 * que los trazos rÃ¡pidos no salgan a tramos */

/* â”€â”€ Persistencia â”€â”€ */
#define NVS_NAMESPACE   "s3ts"  /* propio: no pisa los ajustes de la calc ("calc") */

/* â”€â”€ Logging â”€â”€ */
#define S3TS_LOG_NONE  0
#define S3TS_LOG_ERROR 1
#define S3TS_LOG_WARN  2
#define S3TS_LOG_INFO  3
#define S3TS_LOG_DEBUG 4
#ifndef S3TS_LOG_LEVEL
#define S3TS_LOG_LEVEL  S3TS_LOG_INFO
#endif

#endif /* S3TS_CONFIG_H */
