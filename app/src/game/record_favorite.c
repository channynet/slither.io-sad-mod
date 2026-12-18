#include "record_favorite.h"
#include "../platform/compat.h"
#include "../external/quickjs-ng/quickjs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static char last[96];
static bool initialized, legacy_star;

static bool valid_name(const char* name) {
  size_t n = strlen(name);
  return n > 6 && n < sizeof(last) && !strchr(name, '/') && !strchr(name, '\\') &&
         !strcmp(name + n - 6, ".slrec");
}

// Legacy stars stay in marks.json. A per-record override avoids racing the GUI's memos/kills.
static bool read_legacy_star(void) {
  FILE* f = fopen("recordings/marks.json", "rb");
  if (!f) return false;
  if (fseek(f, 0, SEEK_END)) { fclose(f); return false; }
  long size = ftell(f);
  if (size < 0 || size > 64 * 1024 * 1024) { fclose(f); return false; }
  rewind(f);
  char* data = malloc((size_t)size + 1);
  if (!data) { fclose(f); return false; }
  size_t n = fread(data, 1, (size_t)size, f);
  fclose(f); data[n] = 0;
  bool star = false;
  JSRuntime* runtime = JS_NewRuntime();
  JSContext* ctx = runtime ? JS_NewContext(runtime) : NULL;
  if (ctx) {
    JSValue root = JS_ParseJSON(ctx, data, n, "marks.json");
    if (!JS_IsException(root) && JS_IsObject(root)) {
      JSValue mark = JS_GetPropertyStr(ctx, root, last);
      if (JS_IsObject(mark)) {
        JSValue value = JS_GetPropertyStr(ctx, mark, "star");
        star = JS_ToBool(ctx, value) == 1;
        JS_FreeValue(ctx, value);
      }
      JS_FreeValue(ctx, mark);
    }
    JS_FreeValue(ctx, root);
    JS_FreeContext(ctx);
  }
  if (runtime) JS_FreeRuntime(runtime);
  free(data);
  return star;
}

void record_favorite_started(const char* filename) {
  if (!valid_name(filename)) return;
  snprintf(last, sizeof(last), "%s", filename);
  initialized = true;
  legacy_star = false;
}

const char* record_favorite_last(void) {
  if (!initialized) {
    initialized = true;
    WIN32_FIND_DATAA entry;
    HANDLE search = FindFirstFileA("recordings/*.slrec", &entry);
    if (search != INVALID_HANDLE_VALUE) {
      do {
        if (valid_name(entry.cFileName) && strcmp(entry.cFileName, last) > 0)
          snprintf(last, sizeof(last), "%s", entry.cFileName);
      } while (FindNextFileA(search, &entry));
      FindClose(search);
    }
    if (*last) legacy_star = read_legacy_star();
  }
  return last;
}

bool record_favorite_starred(void) {
  if (!*record_favorite_last()) return false;
  char path[180];
  snprintf(path, sizeof(path), "recordings/stars/%s.star", last);
  FILE* f = fopen(path, "rb");
  if (!f) return legacy_star;
  int value = fgetc(f), end = fgetc(f); fclose(f);
  if (end != EOF) return legacy_star;
  return value == '1' || (value != '0' && legacy_star);
}

bool record_favorite_toggle(void) {
  if (!*record_favorite_last()) return false;
  bool star = !record_favorite_starred();
  CreateDirectoryA("recordings", NULL);
  CreateDirectoryA("recordings/stars", NULL);
  char path[180], temporary[220];
  snprintf(path, sizeof(path), "recordings/stars/%s.star", last);
  snprintf(temporary, sizeof(temporary), "%s.%lu.tmp", path, (unsigned long)GetCurrentProcessId());
  FILE* f = fopen(temporary, "wb");
  if (!f) return false;
  bool ok = fputc(star ? '1' : '0', f) != EOF;
  if (fclose(f)) ok = false;
  if (ok) ok = MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
  if (!ok) remove(temporary);
  return ok;
}

// A cutoff selects the last eligible kill in the recording, using the reader's normal rules.
bool record_favorite_mark_kill(double cutoff) {
  if (!*last || !isfinite(cutoff) || cutoff < 0) return false;
  CreateDirectoryA("recordings", NULL);
  CreateDirectoryA("recordings/kill-stars", NULL);
  char path[200];
  snprintf(path, sizeof(path), "recordings/kill-stars/%s.kills", last);
  FILE* f = fopen(path, "ab");
  if (!f) return false;
  // The leading newline isolates any partial line left by a failed earlier write.
  bool ok = fprintf(f, "\nK %.9f *\n", cutoff) > 0;
  if (fclose(f)) ok = false;
  return ok;
}
