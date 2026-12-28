/*
 * wifi_manager.h — WiFiManager: punto de acceso propio + red del usuario.
 *
 * Política (AP + STA a la vez):
 *   - El punto de acceso "S3-Touch-XXXX" está SIEMPRE activo, con WPA2 y
 *     una clave aleatoria generada la primera vez y mostrada en la pantalla
 *     del equipo (Ajustes). Así siempre hay una forma de entrar, aunque la
 *     red de casa falle o no esté configurada.
 *   - Si el usuario guardó una red (desde la web), el equipo se conecta
 *     también a ella. Si falla, reintenta con espera creciente (15 s .. 5
 *     min): mientras la STA busca, la radio salta de canal y los clientes
 *     del AP notan cortes, así que no se reintenta en bucle.
 *   - mDNS: http://s3touch.local en ambas redes (si el sistema lo admite).
 *
 * Todas las funciones se llaman desde la tarea de UI, salvo status(), que
 * es una copia protegida y se puede leer desde la tarea de red.
 */
#ifndef S3TS_WIFI_MANAGER_H
#define S3TS_WIFI_MANAGER_H

#include <stdint.h>

namespace wifi {

enum StaState : uint8_t { STA_OFF = 0, STA_CONNECTING, STA_CONNECTED, STA_WAITING };

struct Status {
    bool     apOn;
    char     apSsid[33];
    char     apPass[17];
    char     apIp[16];
    uint8_t  apClients;
    StaState sta;
    char     staSsid[33];
    char     staIp[16];
    int8_t   rssi;              /* dBm; 0 si no hay STA conectada */
    uint32_t retryInS;          /* STA_WAITING: segundos al próximo intento */
};

void   begin();
void   tick();                  /* desde loop(): máquina de estados STA */
Status status();
const char* staStateName(StaState s);

/* Guarda la red en NVS y empieza a conectarse. false si los datos no son
 * válidos (SSID 1..32, clave vacía u 8..63 caracteres). */
bool setCredentials(const char* ssid, const char* pass);
void forget();

} /* namespace wifi */

#endif /* S3TS_WIFI_MANAGER_H */
