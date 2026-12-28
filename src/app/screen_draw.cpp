/*
 * screen_draw.cpp — Modo 1: libreta de escritura y dibujo.
 *
 *   ┌──────────────── cabecera 28 px (herramienta, memoria) ────────────────┐
 *   │                                                                      │
 *   │                     lienzo 320 x 172 (PSRAM)                         │
 *   │                                                                      │
 *   ├─ Inicio │ Lápiz │ Goma │ Color │ Grosor │ Deshacer │ Rehacer │ Limpiar ┤
 *   └──────────────────── barra de 8 botones de 40 px ─────────────────────┘
 *
 * Color y grosor abren un panel flotante sobre el lienzo; tocar fuera lo
 * cierra sin dibujar. Al cerrarlo se repone lo que tapaba desde el lienzo
 * sombra. Limpiar se puede deshacer, por eso no pide confirmación.
 * El dibujo se guarda solo, 3 s después del último cambio y al salir.
 */
#include <Arduino.h>
#include "screens.h"
#include "../config.h"
#include "../core/events.h"
#include "../core/log.h"
#include "../draw/engine.h"
#include "../hal/display.h"
#include "../ui/icons.h"
#include "../ui/theme.h"
#include "../ui/widgets.h"

namespace app {
namespace {

const int CANVAS_Y = theme::HEADER_H;                 /* 28  */
const int BAR_Y = CANVAS_Y + draw::CANVAS_H;          /* 200 */
const int SLOT_W = 40;
const uint32_t AUTOSAVE_MS = 3000;

enum Slot : int8_t { S_NONE = -1, S_HOME = 0, S_PEN, S_ERASER, S_COLOR, S_WIDTH, S_UNDO, S_REDO, S_CLEAR, S_COUNT };
enum Panel : uint8_t { P_NONE = 0, P_COLOR, P_WIDTH };

/* Panel de color: 2 filas x 5 muestras. Panel de grosor: 1 fila x 5. */
struct Box { int16_t x, y, w, h; bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };
const Box COLOR_BOX = { 7, 96, 306, 100 };
const Box WIDTH_BOX = { 47, 136, 226, 56 };

int colorCx(int k) { return 44 + (k % 5) * 58; }
int colorCy(int k) { return 126 + (k / 5) * 48; }
int widthCx(int k) { return 76 + k * 42; }
const int WIDTH_CY = 164;

class DrawScreen : public ui::Screen {
public:
    const char* name() const override { return "Dibujo"; }

    void enter() override {
        events::Event e = { events::MODE_CHANGE, MODE_DRAW, 0, 0, 0, 0, 0 };
        events::publish(e);
        panel_ = P_NONE;
        pressed_ = S_NONE;
        swallow_ = false;
        option_ = -1;
        wasFull_ = false;
        display::gfx().fillScreen(theme::BG);
        drawHeader();
        if (draw::ready()) draw::blitAll(0, CANVAS_Y);
        else ui::textCentered(ui::BODY, SCREEN_W / 2, 110, theme::ERR, "Sin memoria para el lienzo");
        drawToolbar();
        (void)draw::takeDirty();
        seenRev_ = draw::revision();
    }

    void onTouch(const touch::Event& e) override {
        if (!draw::ready()) { if (e.type == touch::UP && slotAt(e.x, e.y) == S_HOME) ui::go(homeScreen()); return; }
        switch (e.type) {
            case touch::DOWN: onDown(e); break;
            case touch::MOVE: onMove(e); break;
            case touch::UP:   onUp(e);   break;
            default: break;
        }
        flush();
    }

    void tick(uint32_t now) override {
        if (draw::revision() != seenRev_ && !draw::drawing() && pressed_ == S_NONE) syncRemote();
        if (draw::full() != wasFull_) { wasFull_ = draw::full(); drawHeader(); }
        if (draw::dirtySinceSave() && !draw::drawing() && panel_ == P_NONE &&
            now - draw::lastChangeMs() >= AUTOSAVE_MS) {
            draw::save();
        }
    }

private:
    Panel  panel_ = P_NONE;
    int8_t pressed_ = S_NONE;
    int8_t option_ = -1;          /* opción del panel bajo el dedo */
    bool   swallow_ = false;      /* toque que cerró un panel: se ignora hasta UP */
    bool   wasFull_ = false;
    uint32_t seenRev_ = 0;        /* revisión del motor ya pintada */

    /* ── Dibujo de la interfaz ── */
    static int slotAt(int x, int y) {
        if (y < BAR_Y) return S_NONE;
        int s = x / SLOT_W;
        return s >= 0 && s < S_COUNT ? s : S_NONE;
    }

    void drawHeader() {
        const draw::ToolState& t = draw::tools();
        const draw::StrokeLog& lg = draw::strokes();
        char b[40];
        uint16_t c = theme::TEXT_DIM;
        if (!draw::ready()) { snprintf(b, sizeof(b), "SIN MEMORIA"); c = theme::ERR; }
        else if (draw::full()) { snprintf(b, sizeof(b), "MEMORIA LLENA: limpia"); c = theme::ERR; }
        else {
            unsigned pct = (unsigned)(lg.pointsUsed() * 100UL / lg.pointCapacity());
            if (t.tool == draw::TOOL_ERASER) snprintf(b, sizeof(b), "Goma %u px  |  %u%%", t.eraserWidth, pct);
            else snprintf(b, sizeof(b), "Lapiz %u px  |  %u%%", t.width, pct);
            if (pct >= 90) c = theme::WARN;
        }
        ui::header("Dibujo", b, c);
    }

    bool slotEnabled(int s) const {
        const draw::StrokeLog& lg = draw::strokes();
        if (s == S_UNDO) return lg.canUndo();
        if (s == S_REDO) return lg.canRedo();
        if (s == S_CLEAR) return !lg.empty();
        return true;
    }

    void drawSlot(int s, bool pressed) {
        Adafruit_ILI9341& g = display::gfx();
        const draw::ToolState& t = draw::tools();
        const int x = s * SLOT_W + 2, y = BAR_Y + 3, w = SLOT_W - 4, h = 34;
        const int cx = s * SLOT_W + SLOT_W / 2, cy = BAR_Y + 20;
        bool active = (s == S_PEN && t.tool == draw::TOOL_PEN) || (s == S_ERASER && t.tool == draw::TOOL_ERASER) ||
                      (s == S_COLOR && panel_ == P_COLOR) || (s == S_WIDTH && panel_ == P_WIDTH);
        uint16_t bg = active ? (pressed ? theme::ACCENT_D : theme::ACCENT) : (pressed ? theme::SURFACE2 : theme::SURFACE);
        uint16_t fg = active ? theme::INK : slotEnabled(s) ? theme::TEXT : theme::BORDER;
        g.fillRoundRect(x, y, w, h, theme::RADIUS, bg);
        switch (s) {
            case S_HOME:   ui::icon(ui::ICON_HOME, cx, cy, fg, bg); break;
            case S_PEN:    ui::icon(ui::ICON_PEN, cx, cy, fg, bg); break;
            case S_ERASER: ui::icon(ui::ICON_ERASER, cx, cy, fg, bg); break;
            case S_UNDO:   ui::icon(ui::ICON_UNDO, cx, cy, fg, bg); break;
            case S_REDO:   ui::icon(ui::ICON_REDO, cx, cy, fg, bg); break;
            case S_CLEAR:  ui::icon(ui::ICON_TRASH, cx, cy, fg, bg); break;
            case S_COLOR:
                g.fillCircle(cx, cy, 8, theme::rgb24(t.rgb));
                g.drawCircle(cx, cy, 10, active ? theme::INK : theme::BORDER);
                break;
            case S_WIDTH: {
                int wv = t.tool == draw::TOOL_ERASER ? t.eraserWidth : t.width;
                g.drawCircle(cx, cy, 10, active ? theme::INK : theme::BORDER);
                g.fillCircle(cx, cy, wv / 2 > 7 ? 7 : wv / 2, fg);
                break;
            }
        }
    }

    void drawToolbar() {
        Adafruit_ILI9341& g = display::gfx();
        g.fillRect(0, BAR_Y, SCREEN_W, SCREEN_H - BAR_Y, theme::SURFACE);
        g.drawFastHLine(0, BAR_Y, SCREEN_W, theme::BORDER);
        for (int s = 0; s < S_COUNT; s++) drawSlot(s, false);
    }

    void drawPanel() {
        Adafruit_ILI9341& g = display::gfx();
        const draw::ToolState& t = draw::tools();
        const Box& b = panel_ == P_COLOR ? COLOR_BOX : WIDTH_BOX;
        g.fillRoundRect(b.x, b.y, b.w, b.h, 12, theme::SURFACE);
        g.drawRoundRect(b.x, b.y, b.w, b.h, 12, theme::BORDER);
        if (panel_ == P_COLOR) {
            for (int k = 0; k < theme::INK_COUNT; k++) drawColorOption(k, theme::INKS[k] == t.rgb);
        } else {
            int cur = t.tool == draw::TOOL_ERASER ? t.eraserWidth : t.width;
            for (int k = 0; k < draw::WIDTH_COUNT; k++) drawWidthOption(k, draw::WIDTHS[k] == cur);
        }
    }

    void drawColorOption(int k, bool sel) {
        Adafruit_ILI9341& g = display::gfx();
        int cx = colorCx(k), cy = colorCy(k);
        g.fillCircle(cx, cy, 21, theme::SURFACE);
        g.fillCircle(cx, cy, 16, theme::rgb24(theme::INKS[k]));
        if (sel) { g.drawCircle(cx, cy, 20, theme::ACCENT); g.drawCircle(cx, cy, 19, theme::ACCENT); }
    }

    void drawWidthOption(int k, bool sel) {
        Adafruit_ILI9341& g = display::gfx();
        int cx = widthCx(k);
        g.fillRoundRect(cx - 19, WIDTH_CY - 19, 38, 38, theme::RADIUS, sel ? theme::ACCENT : theme::SURFACE2);
        int r = draw::WIDTHS[k] / 2;
        if (r < 1) g.drawPixel(cx, WIDTH_CY, theme::INK);
        else g.fillCircle(cx, WIDTH_CY, r, theme::INK);
    }

    void openPanel(Panel p) {
        panel_ = p;
        drawSlot(S_COLOR, false);
        drawSlot(S_WIDTH, false);
        drawPanel();
    }

    void closePanel() {
        const Box& b = panel_ == P_COLOR ? COLOR_BOX : WIDTH_BOX;
        panel_ = P_NONE;
        draw::Rect r;
        r.x0 = b.x; r.x1 = b.x + b.w - 1;
        r.y0 = b.y - CANVAS_Y; r.y1 = b.y + b.h - 1 - CANVAS_Y;
        draw::blit(r, 0, CANVAS_Y);
        drawSlot(S_COLOR, false);
        drawSlot(S_WIDTH, false);
    }

    int panelOptionAt(int x, int y) const {
        if (panel_ == P_COLOR) {
            for (int k = 0; k < theme::INK_COUNT; k++) {
                int dx = x - colorCx(k), dy = y - colorCy(k);
                if (dx * dx + dy * dy <= 24 * 24) return k;
            }
        } else if (panel_ == P_WIDTH) {
            for (int k = 0; k < draw::WIDTH_COUNT; k++)
                if (abs(x - widthCx(k)) <= 21 && abs(y - WIDTH_CY) <= 22) return k;
        }
        return -1;
    }

    /* ── Gestos ── */
    void onDown(const touch::Event& e) {
        if (panel_ != P_NONE) {
            const Box& b = panel_ == P_COLOR ? COLOR_BOX : WIDTH_BOX;
            if (b.contains(e.x, e.y)) option_ = (int8_t)panelOptionAt(e.x, e.y);
            else { closePanel(); swallow_ = true; }
            return;
        }
        int s = slotAt(e.x, e.y);
        if (s != S_NONE) { pressed_ = (int8_t)s; drawSlot(s, true); return; }
        if (e.y >= CANVAS_Y) {
            if (!draw::penDown(e.x, e.y - CANVAS_Y)) drawHeader();     /* lleno: avisar */
        } else {
            swallow_ = true;                                           /* cabecera */
        }
    }

    void onMove(const touch::Event& e) {
        if (draw::drawing()) { draw::penMove(e.x, e.y - CANVAS_Y); return; }
        if (pressed_ != S_NONE && slotAt(e.x, e.y) != pressed_) {
            drawSlot(pressed_, false);
            pressed_ = S_NONE;
        }
    }

    void onUp(const touch::Event& e) {
        if (draw::drawing()) {
            draw::penUp();
            seenRev_ = draw::revision();
            drawHeader();
            drawSlot(S_UNDO, false); drawSlot(S_REDO, false); drawSlot(S_CLEAR, false);
            return;
        }
        if (swallow_) { swallow_ = false; return; }
        if (panel_ != P_NONE) {
            int k = panelOptionAt(e.x, e.y);
            if (k >= 0 && k == option_) choose(k);
            option_ = -1;
            return;
        }
        if (pressed_ != S_NONE) {
            int s = pressed_;
            pressed_ = S_NONE;
            drawSlot(s, false);
            if (slotAt(e.x, e.y) == s) act(s);
        }
    }

    void choose(int k) {
        if (panel_ == P_COLOR) draw::setColor(theme::INKS[k]);
        else draw::setWidth(draw::WIDTHS[k]);
        seenRev_ = draw::revision();
        closePanel();
        drawSlot(S_PEN, false);
        drawSlot(S_ERASER, false);
        drawHeader();
    }

    void act(int s) {
        switch (s) {
            case S_HOME:
                draw::save();
                ui::go(homeScreen());
                return;
            case S_PEN:
            case S_ERASER:
                draw::setTool(s == S_PEN ? draw::TOOL_PEN : draw::TOOL_ERASER);
                seenRev_ = draw::revision();
                drawSlot(S_PEN, false); drawSlot(S_ERASER, false); drawSlot(S_WIDTH, false);
                drawHeader();
                return;
            case S_COLOR: openPanel(P_COLOR); return;
            case S_WIDTH: openPanel(P_WIDTH); return;
            case S_UNDO:  draw::undo();  break;
            case S_REDO:  draw::redo();  break;
            case S_CLEAR: draw::clear(); break;
        }
        seenRev_ = draw::revision();
        flush();
        drawHeader();
        drawSlot(S_UNDO, false); drawSlot(S_REDO, false); drawSlot(S_CLEAR, false);
    }

    /* Un cambio que no vino de esta pantalla (web): repintar lo afectado. */
    void syncRemote() {
        seenRev_ = draw::revision();
        if (panel_ != P_NONE) closePanel();
        flush();
        drawHeader();
        for (int s = 0; s < S_COUNT; s++) drawSlot(s, false);
    }

    /* Lleva a la TFT lo que el motor cambió en el lienzo. */
    void flush() {
        draw::Rect r = draw::takeDirty();
        if (!r.empty()) draw::blit(r, 0, CANVAS_Y);
    }
};

DrawScreen s_draw;

} /* namespace */

ui::Screen* drawScreen() { return &s_draw; }

} /* namespace app */
