#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct OpusDecoder OpusDecoder;

struct steam_audio {
    OpusDecoder *decoder;
    unsigned channels;
    int sock; /* -1 when not connected */
    unsigned dropped;
    int volume, gain;          /* gain: 65536 = full scale */
    long long conf_mtime, volume_checked;
};

int steam_audio_start(struct steam_audio *audio, unsigned channels, unsigned rate);
void steam_audio_submit(struct steam_audio *audio, const uint8_t *data, size_t len);
void steam_audio_stop(struct steam_audio *audio);
