#ifndef RECORD_FAVORITE_H
#define RECORD_FAVORITE_H
#include <stdbool.h>

void record_favorite_started(const char* filename);
const char* record_favorite_last(void);
bool record_favorite_starred(void);
bool record_favorite_toggle(void);
bool record_favorite_mark_kill(double cutoff);
#endif
