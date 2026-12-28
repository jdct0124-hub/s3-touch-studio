#include "ble_hid_service.h"
#include <string.h>
#include <host/ble_att.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_uuid.h>
#include "hid_report.h"
#include "report_map.h"

namespace hid {
namespace ble {

/* Valor de un atributo: lo que se devuelve al leer y, si 'wcap' > 0, dónde
 * se guarda lo que escribe la PC. La pila corta los offsets de las lecturas
 * largas (el mapa de informes ocupa más que un paquete). */
struct Attr {
    const uint8_t* data;
    uint16_t len;
    uint8_t* wbuf;
    uint16_t wcap;
};

static HidHandles s_h = {};
static uint8_t s_protocol = 0x01;                   /* 1 = modo informe */
static uint8_t s_leds = 0;
static uint8_t s_zero[sizeof(KbdReport)] = {};      /* lectura de un Report de entrada */
static const uint8_t HID_INFO[] = { 0x11, 0x01, 0x00, 0x02 };  /* HID 1.11, país 0, normalmente conectable */
static const uint8_t REF_KBD_IN[] = { RID_KEYBOARD, 0x01 };    /* Report Reference: ID, tipo 1 = entrada */
static const uint8_t REF_KBD_OUT[] = { RID_KEYBOARD, 0x02 };   /*                          2 = salida  */
static const uint8_t REF_MOUSE_IN[] = { RID_MOUSE, 0x01 };
static const uint8_t REF_MREL_IN[] = { RID_MOUSE_REL, 0x01 };

static Attr a_info     = { HID_INFO, sizeof(HID_INFO), nullptr, 0 };
static Attr a_map      = { nullptr, 0, nullptr, 0 };               /* se rellena en registerService */
static Attr a_ctrl     = { nullptr, 0, nullptr, 0 };               /* Control Point: solo escritura */
static Attr a_proto    = { &s_protocol, 1, &s_protocol, 1 };
static Attr a_kbdIn    = { s_zero, sizeof(KbdReport), nullptr, 0 };
static Attr a_kbdOut   = { &s_leds, 1, &s_leds, 1 };
static Attr a_mouseIn  = { s_zero, sizeof(MouseReport), nullptr, 0 };
static Attr a_mRelIn   = { s_zero, sizeof(RelMouseReport), nullptr, 0 };
static Attr a_refKIn   = { REF_KBD_IN, 2, nullptr, 0 };
static Attr a_refKOut  = { REF_KBD_OUT, 2, nullptr, 0 };
static Attr a_refMIn   = { REF_MOUSE_IN, 2, nullptr, 0 };
static Attr a_refRIn   = { REF_MREL_IN, 2, nullptr, 0 };

static int access(uint16_t, uint16_t, ble_gatt_access_ctxt* ctxt, void* arg) {
    Attr* a = static_cast<Attr*>(arg);
    switch (ctxt->op) {
        case BLE_GATT_ACCESS_OP_READ_CHR:
        case BLE_GATT_ACCESS_OP_READ_DSC:
            if (!a->len) return 0;
            return os_mbuf_append(ctxt->om, a->data, a->len) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
        case BLE_GATT_ACCESS_OP_WRITE_CHR:
        case BLE_GATT_ACCESS_OP_WRITE_DSC: {
            if (!a->wcap) return 0;                 /* Control Point: se acepta y se ignora */
            uint16_t n = OS_MBUF_PKTLEN(ctxt->om);
            if (n > a->wcap) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
            uint16_t got = 0;
            return ble_hs_mbuf_to_flat(ctxt->om, a->wbuf, a->wcap, &got) == 0 ? 0 : BLE_ATT_ERR_UNLIKELY;
        }
        default:
            return BLE_ATT_ERR_UNLIKELY;
    }
}

/* UUID de 16 bits. Sin BLE_UUID16_INIT: sus designadores anidados no son C++. */
static ble_uuid16_t uuid16(uint16_t v) {
    ble_uuid16_t u;
    u.u.type = BLE_UUID_TYPE_16;
    u.value = v;
    return u;
}

static ble_uuid16_t u_svc, u_info, u_map, u_ctrl, u_proto, u_report, u_ref;
static ble_gatt_dsc_def d_kIn[2], d_kOut[2], d_mIn[2], d_rIn[2];   /* + terminador a cero */
static ble_gatt_chr_def chrs[9];                             /* 8 + terminador */
static ble_gatt_svc_def svcs[2];                             /* 1 + terminador */

static void dsc(ble_gatt_dsc_def* d, Attr* a) {
    memset(d, 0, 2 * sizeof(*d));
    d[0].uuid = &u_ref.u;
    d[0].att_flags = BLE_ATT_F_READ;
    d[0].access_cb = access;
    d[0].arg = a;
}

static void chr(int i, const ble_uuid16_t* u, Attr* a, ble_gatt_chr_flags f, uint16_t* h = nullptr,
                ble_gatt_dsc_def* d = nullptr) {
    chrs[i].uuid = &u->u;
    chrs[i].access_cb = access;
    chrs[i].arg = a;
    chrs[i].flags = f;
    chrs[i].val_handle = h;
    chrs[i].descriptors = d;
}

int registerService() {
    u_svc = uuid16(0x1812);
    u_info = uuid16(0x2A4A);
    u_map = uuid16(0x2A4B);
    u_ctrl = uuid16(0x2A4C);
    u_proto = uuid16(0x2A4E);
    u_report = uuid16(0x2A4D);
    u_ref = uuid16(0x2908);
    a_map.data = REPORT_MAP;
    a_map.len = (uint16_t)REPORT_MAP_LEN;

    dsc(d_kIn, &a_refKIn);
    dsc(d_kOut, &a_refKOut);
    dsc(d_mIn, &a_refMIn);
    dsc(d_rIn, &a_refRIn);

    memset(chrs, 0, sizeof(chrs));
    chr(0, &u_info, &a_info, BLE_GATT_CHR_F_READ);
    chr(1, &u_map, &a_map, BLE_GATT_CHR_F_READ);
    chr(2, &u_ctrl, &a_ctrl, BLE_GATT_CHR_F_WRITE_NO_RSP);
    chr(3, &u_proto, &a_proto, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP);
    /* La CCCD de los informes de entrada la añade NimBLE por el NOTIFY. */
    chr(4, &u_report, &a_kbdIn, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &s_h.kbdIn, d_kIn);
    chr(5, &u_report, &a_kbdOut, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
        &s_h.kbdOut, d_kOut);
    chr(6, &u_report, &a_mouseIn, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &s_h.mouseIn, d_mIn);
    chr(7, &u_report, &a_mRelIn, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY, &s_h.mouseRelIn, d_rIn);

    memset(svcs, 0, sizeof(svcs));
    svcs[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    svcs[0].uuid = &u_svc.u;
    svcs[0].characteristics = chrs;

    int rc = ble_gatts_count_cfg(svcs);
    if (rc == 0) rc = ble_gatts_add_svcs(svcs);
    return rc;
}

const HidHandles& hidHandles() { return s_h; }
uint8_t keyboardLeds() { return s_leds; }

} /* namespace ble */
} /* namespace hid */
