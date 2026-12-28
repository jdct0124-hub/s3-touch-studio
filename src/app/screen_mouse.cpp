/*
 * screen_mouse.cpp — Modo Mouse: touchpad de portátil + dibujo anclado.
 *
 *   ┌──────────── cabecera: enlace + velocidad / escala ┬────┐
 *   │                                                   │ S  │
 *   │                  superficie táctil                │ c  │
 *   │                                                   │ r  │
 *   ├ Inicio│Izq│Der│Dibujar│Ctrl+Z│Ctrl+Y│ - │ + ──────┴────┘
 *
 * MOVER (por defecto), como un touchpad (un dedo: el panel es resistivo):
 *   deslizar = mover con aceleración · toque = clic · dos toques = doble
 *   clic · toque + apoyar y mover = arrastrar · franja derecha = scroll.
 * DIBUJAR: el punto donde quedó el cursor es el ANCLA. Cada trazo se coloca
 *   respecto a ella 1:1 (escala fija, sin aceleración): levantar el lápiz
 *   termina el trazo y apoyarlo en otro sitio empieza otro a la distancia
 *   correcta, como en una tableta. Para dibujar en otra zona: salir de
 *   Dibujar, mover el cursor y volver a entrar.
 *
 * Por qué un cursor VIRTUAL enviado en coordenadas absolutas y no un ratón
 * relativo: Windows acelera los movimientos relativos ("Mejorar precisión
 * del puntero") y deformaría las distancias del dibujo. Contrapartida: si
 * se usa el ratón físico, el primer toque devuelve el cursor a su sitio.
 * Se supone un monitor 16:9 (unidades 1920x1080) [Supuesto: otro formato
 * deforma ~6-10 % hasta que se pueda configurar].
 */
#include <Arduino.h>
#include <Preferences.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../hal/display.h"
#include "../hal/touch.h"
#include "../hal/touchcal.h"
#include "../hid/one_euro.h"
#include "../hid/hid.h"
#include "../ui/icons.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int PAD_Y = theme::HEADER_H, BAR_Y = 210;
const int PAD_X0 = 4, SCROLL_X = 284;           /* franja de scroll: x >= 284 */
const int SLOT_W = 40;
const uint32_t TAP_MS = 220, TAPDRAG_MS = 300, SLOP_MS = 120, LABEL_MS = 700;
const float TAP_PX = 5.0f, SLOP_PX = 3.0f, SCROLL_STEP_PX = 7.0f;
const float SCR_W = 1920.0f, SCR_H = 1080.0f;   /* unidades del cursor virtual */
/* Mover: px de pantalla por px del equipo, por nivel (con aceleración). */
const float GAIN[5] = { 1.6f, 2.3f, 3.2f, 4.3f, 5.8f };
const float ACCEL = 1.2f;                       /* hasta x(1 + 2·ACCEL) deprisa */
/* Dibujar: escala FIJA (px de pantalla por px del equipo). */
const float SCALE[5] = { 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };

enum Slot : int8_t { S_NONE = -1, S_HOME = 0, S_LEFT, S_RIGHT, S_DRAW, S_UNDO, S_REDO, S_MINUS, S_PLUS, S_COUNT };
enum Gesture : uint8_t { G_NONE, G_MOVE, G_STROKE, G_SCROLL };

class MouseScreen : public ui::Screen {
public:
    const char* name() const override { return "Mouse"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_MOUSE, 0, 0, 0, 0, 0 };
        events::publish(e);
        loadPrefs();
        pressed_ = S_NONE;
        gesture_ = G_NONE;
        lastTapUp_ = 0;
        drawMode_ = false;
        display::gfx().fillScreen(theme::BG);
        lastLink_ = 0xFF;
        drawHeader();
        drawPad();
        for (int s = 0; s < S_COUNT; s++) drawSlot(s, false);
    }

    void tick(uint32_t now) override {
        if (hid::statusCode() != lastLink_) drawHeader();
        if (labelUntil_ && (int32_t)(now - labelUntil_) >= 0) { labelUntil_ = 0; clearLabel(); }
    }

    void onTouch(const touch::Event& e) override {
        if (e.type == touch::DOWN) {
            int s = slotAt(e.x, e.y);
            if (s != S_NONE) { pressed_ = (int8_t)s; drawSlot(s, true); return; }
            if (e.y >= PAD_Y && e.y < BAR_Y) padDown(e);
        } else if (e.type == touch::MOVE) {
            if (gesture_ != G_NONE) padMove(e);
            else if (pressed_ != S_NONE && slotAt(e.x, e.y) != pressed_) { drawSlot(pressed_, false); pressed_ = S_NONE; }
        } else if (e.type == touch::UP) {
            if (gesture_ != G_NONE) { padUp(e); return; }
            if (pressed_ != S_NONE) {
                int s = pressed_;
                pressed_ = S_NONE;
                drawSlot(s, false);
                if (slotAt(e.x, e.y) == s) act(s);
            }
        }
    }

private:
    int8_t   pressed_ = S_NONE;
    uint8_t  speed_ = 2, scale_ = 2;    /* índices en GAIN / SCALE */
    bool     drawMode_ = false;
    Gesture  gesture_ = G_NONE;
    uint8_t lastLink_ = 0xFF;
    hid::OneEuro fx_, fy_;
    /* Cursor virtual (unidades SCR_W x SCR_H); persiste entre visitas. */
    float    vx_ = SCR_W / 2, vy_ = SCR_H / 2;
    /* Ancla del dibujo: cursor (ax, ay) ↔ primer apoyo del dedo (f0x, f0y). */
    float    ax_ = 0, ay_ = 0, f0x_ = 0, f0y_ = 0;
    bool     anchorSet_ = false;
    float    px_ = 0, py_ = 0, x0_ = 0, y0_ = 0, travel_ = 0, scrollAcc_ = 0;
    uint32_t t0_ = 0, tPrev_ = 0, lastTapUp_ = 0, labelUntil_ = 0;
    bool     moving_ = false, tapDrag_ = false;
    int      inkX_ = 0, inkY_ = 0;

    /* ── Preferencias ── */
    void loadPrefs() {
        Preferences p;
        if (p.begin(NVS_NAMESPACE, true)) { speed_ = p.getUChar("msens", 2); scale_ = p.getUChar("mscale", 2); p.end(); }
        if (speed_ > 4) speed_ = 2;
        if (scale_ > 4) scale_ = 2;
    }
    void savePrefs() {
        Preferences p;
        if (p.begin(NVS_NAMESPACE, false)) { p.putUChar("msens", speed_); p.putUChar("mscale", scale_); p.end(); }
    }

    /* ── Interfaz ── */
    static int slotAt(int x, int y) {
        if (y < BAR_Y) return S_NONE;
        int s = x / SLOT_W;
        return s >= 0 && s < S_COUNT ? s : S_NONE;
    }

    void drawHeader() {
        lastLink_ = hid::statusCode();
        char b[40];
        if (drawMode_) snprintf(b, sizeof(b), "Dibujo anclado  |  escala x%.1f", SCALE[scale_]);
        else snprintf(b, sizeof(b), "%s  |  vel %u", hid::statusName(), speed_ + 1);
        uint16_t c = !hid::ready() ? theme::WARN : drawMode_ ? theme::ACCENT : theme::OK;
        ui::header(drawMode_ ? "Dibujar" : "Mouse", b, c);
    }

    void drawPad() {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, PAD_Y, SCREEN_W, BAR_Y - PAD_Y, theme::BG);
        g.fillRoundRect(PAD_X0, PAD_Y + 4, SCROLL_X - 8, BAR_Y - PAD_Y - 8, 12, drawMode_ ? theme::CANVAS : theme::SURFACE);
        if (drawMode_) g.drawRoundRect(PAD_X0, PAD_Y + 4, SCROLL_X - 8, BAR_Y - PAD_Y - 8, 12, theme::ACCENT);
        g.fillRoundRect(SCROLL_X, PAD_Y + 4, SCREEN_W - SCROLL_X - 4, BAR_Y - PAD_Y - 8, 12, theme::SURFACE2);
        const int cx = (SCROLL_X + SCREEN_W - 4) / 2;
        g.fillTriangle(cx - 6, PAD_Y + 26, cx + 6, PAD_Y + 26, cx, PAD_Y + 18, theme::TEXT_DIM);
        g.fillTriangle(cx - 6, BAR_Y - 26, cx + 6, BAR_Y - 26, cx, BAR_Y - 18, theme::TEXT_DIM);
        for (int y = PAD_Y + 40; y < BAR_Y - 40; y += 8) g.fillRect(cx - 1, y, 2, 4, theme::BORDER);
        if (drawMode_) {
            ui::textCentered(ui::SMALL, SCROLL_X / 2, PAD_Y + 20, theme::TEXT_DIM, "Cada trazo parte del punto del cursor");
            ui::textCentered(ui::SMALL, SCROLL_X / 2, PAD_Y + 32, theme::BORDER, "Levanta el lapiz = fin del trazo");
        } else {
            ui::textCentered(ui::BODY, SCROLL_X / 2, PAD_Y + 82, theme::TEXT_DIM, "Desliza para mover");
            ui::textCentered(ui::SMALL, SCROLL_X / 2, PAD_Y + 102, theme::BORDER, "Toque = clic  |  Dibujar = trazar desde aqui");
        }
    }

    void drawSlot(int s, bool pressed) {
        Adafruit_ILI9341& g = display::gfx();
        const int x = s * SLOT_W + 2, y = BAR_Y + 2, w = SLOT_W - 4, h = 26;
        const int cx = s * SLOT_W + SLOT_W / 2, cy = BAR_Y + 15;
        bool active = s == S_DRAW && drawMode_;
        uint16_t bg = active ? (pressed ? theme::ACCENT_D : theme::ACCENT) : (pressed ? theme::SURFACE2 : theme::SURFACE);
        uint16_t fg = active ? theme::INK : theme::TEXT;
        uint8_t lvl = drawMode_ ? scale_ : speed_;
        if ((s == S_MINUS && lvl == 0) || (s == S_PLUS && lvl == 4)) fg = theme::BORDER;
        g.fillRect(s * SLOT_W, BAR_Y, SLOT_W, SCREEN_H - BAR_Y, theme::BG);
        g.fillRoundRect(x, y, w, h, 6, bg);
        switch (s) {
            case S_HOME:  ui::icon(ui::ICON_HOME, cx, cy, fg, bg); break;
            case S_LEFT:  ui::icon(ui::ICON_LCLICK, cx, cy, fg, bg); break;
            case S_RIGHT: ui::icon(ui::ICON_RCLICK, cx, cy, fg, bg); break;
            case S_DRAW:  ui::icon(ui::ICON_PEN, cx, cy, fg, bg); break;
            case S_UNDO:  ui::icon(ui::ICON_UNDO, cx, cy, fg, bg); break;
            case S_REDO:  ui::icon(ui::ICON_REDO, cx, cy, fg, bg); break;
            case S_MINUS: g.fillRect(cx - 7, cy - 1, 14, 3, fg); break;
            case S_PLUS:  g.fillRect(cx - 7, cy - 1, 14, 3, fg); g.fillRect(cx - 1, cy - 7, 3, 14, fg); break;
        }
    }

    /* Indicador de la acción en curso (requisito: ver qué se ejecuta). */
    void label(MouseAction a) {
        static const char* const NAMES[] = { "", "Clic", "Doble clic", "Clic derecho", "Arrastrando", "Scroll arriba",
                                             "Scroll abajo", "Ancla fijada", "Mover", "Ctrl+Z", "Ctrl+Y", "Soltado" };
        events::Event e = { events::MOUSE_ACTION, a, 0, 0, 0, 0, 0 };
        events::publish(e);
        const char* s = NAMES[a];
        Adafruit_ILI9341& g = display::gfx();
        clearLabel();
        int w = ui::textWidth(ui::BODY_BOLD, s) + 20;
        g.fillRoundRect(12, BAR_Y - 38, w, 24, 12, theme::ACCENT);
        ui::text(ui::BODY_BOLD, 22, BAR_Y - 21, theme::INK, s);
        labelUntil_ = millis() + LABEL_MS;
    }
    void clearLabel() {
        display::gfx().fillRect(12, BAR_Y - 38, SCROLL_X - 24, 24, drawMode_ ? theme::CANVAS : theme::SURFACE);
    }

    /* ── Cursor virtual → HID ── */
    void sendCursor() {
        if (vx_ < 0) vx_ = 0; else if (vx_ > SCR_W - 1) vx_ = SCR_W - 1;
        if (vy_ < 0) vy_ = 0; else if (vy_ > SCR_H - 1) vy_ = SCR_H - 1;
        hid::pointerTo(vx_ / (SCR_W - 1), vy_ / (SCR_H - 1));
        /* Modo celular (puntero relativo): el cursor del celular no está en
         * el borde aunque el virtual sí; se re-centra sin mover nada. En
         * Dibujar no, porque ahí la posición sale del ancla. */
        const float E = 300;
        if (!drawMode_ && hid::pointerIsRelative() &&
            (vx_ < E || vx_ > SCR_W - 1 - E || vy_ < E || vy_ > SCR_H - 1 - E)) {
            vx_ = SCR_W / 2;
            vy_ = SCR_H / 2;
            hid::rebasePointer(0.5f, 0.5f);
        }
    }

    /* ── Botones ── */
    void act(int s) {
        switch (s) {
            case S_HOME:  hid::buttons(0); ui::go(homeScreen()); return;
            case S_LEFT:  sendCursor(); hid::click(hid::BTN_LEFT);  label(MA_CLICK); return;
            case S_RIGHT: sendCursor(); hid::click(hid::BTN_RIGHT); label(MA_RIGHT); return;
            case S_DRAW:
                drawMode_ = !drawMode_;
                hid::buttons(0);
                anchorSet_ = false;
                ax_ = vx_; ay_ = vy_;              /* el ancla es donde quedó el cursor */
                drawHeader();
                drawPad();
                for (int k = 0; k < S_COUNT; k++) drawSlot(k, false);
                label(drawMode_ ? MA_ANCHOR : MA_MOVE_MODE);
                return;
            case S_UNDO: hid::shortcut(hid::MOD_CTRL, 'z'); label(MA_UNDO); return;
            case S_REDO: hid::shortcut(hid::MOD_CTRL, 'y'); label(MA_REDO); return;
            case S_MINUS:
            case S_PLUS: {
                uint8_t& lvl = drawMode_ ? scale_ : speed_;
                if (s == S_MINUS && lvl > 0) lvl--;
                if (s == S_PLUS && lvl < 4) lvl++;
                savePrefs();
                drawHeader();
                drawSlot(S_MINUS, false); drawSlot(S_PLUS, false);
                return;
            }
        }
    }

    /* ── Gestos ── */
    static void pos(const touch::Event& e, float* x, float* y) {
        touchcal::apply(touch::calibration(), e.rawX, e.rawY, x, y);
    }

    void filterSetup(float minCutoff, float beta) {
        fx_.reset(); fy_.reset();
        fx_.minCutoff = fy_.minCutoff = minCutoff;
        fx_.beta = fy_.beta = beta;
    }

    void ink(int x, int y, bool start) {
        if (x < PAD_X0 + 2) x = PAD_X0 + 2;
        if (x > SCROLL_X - 7) x = SCROLL_X - 7;
        if (y < PAD_Y + 6) y = PAD_Y + 6;
        if (y > BAR_Y - 7) y = BAR_Y - 7;
        if (!start) {
            Adafruit_ILI9341& g = display::gfx();
            g.drawLine(inkX_, inkY_, x, y, theme::INK);
            g.drawLine(inkX_ + 1, inkY_, x + 1, y, theme::INK);
        }
        inkX_ = x; inkY_ = y;
    }

    void padDown(const touch::Event& e) {
        float x, y;
        pos(e, &x, &y);
        t0_ = tPrev_ = e.ms;
        travel_ = 0; scrollAcc_ = 0;
        moving_ = false;
        tapDrag_ = false;
        if (e.x >= SCROLL_X) {
            filterSetup(3.0f, 0.08f);
            px_ = x0_ = fx_.filter(x, e.ms); py_ = y0_ = fy_.filter(y, e.ms);
            gesture_ = G_SCROLL;
            return;
        }
        if (drawMode_) {
            /* Trazo anclado: llevar el cursor a su sitio SIN clic y pulsar. */
            filterSetup(2.0f, 0.05f);
            x = fx_.filter(x, e.ms); y = fy_.filter(y, e.ms);
            if (!anchorSet_) { f0x_ = x; f0y_ = y; anchorSet_ = true; }
            vx_ = ax_ + (x - f0x_) * SCALE[scale_];
            vy_ = ay_ + (y - f0y_) * SCALE[scale_];
            sendCursor();
            hid::buttons(hid::BTN_LEFT);
            ink((int)x, (int)y, true);
            gesture_ = G_STROKE;
            return;
        }
        filterSetup(3.0f, 0.08f);
        px_ = x0_ = fx_.filter(x, e.ms);
        py_ = y0_ = fy_.filter(y, e.ms);
        /* Apoyar justo después de un toque = arrastrar (el toque ya hizo clic). */
        if (lastTapUp_ && e.ms - lastTapUp_ <= TAPDRAG_MS) {
            tapDrag_ = true;
            sendCursor();
            hid::buttons(hid::BTN_LEFT);
        }
        gesture_ = G_MOVE;
    }

    void padMove(const touch::Event& e) {
        float x, y;
        pos(e, &x, &y);
        x = fx_.filter(x, e.ms);
        y = fy_.filter(y, e.ms);

        if (gesture_ == G_STROKE) {
            vx_ = ax_ + (x - f0x_) * SCALE[scale_];
            vy_ = ay_ + (y - f0y_) * SCALE[scale_];
            sendCursor();
            ink((int)x, (int)y, false);
            return;
        }
        float dx = x - px_, dy = y - py_;
        float dt = (e.ms - tPrev_) / 1000.0f;
        px_ = x; py_ = y; tPrev_ = e.ms;
        float d0 = hypotf(x - x0_, y - y0_);
        if (d0 > travel_) travel_ = d0;

        if (gesture_ == G_SCROLL) {
            scrollAcc_ += dy;
            int8_t w = 0;
            while (scrollAcc_ >= SCROLL_STEP_PX)  { scrollAcc_ -= SCROLL_STEP_PX; w--; }   /* dedo abajo = bajar */
            while (scrollAcc_ <= -SCROLL_STEP_PX) { scrollAcc_ += SCROLL_STEP_PX; w++; }
            if (w) {
                hid::wheel(w);
                if (!labelUntil_) label(w < 0 ? MA_SCROLL_DOWN : MA_SCROLL_UP);
                else labelUntil_ = millis() + LABEL_MS;
            }
            return;
        }
        /* Zona muerta del toque: nada se mueve hasta pasarla. */
        if (!moving_) {
            if (travel_ < SLOP_PX && e.ms - t0_ < SLOP_MS) return;
            moving_ = true;
            if (tapDrag_) label(MA_DRAG);
        }
        float v = dt > 0 ? hypotf(dx, dy) / dt : 0;     /* px del equipo por segundo */
        float k = (v - 30.0f) / 250.0f;
        if (k < 0) k = 0;
        if (k > 2) k = 2;
        float gain = GAIN[speed_] * (1.0f + ACCEL * k);
        vx_ += dx * gain;
        vy_ += dy * gain;
        sendCursor();
    }

    void padUp(const touch::Event& e) {
        Gesture g = gesture_;
        gesture_ = G_NONE;
        if (g == G_SCROLL) return;
        if (g == G_STROKE) { hid::buttons(0); return; }   /* levantar = fin del trazo */
        bool tap = (e.ms - t0_) <= TAP_MS && travel_ <= TAP_PX;
        if (tapDrag_) {
            hid::buttons(0);
            label(tap ? MA_DOUBLE : MA_RELEASED);
            lastTapUp_ = 0;
            return;
        }
        if (tap) {
            sendCursor();
            hid::click(hid::BTN_LEFT);
            label(MA_CLICK);
            lastTapUp_ = e.ms;
        } else {
            lastTapUp_ = 0;
        }
    }
};

MouseScreen s_mouse;

} /* namespace */

ui::Screen* mouseScreen() { return &s_mouse; }

} /* namespace app */
