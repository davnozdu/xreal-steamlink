#include "player.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

static void release_keys(struct player *player) {
    if (player->keys > STDERR_FILENO) close(player->keys);
    player->keys = 0;
}

static int start_decoder(struct player *player) {
    int link[2];
    struct timeval deadline = {.tv_sec = 2};
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, link) < 0) return -1;
    if (setsockopt(link[0], SOL_SOCKET, SO_SNDTIMEO, &deadline, sizeof(deadline)) < 0) {
        close(link[0]);
        close(link[1]);
        return -1;
    }
    const char *path = getenv("XREAL_PLAYER");
    if (!path || !*path) path = "/usrdata/opt/packages/player/xreal_miniplay";
    /* The receiver never reads keys. Keep the same open file description
     * across decoder replacements only after MiniPlay confirms EVIOCGRAB. */
    int retained = player->keys > STDERR_FILENO;
    if (!retained && getenv("XREAL_STEAM_AU")) {
        int fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd > STDERR_FILENO) player->keys = fd;
        else if (fd >= 0) close(fd);
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(link[0]);
        if (dup2(link[1], STDIN_FILENO) < 0) _exit(126);
        if (link[1] != STDIN_FILENO) close(link[1]);
        if (fcntl(STDIN_FILENO, F_SETFD, 0) < 0 || setenv("XREAL_LIVE", "1", 1) < 0) _exit(126);
        if (player->keys > STDERR_FILENO) {
            char key_fd[32];
            snprintf(key_fd, sizeof key_fd, "%s%d", retained ? "held:" : "open:", player->keys);
            if (fcntl(player->keys, F_SETFD, 0) < 0 || setenv("XREAL_STEAM_BUTTONS", key_fd, 1)) _exit(126);
        } else unsetenv("XREAL_STEAM_BUTTONS");
        /* The vendor decoder library logs every empty poll (tens of thousands of lines
         * per session) and filled boot.log up to its 8 MB cap. Keep MiniPlay quiet
         * unless debugging: XREAL_STEAM_DEBUG=1 or the file below. */
        if (!getenv("XREAL_STEAM_DEBUG") && access("/usrdata/opt/var/steamlink/debug", F_OK) != 0) {
            int null = open("/dev/null", O_WRONLY | O_CLOEXEC);
            if (null >= 0) {
                dup2(null, STDOUT_FILENO);
                dup2(null, STDERR_FILENO);
            }
        }
        execl(path, path, player->hevc ? "--game-hevc" : "--game", "--stretch", "--no-audio", "pipe:0", (char *)NULL);
        perror(path);
        _exit(127);
    }
    close(link[1]);
    if (pid < 0) {
        close(link[0]);
        return -1;
    }
    player->video = link[0];
    player->pid = pid;
    return 0;
}

int player_start(struct player *player) {
    int rc = start_decoder(player);
    if (rc) release_keys(player);
    return rc;
}

int player_write(struct player *player, const void *data, size_t size) {
    const unsigned char *cursor = data;
    while (size) {
        ssize_t sent = send(player->video, cursor, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) return -1;
        cursor += sent;
        size -= (size_t)sent;
    }
    return 0;
}

static int finish_decoder(struct player *player, int abort_playback) {
    if (player->pid <= 0) return 0;
    if (abort_playback) kill(player->pid, SIGTERM);
    close(player->video);
    int status;
    pid_t result;
    /* A stalled hardware decoder may never consume EOF or finish draining. */
    if (abort_playback) {
        for (int i = 0; i < 300; ++i) {
            result = waitpid(player->pid, &status, WNOHANG);
            if (result > 0 || (result < 0 && errno != EINTR)) goto done;
            usleep(10000);
        }
        kill(player->pid, SIGKILL);
    }
    do {
        result = waitpid(player->pid, &status, 0);
    } while (result < 0 && errno == EINTR);
done:
    player->pid = 0;
    player->video = -1;
    return result > 0 && WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int player_finish(struct player *player, int abort_playback) {
    int rc = finish_decoder(player, abort_playback);
    release_keys(player);
    return rc;
}

int player_restart(struct player *player) {
    char ack;
    int keep = player->keys > STDERR_FILENO &&
               recv(player->video, &ack, 1, MSG_DONTWAIT) == 1 && ack == 'K';
    finish_decoder(player, 1);
    if (!keep) release_keys(player);
    return player_start(player);
}

int player_replay(int hevc) {
    struct player player = {.video = -1, .hevc = hevc};
    if (player_start(&player) < 0) {
        perror("MiniPlay input");
        return 1;
    }
    unsigned char buffer[8192];
    ssize_t count;
    while ((count = read(STDIN_FILENO, buffer, sizeof(buffer))) > 0) {
        if (player_write(&player, buffer, (size_t)count) == 0) continue;
        perror("MiniPlay stopped accepting video");
        player_finish(&player, 1);
        return 1;
    }
    return player_finish(&player, count < 0) || count < 0;
}
