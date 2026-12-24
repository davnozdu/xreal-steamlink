/* cc -O2 -w -Wl,-dead_strip -Iihslib/include -Iihslib/src -Iprotobuf-c tests/hevc_fallback.c ihslib/src/ihs_buffer.c -o /tmp/t && /tmp/t 8bit.h265 10bit.h265 */
#define main receiver_main
#include "../src/main.c"
#undef main
#undef NDEBUG
#include <assert.h>
#include "ihs_buffer.h"
static int fail_writes; static size_t written; static unsigned char last[8];
int player_write(struct player *p, const void *d, size_t n) {
    (void)p; if (fail_writes) return -1;
    written += n; if (n <= 8) memcpy(last, d, n); return 0;
}
int player_restart(struct player *p) { (void)p; return 0; }
int main(int argc, char **argv) {
    static unsigned char b[2][1 << 20]; size_t n[2];
    for (int i = 0; i < 2; i++) { FILE *f = fopen(argv[i + 1], "rb"); n[i] = fread(b[i], 1, sizeof b[i], f); fclose(f); }
    IHS_StreamVideoFrameFlag key = IHS_StreamVideoFrameKeyFrame;
    IHS_Buffer data[2];
    for (int i = 0; i < 2; i++) { IHS_BufferInit(&data[i], n[i], n[i]); IHS_BufferAppendMem(&data[i], b[i], n[i]); }
    struct stream s = {.player = {.video = -1, .hevc = 1}, .allow_hevc = true, .decoder_started = now_ms()};
    assert(video_frame(NULL, &data[0], key, &s) == IHS_StreamVideoSubmitOK && written == n[0] + 7 && last[4] == 0x46);
    assert(!s.hevc_failed && s.received_video && !s.restart_video);
    fail_writes = 1;                                   /* the decoder dies twice right after its start */
    assert(video_frame(NULL, &data[0], key, &s) == IHS_StreamVideoSubmitReportLost && !s.hevc_failed && s.restart_video);
    assert(video_frame(NULL, &data[0], key, &s) == IHS_StreamVideoSubmitOK && s.hevc_failed);
    struct stream t = {.player = {.video = -1, .hevc = 1}, .allow_hevc = true, .decoder_started = now_ms()};
    fail_writes = 0; written = 0;                      /* 10-bit never reaches the player */
    assert(video_frame(NULL, &data[1], key, &t) == IHS_StreamVideoSubmitOK && t.hevc_failed && written == 0);
    puts("PASS"); return 0;
}
