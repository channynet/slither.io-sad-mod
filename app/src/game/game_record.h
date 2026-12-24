#ifndef GAME_RECORD_H
#define GAME_RECORD_H
// Every game on a public server is written to recordings/<date>-<time>.slrec (next to the
// program), so it can be replayed later on the private server (slither-server/runtime/game_record.py).
// What is kept is what this client decoded from the server, snake by snake, with the time it
// arrived: snakes appearing (with their body, name and skin), new head points, the tail
// shrinking, length fraction, direction and speed, snakes leaving or dying, and visible map food.
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
struct game_data; struct snake;

// File layout (little-endian): "SLREC1\0\0", u16 address length, address, f64 unix time, then
// records: u8 type, f32 seconds since the file was opened, and the fields below.
enum {
  REC_SETUP = 1,  // u8 protocol, f32 grd, msl, cst, nsp1, nsp2, nsp3, mamu, mamu2, spangdv
  REC_ADD = 2,    // u16 id, u8 me, f32 ang, wang, sp, fam, u8 cv, u8 accessory,
                  // u8 name length + name, u8 skin length + skin code as sent, u16 n + n * (f32 x, f32 y) tail first
  REC_MOVE = 3,   // u16 id, u8 grew, f32 x, y, fam   (a new head point; without grew the oldest point goes)
  REC_TAIL = 4,   // u16 id, f32 fam   (the oldest point goes)
  REC_FAM = 5,    // u16 id, f32 fam
  REC_TURN = 6,   // u16 id, u8 dir, f32 ang, wang, sp
  REC_GONE = 7,   // u16 id, u8 killed, u8 by me (its head was at our body when it died)
  REC_EYE = 8,    // u16 id, f32 eang   (our own snake's pupils look this way: where the mouse is, not sent by the server)
  REC_END = 9,    // nothing more
  REC_KILL = 10,  // u8 n: the server counted n more kills for our snake (its 'k' notice; n 0 right
                  // after SETUP: this client writes them). Who died is judged by the reader.
  REC_BOARD = 11, // u16 mscps, u16 packet length, original 'l' leaderboard packet
  REC_APPEARANCE = 12, // u16 length + AP1 visual snapshot
  REC_FOOD_MAP = 13, // u16 sector width, present even when no map food was visible
  REC_FOOD = 14, // u16 length + F sector batch, full f spawn, c/< removal or w sector unload
};

void game_record_begin(struct game_data* g, const char* address);   // our own snake has just appeared
void game_record_add(const struct snake* o, bool me, const uint8_t* skin, int skin_len);
void game_record_move(const struct snake* o, bool grew);
void game_record_tail(const struct snake* o);
void game_record_fam(const struct snake* o);
void game_record_turn(const struct snake* o);
void game_record_eye(const struct snake* o);                         // our own snake, when its pupils turn
void game_record_gone(struct game_data* g, const struct snake* o, bool killed);
void game_record_kill(int n);                                         // the server counted n more kills of ours
void game_record_board(const struct game_data* g, const uint8_t* packet, int length);
void game_record_food(const uint8_t* packet, int length);
// The link closed. Our death (REC_GONE of our snake) does not end it: the snakes the server
// still sends after it are recorded too, for as long as it sends them.
void game_record_end(void);
void game_record_appearance(const uint8_t* data, size_t size);
bool game_record_active(void);
int game_record_star_latest_kill(void); // 1 saved/already saved, 0 no kill, -1 save failed
// Private servers (this machine, a local network, a tunnel to one) are not recorded: the replay server is one.
bool game_record_public_address(const char* address);
#endif
