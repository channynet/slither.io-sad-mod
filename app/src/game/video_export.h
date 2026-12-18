#ifndef VIDEO_EXPORT_H
#define VIDEO_EXPORT_H
// Video mode (shorts from game recordings, slither-server/runtime/shorts.py). Started with
//   SLITHER_VIDEO_FRAMES=n   frames to make (0 or unset: an ordinary game)
//   SLITHER_VIDEO_FPS=f      frames a second (default 60)
//   SLITHER_VIDEO_SIZE=WxH   the window, borderless and fixed (default 1080x1920)
//   SLITHER_VIDEO_POS=x,y    its top left corner (default 0,0)
//   SLITHER_VIDEO_FFMPEG=... the encoder's command line, raw frames on its input; {W} {H} {PIX}
//                            become the frame size and pixel order (bgra / rgba)
// and SLITHER_AUTOPLAY=the replay server started with --replay-render f. The game's clock then
// runs frame by frame: the client asks for frame k (239 u32 k), waits for its packets and the
// server's '~F' u32 k, draws it at k/f seconds, hands the whole image to the encoder and asks
// for the next. After the last frame it waits for the encoder and quits (exit code 0, or 3).
#include <thermite.h>
#include <stdbool.h>
#include <stdint.h>

bool video_mode(void);
double game_time(void);                 // seconds: the video's clock in video mode, else glfwGetTime
void video_export_setup(tenv* env);     // in tlaunch: the fixed window, no vsync
void video_export_begin(tenv* env);     // first in trender: waits for this frame's packets
void video_export_end(tenv* env);       // after the frame is submitted: the image to the encoder
void video_export_marker(uint32_t k);   // '~F' k arrived
#endif
