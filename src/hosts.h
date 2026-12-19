#pragma once
#include "ihslib.h"
#include <signal.h>
#include <sys/types.h>
#define GAME_PLAYER "/usrdata/opt/packages/steamlink/xreal_miniplay"
struct host_choice { char ip[16], name[64]; uint64_t id; };
extern volatile sig_atomic_t stopping, switch_host;
int choose_host(struct host_choice *host, const char *directory, const char *fallback, int automatic, const char *status);
pid_t show_pin(const char *ip, const char *pin);
void close_pin(pid_t pid);
