#include "remote.h"
#include <Arduino.h>
#include "../core/log.h"
#include "../draw/engine.h"
#include "../hid/hid.h"
#include "../net/bridge.h"
#include "../net/wifi_manager.h"

namespace remote {

void tick() {
    bridge::Command c;
    /* Como mucho 4 por vuelta: una ráfaga desde la web no frena el táctil. */
    for (int i = 0; i < 4 && bridge::nextCommand(c); i++) {
        switch (c.type) {
            case bridge::CMD_UNDO:  draw::undo();  break;
            case bridge::CMD_REDO:  draw::redo();  break;
            case bridge::CMD_CLEAR: draw::clear(); break;
            case bridge::CMD_SAVE:  draw::save();  break;
            case bridge::CMD_TOOL:
                if (c.rgb >= 0) draw::setColor((uint32_t)c.rgb);
                if (c.tool >= 0) draw::setTool((uint8_t)c.tool);
                if (c.width >= 0 && !draw::setWidth((uint8_t)c.width))
                    LOG_W("Web: grosor %d no admitido", c.width);
                break;
            case bridge::CMD_WIFI:
                if (!wifi::setCredentials(c.ssid, c.pass)) LOG_W("Web: credenciales Wi-Fi no validas");
                break;
            case bridge::CMD_WIFI_FORGET:
                wifi::forget();
                break;
            case bridge::CMD_ROUTE:
                hid::setRoute((hid::Route)c.tool);
                break;
        }
    }
}

} /* namespace remote */
