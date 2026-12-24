/* Steam audio: Opus from the host -> raw s32le stereo 48 kHz -> xreal_audiod. */
#include "audio.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <stdlib.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>

#include <opus.h>

#define AUDIOD_SOCK "/tmp/xreal-audiod.sock"
#define PLAYER_CONF "/usrdata/xreal_miniplay.conf"
#define MAX_SAMPLES 5760 /* 120 ms at 48 kHz, the largest Opus packet */

static int connect_audiod(void) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    /* A small buffer keeps the sound close to the picture: ~40 ms of s32le stereo. */
    int sndbuf = 16384;
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof sndbuf);
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    strncpy(addr.sun_path, AUDIOD_SOCK, sizeof addr.sun_path - 1);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* The temple +/- buttons are handled by MiniPlay, which stores volume=N in its
 * config. Follow that file so the buttons work for Steam audio too. */
static void update_volume(struct steam_audio *audio) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long now = ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
    if (now - audio->volume_checked < 200) return;
    audio->volume_checked = now;
    struct stat st;
    if (stat(PLAYER_CONF, &st) != 0 || (long long)st.st_mtime * 1000000000LL + st.st_mtim.tv_nsec == audio->conf_mtime) return;
    audio->conf_mtime = (long long)st.st_mtime * 1000000000LL + st.st_mtim.tv_nsec;
    int fd = open(PLAYER_CONF, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    char buf[1024];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    for (char *line = buf; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        if (!strncmp(line, "volume=", 7)) {
            int v = atoi(line + 7);
            if (v >= 0 && v <= 100 && v != audio->volume) {
                audio->volume = v;
                /* Perceptual curve, like a hardware volume knob. */
                audio->gain = (int)(65536.0 * (v / 100.0) * (v / 100.0));
                fprintf(stderr, "[audio] volume %d%%\n", v);
            }
            break;
        }
    }
}

int steam_audio_start(struct steam_audio *audio, unsigned channels, unsigned rate) {
    steam_audio_stop(audio);
    if (rate != 48000 || (channels != 1 && channels != 2)) {
        fprintf(stderr, "[audio] unsupported Steam audio %u Hz x%u\n", rate, channels);
        return -1;
    }
    int err = 0;
    audio->decoder = opus_decoder_create(48000, (int)channels, &err);
    if (!audio->decoder || err != OPUS_OK) {
        fprintf(stderr, "[audio] opus_decoder_create failed (%d)\n", err);
        audio->decoder = NULL;
        return -1;
    }
    audio->channels = channels;
    audio->volume = -1;
    audio->gain = 65536;
    audio->conf_mtime = 0;
    audio->volume_checked = -1000;
    update_volume(audio);
    audio->sock = connect_audiod();
    fprintf(stderr, "[audio] Steam Opus %u ch -> %s%s\n", channels, AUDIOD_SOCK,
            audio->sock < 0 ? " (not up yet)" : "");
    return 0;
}

void steam_audio_submit(struct steam_audio *audio, const uint8_t *data, size_t len) {
    if (!audio->decoder || !len) return;
    static int16_t pcm[MAX_SAMPLES * 2];
    static int32_t out[MAX_SAMPLES * 2];
    int samples = opus_decode(audio->decoder, data, (opus_int32)len, pcm, MAX_SAMPLES, 0);
    if (samples <= 0) return;
    update_volume(audio);
    if (audio->sock < 0 && (audio->sock = connect_audiod()) < 0) return;
    size_t n = 0;
    for (int i = 0; i < samples; ++i) {
        int32_t l = (int32_t)pcm[i * audio->channels] * audio->gain;
        int32_t r = audio->channels == 2 ? (int32_t)pcm[i * 2 + 1] * audio->gain : l;
        out[n++] = l;
        out[n++] = r;
    }
    /* Never block the receiver: if audiod is behind, drop this packet. */
    ssize_t sent = send(audio->sock, out, n * sizeof *out, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        close(audio->sock);
        audio->sock = -1;
    } else if (sent < 0) {
        audio->dropped++;
    }
}

void steam_audio_stop(struct steam_audio *audio) {
    if (audio->sock >= 0) close(audio->sock);
    audio->sock = -1;
    if (audio->decoder) opus_decoder_destroy(audio->decoder);
    audio->decoder = NULL;
    if (audio->dropped) fprintf(stderr, "[audio] %u packets dropped (audiod busy)\n", audio->dropped);
    audio->dropped = 0;
}
