#ifndef REPLAY_APPEARANCE_H
#define REPLAY_APPEARANCE_H
#include "user_settings.h"
#include <stddef.h>
#include <stdint.h>
#define APPEARANCE_MAX 2048
size_t appearance_capture(const user_settings* settings, uint8_t* out);
bool appearance_receive(user_settings* settings, const uint8_t* packet, size_t size);
void appearance_restore(user_settings* settings);
bool appearance_active(void);
bool appearance_hide_board(void);
bool appearance_hide_duel(void);
void appearance_record(const user_settings* settings);
#endif
