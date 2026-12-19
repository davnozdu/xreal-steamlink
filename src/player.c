#include "player.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

int player_start(struct player *player) {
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
    pid_t pid = fork();
    if (pid == 0) {
        close(link[0]);
        if (dup2(link[1], STDIN_FILENO) < 0) _exit(126);
        if (link[1] != STDIN_FILENO) close(link[1]);
        if (fcntl(STDIN_FILENO, F_SETFD, 0) < 0 || setenv("XREAL_LIVE", "1", 1) < 0) _exit(126);
        execl(path, path, "--game", "--stretch", "--no-audio", "pipe:0", (char *)NULL);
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

int player_finish(struct player *player, int abort_playback) {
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

int player_replay(void) {
    struct player player = {.video = -1};
    if (player_start(&player) < 0) {
        perror("MiniPlay input");
        return 1;
    }
    unsigned char buffer[8192];
    ssize_t count;
    while ((count = read(STDIN_FILENO, buffer, sizeof(buffer))) > 0) {
        if (player_write(&player, buffer, (size_t)count) == 0) continue;
        perror("MiniPlay stopped accepting H.264");
        player_finish(&player, 1);
        return 1;
    }
    return player_finish(&player, count < 0) || count < 0;
}
