#ifndef DISPLAY_TIMING_H
#define DISPLAY_TIMING_H

#ifdef _WIN32
#include <windows.h>

// The MinGW bundle does not ship d3dkmthk.h. These are the Windows SDK
// layouts for OpenAdapterFromGdiDisplayName, GetScanLine and CloseAdapter.
typedef struct { WCHAR name[32]; UINT adapter; LUID luid; UINT source; } display_open;
typedef struct { UINT adapter, source; BOOLEAN blank; UINT line; } display_line;
typedef LONG (WINAPI *display_open_fn)(display_open*);
typedef LONG (WINAPI *display_line_fn)(display_line*);
typedef LONG (WINAPI *display_close_fn)(UINT*);

typedef struct {
  HMONITOR monitor;
  UINT adapter, source, height;
  display_line_fn read;
  display_close_fn close;
} display_timing;

static inline void display_timing_close(display_timing* s) {
  if (s->adapter) s->close(&s->adapter);
  *s = (display_timing){0};
}

static inline void display_timing_open(display_timing* s, HMONITOR monitor) {
  display_timing_close(s);
  s->monitor = monitor;
  MONITORINFOEXW info = {.cbSize=sizeof(info)};
  DEVMODEW mode = {.dmSize=sizeof(mode)};
  if (!GetMonitorInfoW(monitor, (MONITORINFO*)&info) ||
      !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) ||
      (mode.dmDisplayFrequency != 59 && mode.dmDisplayFrequency != 60) ||
      !mode.dmPelsHeight || (mode.dmDisplayFlags & DM_INTERLACED)) return;
  HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
  if (!gdi) return;
  display_open_fn open_adapter = (display_open_fn)GetProcAddress(gdi,"D3DKMTOpenAdapterFromGdiDisplayName");
  s->read = (display_line_fn)GetProcAddress(gdi,"D3DKMTGetScanLine");
  s->close = (display_close_fn)GetProcAddress(gdi,"D3DKMTCloseAdapter");
  if (!open_adapter || !s->read || !s->close) return;
  display_open request = {0};
  lstrcpynW(request.name, info.szDevice, 32);
  if (open_adapter(&request) < 0) return;
  s->adapter = request.adapter;
  s->source = request.source;
  s->height = mode.dmPelsHeight;
}

// Sample without waiting for vblank. Do not use an old display after a move.
static inline double display_lead_ms(display_timing* s, HMONITOR monitor, UINT height) {
  if (monitor != s->monitor) display_timing_open(s, monitor);
  if (!s->adapter || height != s->height) return 0;
  display_line sample = {.adapter=s->adapter, .source=s->source};
  if (s->read(&sample) < 0) {
    display_timing_close(s);
    s->monitor = monitor;
    return 0;
  }
  if (sample.blank || sample.line >= height) return 0;
  return (1000.0/60) * (height - sample.line) / height;
}
#endif
#endif
