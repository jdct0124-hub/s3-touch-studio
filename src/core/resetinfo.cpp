/* Copiado de Calculadora_S3/src/core (v22.72-S3) sin cambios de lógica. */
#include "resetinfo.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include <string.h>

#include "../config.h"
#include "log.h"

namespace resetinfo {

/* Claves NVS (máx. 15 caracteres). Viven en el namespace "calc" con el
 * resto de ajustes: es el mismo ciclo de vida —se borran juntos al resetear
 * de fábrica— y evita una segunda partición lógica para 12 bytes. */
static const char* K_LOG   = "rstlog";   /* blob: RESETINFO_MAX uint8_t */
static const char* K_N     = "rstn";     /* cuántos hay en el blob      */
static const char* K_TOTAL = "rsttot";   /* contador de por vida        */

static uint8_t       s_log[RESETINFO_MAX];
static int           s_n     = 0;
static int           s_last  = 0;
static unsigned long s_total = 0;

bool isAbnormal(int reason) {
    switch (reason) {
        case ESP_RST_PANIC:      /* excepción del firmware: un bug nuestro */
        case ESP_RST_INT_WDT:    /* interrupciones bloqueadas demasiado    */
        case ESP_RST_TASK_WDT:   /* una tarea dejó de ceder el control     */
        case ESP_RST_WDT:        /* otro watchdog (RTC/analógico)          */
        case ESP_RST_BROWNOUT:   /* la alimentación cayó por debajo del    */
            return true;         /*   umbral: batería agotada o mal cable  */
        default:
            /* POWERON, EXT (botón), SW (reinicio pedido por nosotros, p.ej.
             * tras actualizar por microSD), DEEPSLEEP y UNKNOWN. Ninguno
             * indica un problema. */
            return false;
    }
}

const char* name(int reason) {
    switch (reason) {
        case ESP_RST_POWERON:   return "Encendido";
        case ESP_RST_EXT:       return "Boton de reset";
        case ESP_RST_SW:        return "Reinicio por software";
        case ESP_RST_PANIC:     return "PANICO del firmware";
        case ESP_RST_INT_WDT:   return "Watchdog de interrupciones";
        case ESP_RST_TASK_WDT:  return "Watchdog de tarea";
        case ESP_RST_WDT:       return "Watchdog";
        case ESP_RST_DEEPSLEEP: return "Salida de deep-sleep";
        case ESP_RST_BROWNOUT:  return "BAJA TENSION (brownout)";
        case ESP_RST_SDIO:      return "Reinicio por SDIO";
        default:                return "Desconocido";
    }
}

int  last()                { return s_last; }
int  count()               { return s_n; }
unsigned long abnormalTotal() { return s_total; }

/* at(0) = el más reciente. El blob se guarda en orden de llegada, así que
 * aquí se lee al revés; hacerlo en la lectura y no en la escritura mantiene
 * el guardado en un solo putBytes sin rotar nada. */
int at(int i) {
    if (i < 0 || i >= s_n) return -1;
    return (int)s_log[s_n - 1 - i];
}

static void persist() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, /*readOnly=*/false)) return;
    prefs.putBytes(K_LOG, s_log, (size_t)s_n);
    prefs.putUChar(K_N, (uint8_t)s_n);
    prefs.putULong(K_TOTAL, s_total);
    prefs.end();
}

void clear() {
    s_n = 0;
    memset(s_log, 0, sizeof(s_log));
    /* El total NO se borra: es el historial de vida de la unidad y ahí está
     * su valor. Lo que se limpia es la lista corta, para poder decir "a
     * partir de aquí, mira lo que salga". */
    persist();
}

void begin() {
    s_last = (int)esp_reset_reason();

    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, /*readOnly=*/true)) {
        s_n     = (int)prefs.getUChar(K_N, 0);
        s_total = prefs.getULong(K_TOTAL, 0);
        if (s_n > RESETINFO_MAX) s_n = RESETINFO_MAX;   /* NVS corrupta */
        if (s_n > 0) prefs.getBytes(K_LOG, s_log, (size_t)s_n);
        prefs.end();
    }

    if (!isAbnormal(s_last)) {
        LOG_I("Reinicio: %s", name(s_last));
        return;                       /* ni una escritura en flash */
    }

    /* Anormal: al log con voz alta, y al registro. */
    LOG_E("Reinicio ANORMAL: %s (total historico: %lu)",
          name(s_last), s_total + 1);

    if (s_n >= RESETINFO_MAX) {       /* desplaza: se pierde el más viejo */
        memmove(s_log, s_log + 1, RESETINFO_MAX - 1);
        s_n = RESETINFO_MAX - 1;
    }
    s_log[s_n++] = (uint8_t)s_last;
    s_total++;
    persist();
}

} /* namespace resetinfo */
