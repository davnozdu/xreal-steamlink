#pragma once

#include <stddef.h>
#include <sys/types.h>

struct player {
    int video;
    pid_t pid;
};

int player_start(struct player *player);
int player_write(struct player *player, const void *data, size_t size);
int player_finish(struct player *player, int abort_playback);
int player_replay(void);
