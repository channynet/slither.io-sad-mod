#include "video_export.h"
#include "../user.h"
#include "../network/server.h"
#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#ifdef _WIN32
#include <windows.h>
#endif

static int frames = -1, fps = 60, width = 1080, height = 1920;
static int next_frame;                    // the frame being drawn / asked for
static long long marker = -1;             // the last '~F' that arrived
static bool started, drawing;
static double clock_base, clock_s;       // the video's clock: frame k at clock_base + k/fps
#ifdef _WIN32
static HANDLE encoder, encoder_in;
#endif

bool video_mode(void) {
  if (frames < 0) {
    const char* v = getenv("SLITHER_VIDEO_FRAMES");
    frames = v ? atoi(v) : 0;
    if (frames < 0) frames = 0;
    v = getenv("SLITHER_VIDEO_FPS");
    if (v) fps = atoi(v);
    if (fps < 1 || fps > 120) fps = 60;
    v = getenv("SLITHER_VIDEO_SIZE");
    if (v && sscanf(v, "%dx%d", &width, &height) != 2) width = 1080, height = 1920;
    if (width < 16 || height < 16 || width > 8192 || height > 8192) width = 1080, height = 1920;
  }
  return frames > 0;
}

// Until the first frame the ordinary clock runs (the connection needs it); then the frames'.
double game_time(void) { return video_mode() && started ? clock_s : glfwGetTime(); }

void video_export_marker(uint32_t k) { marker = k; }

static void quit(int code, const char* why) {
  fprintf(stderr, "video: %s\n", why);
  fflush(stderr);
#ifdef _WIN32
  if (encoder_in) { CloseHandle(encoder_in); encoder_in = NULL; }
  if (encoder) {
    WaitForSingleObject(encoder, INFINITE);
    DWORD out = 1;
    GetExitCodeProcess(encoder, &out);
    if (out && !code) { fprintf(stderr, "video: the encoder failed (exit %lu)\n", out); code = 3; }
    CloseHandle(encoder);
  }
  ExitProcess(code);
#else
  exit(code);
#endif
}

void video_export_setup(tenv* env) {
  if (!video_mode()) return;
  env->config.vsync = false;
  env->config.fullscreen = false;
  env->config.resizable = false;
  env->config.fixed_size[0] = width;
  env->config.fixed_size[1] = height;
  const char* p = getenv("SLITHER_VIDEO_POS");
  if (!p || sscanf(p, "%d,%d", &env->config.fixed_pos[0], &env->config.fixed_pos[1]) != 2)
    env->config.fixed_pos[0] = env->config.fixed_pos[1] = 0;
  env->config.title = "Slither Native - video";
}

static void ask(game_data* g, int k) {
  uint8_t m[5] = {239, (uint8_t)(k >> 24), (uint8_t)(k >> 16), (uint8_t)(k >> 8), (uint8_t)k};
  mg_ws_send(g->connection, m, sizeof(m), WEBSOCKET_OP_BINARY);
}

void video_export_begin(tenv* env) {
  drawing = false;
  if (!video_mode()) return;
  game_data* g = &env->usr->gdata;
  static double next_note;
  if (!started && glfwGetTime() > next_note) {     // waiting to begin: say why, once a second
    next_note = glfwGetTime() + 1;
    fprintf(stderr, "video waiting: screen %d conn %d socket %d snake %d (%s) window %dx%d\n", (int)g->curr_screen,
            (int)g->conn, g->connection != NULL, g->data.snake_id, get_snake(g, g->data.snake_id) ? "here" : "not here",
            env->ctx->size[0], env->ctx->size[1]);
    fflush(stderr);
  }
  if (!started && glfwGetTime() > 60 && g->conn != CONNECTED) quit(3, "could not join the replay server in 60 s");
  if (g->curr_screen != PLAYING || g->conn != CONNECTED || !g->connection || g->closed) {
    if (started) quit(3, "the replay server closed the connection");
    return;                               // still connecting: an ordinary frame, not in the video
  }
  if (!started) {
    static double joined_at = -1;
    if (!get_snake(g, g->data.snake_id)) { joined_at = -1; return; }   // in the game once our own snake is there
    if (joined_at < 0) joined_at = glfwGetTime();
    if (glfwGetTime() - joined_at < 1) return;      // everybody faded in (they stand still meanwhile)
    if (!env->ctx->can_capture) quit(3, "this graphics card cannot copy the image");
    if (env->ctx->size[0] != width || env->ctx->size[1] != height) {
      char why[96];
      snprintf(why, sizeof(why), "the window is %dx%d, not %dx%d", env->ctx->size[0], env->ctx->size[1], width, height);
      quit(3, why);
    }
    fprintf(stderr, "video render: %dx%d, output: %dx%d\n", env->usr->r->size[0], env->usr->r->size[1], width, height);
    if (env->usr->r->size[0] != width || env->usr->r->size[1] != height)
      quit(3, "the video render resolution must match the output resolution");
    clock_base = clock_s = glfwGetTime();
    started = true;
    next_frame = 0;
    ask(g, 0);
  }
  double give_up = glfwGetTime() + 30;
  while (marker < next_frame) {           // the frame's packets, then its marker
    server_poll(env);
    if (g->closed || !g->connection) quit(3, "the replay server closed the connection");
    if (glfwGetTime() > give_up) quit(3, "the replay server did not answer for 30 s");
#ifdef _WIN32
    if (marker < next_frame) SwitchToThread();
#endif
  }
  clock_s = clock_base + (double)next_frame / fps;
  env->ctx->capture_request = true;
  drawing = true;
}

#ifdef _WIN32
// {W} {H} {PIX} in the command line become the frame's width, height and pixel order.
static bool start_encoder(int w, int h, bool bgra) {
  const wchar_t* line = _wgetenv(L"SLITHER_VIDEO_FFMPEG");
  if (!line || !*line) return false;
  static wchar_t cmd[32768];
  wchar_t value[16];
  size_t n = 0;
  for (const wchar_t* c = line; *c && n < 32000; ) {
    const wchar_t* put = NULL;
    if (!wcsncmp(c, L"{W}", 3)) { swprintf(value, 16, L"%d", w); put = value; c += 3; }
    else if (!wcsncmp(c, L"{H}", 3)) { swprintf(value, 16, L"%d", h); put = value; c += 3; }
    else if (!wcsncmp(c, L"{PIX}", 5)) { put = bgra ? L"bgra" : L"rgba"; c += 5; }
    if (put) { while (*put && n < 32000) cmd[n++] = *put++; }
    else cmd[n++] = *c++;
  }
  cmd[n] = 0;
  SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
  HANDLE rd, wr;
  if (!CreatePipe(&rd, &wr, &sa, 8 << 20)) return false;
  SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si = {.cb = sizeof(si), .dwFlags = STARTF_USESTDHANDLES, .hStdInput = rd,
                     .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
  PROCESS_INFORMATION pi;
  if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
    CloseHandle(rd); CloseHandle(wr);
    return false;
  }
  CloseHandle(rd);
  CloseHandle(pi.hThread);
  encoder = pi.hProcess;
  encoder_in = wr;
  return true;
}
#endif

void video_export_end(tenv* env) {
  if (!drawing) return;
  drawing = false;
  tcontext* ctx = env->ctx;
  game_data* g = &env->usr->gdata;
  bool last = next_frame + 1 >= frames;
  if (!last) ask(g, next_frame + 1);      // the server steps on while this image is copied out
  if (!tcontext_capture_wait(ctx) || !ctx->capture_pixels) quit(3, "the image could not be copied");
  int w = ctx->capture_w, h = ctx->capture_h;
#ifdef _WIN32
  if (!encoder && !start_encoder(w, h, ctx->capture_bgra)) quit(3, "the encoder could not be started");
  const unsigned char* p = ctx->capture_pixels;
  size_t left = (size_t)w * h * 4;
  while (left) {
    DWORD wrote = 0, chunk = left > (1u << 24) ? (1u << 24) : (DWORD)left;
    if (!WriteFile(encoder_in, p, chunk, &wrote, NULL) || !wrote) quit(3, "the encoder stopped taking frames");
    p += wrote; left -= wrote;
  }
#endif
  free(ctx->capture_pixels);
  ctx->capture_pixels = NULL;
  ctx->capture_ready = false;
  next_frame++;
  if (next_frame % 60 == 0) { fprintf(stderr, "video: %d/%d frames\n", next_frame, frames); fflush(stderr); }
  if (last) {
    char done[64];
    snprintf(done, sizeof(done), "%d frames done", frames);
    quit(0, done);
  }
}
