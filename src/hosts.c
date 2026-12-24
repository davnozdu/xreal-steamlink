#include "hosts.h"
#include "client/client_pri.h"
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

struct scan { int count; struct host_choice list[7]; };

static void found(IHS_Client *client, const IHS_HostInfo *host, void *ctx) {
    (void)client;
    struct scan *s = ctx;
    if (s->count >= 7 || host->address.ip.family != IHS_IPAddressFamilyIPv4) return;
    char *ip = IHS_IPAddressToString(&host->address.ip);
    if (!ip) return;
    for (int i=0; i<s->count; i++)
        if (!strcmp(ip,s->list[i].ip) || (host->clientId && host->clientId == s->list[i].id)) {
            free(ip);
            return;
        }
    struct host_choice *h = &s->list[s->count++];
    h->id = host->clientId;
    snprintf(h->ip,sizeof(h->ip),"%s",ip);
    free(ip);
    snprintf(h->name,sizeof(h->name),"%s",host->hostname);
    for (char *p=h->name; *p; ++p) if ((unsigned char)*p < 32) *p=' ';
    fprintf(stderr,"Steam discovery: %s (%s)\n",h->name,h->ip);
}

static void discover(struct scan *s, const char *fallback) {
    uint8_t secret[32] = {0};
    IHS_ClientConfig cfg = {0,secret,"XREAL One Pro"};
    FILE *rng = fopen("/dev/urandom","rb");
    if (!rng) return;
    int ok = fread(&cfg.deviceId, sizeof(cfg.deviceId), 1, rng);
    fclose(rng);
    if (!ok) return;
    IHS_Client *client = IHS_ClientCreate(&cfg);
    const IHS_ClientDiscoveryCallbacks cb = {.discovered=found};
    IHS_ClientSetDiscoveryCallbacks(client,&cb,s);
    int tunnel = access("/tmp/xbulk.inet", F_OK)==0;
    for (int i=0; i<3 && !stopping; ++i) {
        CMsgRemoteClientBroadcastDiscovery msg = CMSG_REMOTE_CLIENT_BROADCAST_DISCOVERY__INIT;
        msg.has_seq_num = true;
        msg.seq_num = i;
        IHS_SocketAddress dst = {.port=27036};
        if (IHS_IPAddressFromString(&dst.ip,fallback))
            IHS_ClientSend(client,dst,k_ERemoteClientBroadcastMsgDiscovery,&msg.base);
        if (tunnel) {
            IHS_IPAddressFromString(&dst.ip,"192.0.2.36");
            IHS_ClientSend(client,dst,k_ERemoteClientBroadcastMsgDiscovery,&msg.base);
        } else IHS_ClientBroadcast(client,k_ERemoteClientBroadcastMsgDiscovery,&msg.base);
        usleep(350000);
    }
    IHS_ClientStop(client);
    IHS_ClientThreadedJoin(client);
    IHS_ClientDestroy(client);
}

static pid_t screen(char **args, const char *pin) {
    int link[2];
    if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,link)) return -1;
    if (pin && send(link[0],pin,4,MSG_NOSIGNAL)!=4) {
        close(link[0]); close(link[1]); return -1;
    }
    pid_t pid=fork();
    if (!pid) {
        if (dup2(link[1],0)<0) _exit(1);
        execv(GAME_PLAYER,args);
        _exit(1);
    }
    close(link[0]); close(link[1]);
    return pid;
}

pid_t show_pin(const char *ip, const char *pin) {
    char label[48];
    snprintf(label,sizeof(label),"PAIR %s",ip);
    char *args[]={GAME_PLAYER,"--steam-pin","ENTER PIN IN STEAM > REMOTE PLAY",label,NULL};
    return screen(args,pin);
}

void close_pin(pid_t pid) {
    if (pid<=0) return;
    kill(pid,SIGTERM);
    while (waitpid(pid,NULL,0)<0 && errno==EINTR) {}
}

static int menu(char **args) {
    pid_t pid=screen(args,NULL);
    if (pid<=0) return -1;
    for (;;) {
        int status;
        pid_t rc=waitpid(pid,&status,WNOHANG);
        if (rc>0) {
            fprintf(stderr,"Steam menu closed: exit %d signal %d\n",WIFEXITED(status)?WEXITSTATUS(status):-1,WIFSIGNALED(status)?WTERMSIG(status):0);
            return WIFEXITED(status) ? WEXITSTATUS(status)-10 : -1;
        }
        if (rc<0 && errno!=EINTR) return -1;
        if (stopping) { close_pin(pid); return -1; }
        usleep(20000);
    }
}

int choose_host(struct host_choice *host, const char *directory, const char *fallback, int automatic, const char *status) {
    char last[448];
    if (snprintf(last,sizeof(last),"%s/last",directory)>=(int)sizeof(last)) return -1;
    unsigned long long preferred=0;
    FILE *f=fopen(last,"r");
    if (f) { if (fscanf(f,"%llx",&preferred)!=1) preferred=0; fclose(f); }
    while (!stopping) {
        struct scan s={0};
        discover(&s,fallback);
        if (stopping) break;
        for (int i=1;i<s.count;i++) if (preferred && s.list[i].id==preferred) {
            struct host_choice t=s.list[0]; s.list[0]=s.list[i]; s.list[i]=t;
        }
        char rows[7][96], path[512];
        char *args[14]={GAME_PLAYER,"--steam-menu",(char *)(status ? status :
            (s.count ? "SELECT HOST" : "NO HOST FOUND - CHECK STEAM REMOTE PLAY"))};
        int saved[7]={0};
        for (int i=0;i<s.count;i++) {
            struct host_choice *h=&s.list[i];
            snprintf(path,sizeof(path),"%s/host-%016llx.state",directory,(unsigned long long)h->id);
            saved[i]=access(path,R_OK)==0;
            if (!saved[i] && !strcmp(h->ip,fallback)) {
                snprintf(path,sizeof(path),"%s/%s.state",directory,fallback);
                saved[i]=access(path,R_OK)==0;
            }
            snprintf(rows[i],sizeof(rows[i]),"%s  %.20s  %s",saved[i]?"PLAY":"PAIR",h->name,h->ip);
            args[3+i]=rows[i];
        }
        if (automatic && s.count==1 && saved[0] && (!preferred || preferred==s.list[0].id))
            args[1]="--steam-auto";
        int repair = s.count == 1 && saved[0];
        if (repair) args[3+s.count]="RE-PAIR";
        args[3+s.count+repair]="SEARCH AGAIN";
        args[4+s.count+repair]="EXIT";
        int i=menu(args);
        automatic=0; status=NULL;
        if (i<0 || i>s.count+repair) break;
        if (i==s.count+repair) continue;
        if (repair && i==s.count) { *host=s.list[0]; return 1; }
        *host=s.list[i];
        if (!saved[i]) return 1;
        if (repair) return 0;
        char *choices[]={GAME_PLAYER,"--steam-menu",host->name,"PLAY 1080p60","RE-PAIR","BACK",NULL};
        int action=menu(choices);
        if (action==0 || action==1) return action;
    }
    return -1;
}
