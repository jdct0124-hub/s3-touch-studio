# S3 Touch Studio — tableta de dibujo, mouse y teclado con ESP32-S3

Convierte un ESP32-S3 con pantalla táctil en una **tableta de dibujo**, un
**mouse** y un **teclado** para el computador, por USB o por Bluetooth LE.
Incluye también una libreta de dibujo local y una interfaz web.

## Funciones

- **Táctil calibrado**: calibración por mínimos cuadrados con validación
  cruzada (LOOCV) para la pantalla resistiva.
- **Libreta**: dibujar y guardar en la propia pantalla.
- **WiFi + web**: control y configuración desde el navegador.
- **USB HID**: modo tableta (posición absoluta) y modo mouse con TinyUSB.
- **Teclado** en pantalla.
- **Bluetooth LE** (NimBLE): puntero y teclado inalámbricos, emparejamiento
  con código en pantalla. Ruta *Auto / Solo USB / Solo BT*.
- Consola serie a 115200 baudios: escribe `help`.

## Hardware

- ESP32-S3-WROOM-1 **N16R8**
- Pantalla TFT **ILI9341** 320×240 SPI con táctil resistivo **XPT2046**
- microSD opcional

| Señal | GPIO | | Señal | GPIO |
|---|---|---|---|---|
| SPI SCK | 12 | | Touch CS | 15 |
| SPI MOSI | 11 | | Touch IRQ | 16 |
| SPI MISO | 13 | | SD CS | 21 |
| TFT CS | 10 | | I2C SDA | 4 |
| TFT DC | 14 | | I2C SCL | 5 |
| TFT RST | 9 | | Teclado INT | 6 |

La TFT, el táctil y la microSD comparten el bus SPI. Mapa completo en
[`src/config.h`](src/config.h).

## Compilar

Placa **ESP32S3 Dev Module** con:

```
PSRAM=opi  FlashSize=16M  PartitionScheme=app3M_fat9M_16MB
USBMode=default (TinyUSB)  CDCOnBoot=default
```

Con *CDC On Boot* desactivado, `Serial` sale por UART0 (conversor USB-serie)
y el USB nativo queda libre para HID.

## Estructura

```
S3TouchStudio.ino   punto de entrada
src/
  core/   log, PSRAM, motivo de reinicio, autotest
  hal/    pantalla y táctil
  draw/   motor de dibujo
  ui/     pantallas, tema y widgets
  app/    pantallas de la aplicación, consola, control remoto
  hid/    USB y Bluetooth HID
  net/    WiFi, servidor web y puente
```
