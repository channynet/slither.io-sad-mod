/* Settings-only tests have no active game recording. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
bool game_record_active(void) { return false; }
void game_record_appearance(const uint8_t* data, size_t size) { (void)data; (void)size; }
