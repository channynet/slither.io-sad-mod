#ifndef THREAT_ZOOM_H
#define THREAT_ZOOM_H
#include <stdbool.h>

typedef struct {
  double last_frame, next_scan, manual_until, wide_until;
  float base, target;
  bool active, returning;
  int mode; /* 0 clear, 1 close threat, 2 threats in several directions */
} threat_zoom_state;

struct tenv;
float threat_zoom_update(struct tenv* env);
void threat_zoom_manual(struct tenv* env);
#endif
