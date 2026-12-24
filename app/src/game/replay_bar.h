#ifndef REPLAY_BAR_H
#define REPLAY_BAR_H
// Previewing a game recording on the private replay server (slither-server --replay-preview):
// a bar at the bottom of the screen to move through the recording, play and hold it, jump to
// our kills (marked on the bar), mark the stretch to replay and add it to the shorts.
// The server tells the bar where the clip is ('~' 'R', replay_bar_state); the bar asks it
// (241 u8 op u24 arg): 1 seek to arg/100 s, 2 hold, 3 play, 4 play kill arg's scene,
// 5 / 6 the stretch starts / ends at arg/100 s, 7 add the stretch to the shorts, 8 play the stretch
// now (steering the snake clicked in the preview, or our own), 9 back to the preview, 10 playback
// speed arg/100. After the kills '~R' may carry the speed x4 (u8) and each kill's difficulty 0..100.
#include <thermite.h>
#include <stdbool.h>
#include <stdint.h>

void replay_bar_state(const uint8_t* p, int len);   // '~' 'R' without those two bytes
void replay_bar_shorts(const uint8_t* p, int len);  // '~' 'Q' reset flag + whole rows of UTF-8 text
void replay_bar_ranges(const uint8_t* p, int len);  // '~' 'q' pairs of u24 centiseconds for this recording
void replay_bar_notice(const uint8_t* p, int len);  // '~' 'E' without those two bytes: shown for a while
void replay_bar_draw(tenv* env);                     // in the game loop, after the overlay
bool replay_bar_captured(void);                      // the pointer is on the bar (no snake picking)
// Previewing: the playback speed (the game's movement runs this many times as fast); else 1.
struct game_data;
double replay_bar_speed(const struct game_data* g);
#endif
