#include "events.h"

namespace events {

static Listener s_listeners[MAX_LISTENERS] = {};

bool subscribe(Listener fn) {
    if (!fn) return false;
    for (Listener l : s_listeners) if (l == fn) return false;
    for (Listener& l : s_listeners) if (!l) { l = fn; return true; }
    return false;
}

void unsubscribe(Listener fn) {
    for (Listener& l : s_listeners) if (l == fn) l = nullptr;
}

void publish(const Event& e) {
    for (Listener l : s_listeners) if (l) l(e);
}

const char* typeName(Type t) {
    switch (t) {
        case DRAW_START:  return "DRAW_START";
        case DRAW_MOVE:   return "DRAW_MOVE";
        case DRAW_END:    return "DRAW_END";
        case DRAW_CLEAR:  return "DRAW_CLEAR";
        case DRAW_UNDO:   return "DRAW_UNDO";
        case DRAW_REDO:   return "DRAW_REDO";
        case DRAW_INFO:   return "DRAW_INFO";
        case MODE_CHANGE: return "MODE_CHANGE";
        case TOOL_CHANGE: return "TOOL_CHANGE";
        case KEY_PRESS:   return "KEY_PRESS";
        case MOUSE_ACTION: return "MOUSE_ACTION";
    }
    return "?";
}

} /* namespace events */
