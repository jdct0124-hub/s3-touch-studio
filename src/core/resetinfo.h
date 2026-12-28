/* Copiado de Calculadora_S3/src/core (v22.72-S3) sin cambios de lógica. */
/*
 * resetinfo.h — Por qué se reinició el equipo (v22.58).
 *
 * ── Por qué existe ───────────────────────────────────────────────────
 * Hasta aquí no se llamaba a esp_reset_reason() en NINGÚN sitio de las
 * 28 000 líneas del proyecto. Si una unidad se reiniciaba en manos de un
 * cliente, nadie —ni él ni nosotros— podía saber si fue un brownout, un
 * watchdog, un pánico del firmware o simplemente el botón de reset. El
 * soporte se convertía en adivinar.
 *
 * Con la batería de por medio esto deja de ser hipotético: el brownout es
 * el modo de fallo NORMAL de una Li-ion que se agota, y hay que poder
 * distinguirlo de un cuelgue del firmware, porque el primero se arregla
 * cargando y el segundo es un bug que debemos ver.
 *
 * ── Qué se guarda, y qué NO ──────────────────────────────────────────
 * Solo los motivos ANORMALES van a la NVS. Un encendido normal
 * (ESP_RST_POWERON) es lo que pasa todos los días y no informa de nada;
 * escribirlo en flash en cada arranque gastaría ciclos de borrado a cambio
 * de ruido. Los motivos interesantes —pánico, los tres watchdogs y el
 * brownout— son por definición raros, así que el registro es barato y
 * además queda legible: si hay cuatro entradas, son cuatro problemas.
 *
 * El motivo del arranque EN CURSO siempre está disponible en RAM con
 * last(), haya sido normal o no.
 */
#ifndef S3TS_RESETINFO_H
#define S3TS_RESETINFO_H

namespace resetinfo {

/* Nº de motivos anormales que se conservan. 8 entra de sobra en la NVS y
 * es más historia de la que hace falta para ver un patrón. */
#define RESETINFO_MAX 8

/* Lee el motivo de ESTE arranque, lo dice por el log y —si es anormal— lo
 * añade al registro. Se llama al principio de setup(), antes de que nada
 * pueda provocar un reinicio nuevo. */
void begin();

/* Motivo del arranque en curso (valor de esp_reset_reason()). */
int last();

/* Nombre corto y en español de un motivo, apto para la pantalla de Info. */
const char* name(int reason);

/* ¿Este motivo merece mirarse? false para encendido, reset por software y
 * salida de deep-sleep; true para pánico, watchdogs y brownout. */
bool isAbnormal(int reason);

/* Historial de anormales. at(0) es el MÁS RECIENTE. */
int count();
int at(int i);

/* Total de reinicios anormales desde que se fabricó la unidad (no se pierde
 * aunque el historial de 8 dé la vuelta). Es el número que de verdad dice si
 * una unidad concreta está sana. */
unsigned long abnormalTotal();

/* Borra el registro. Solo desde Ajustes, y a petición explícita. */
void clear();

} /* namespace resetinfo */

#endif /* S3TS_RESETINFO_H */
