#ifndef UI_TOOLTIPS_H
#define UI_TOOLTIPS_H

#include "../user.h"
#include <stdarg.h>

static inline void ui_tooltip_text(const char* format, va_list args) {
  float width = igGetFontSize() * 28.0f;
  float available = igGetMainViewport()->WorkSize.x - 40.0f;
  if(width > available) width = available;
  if(width < 80.0f) width = 80.0f;
  igPushTextWrapPos(igGetCursorPosX() + width);
  igTextV(format, args);
  igPopTextWrapPos();
  igEndTooltip();
}

static inline void ui_set_item_tooltip(const char* format, ...) {
  if(!igBeginItemTooltip()) return;
  va_list args;
  va_start(args, format);
  ui_tooltip_text(format, args);
  va_end(args);
}

static inline void ui_set_tooltip(const char* format, ...) {
  if(!igBeginTooltip()) return;
  va_list args;
  va_start(args, format);
  ui_tooltip_text(format, args);
  va_end(args);
}

#endif
