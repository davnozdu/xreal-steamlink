#include "ihslib.h"
#include "client/client_pri.h"
#include "player.h"
#include "hosts.h"
#include <sys/wait.h>
#include <sys/ioctl.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct credentials {
    uint64_t device_id;
    uint64_t steam_id;
    uint8_t secret[32];
};

struct request {
    IHS_SocketAddress target;
    struct credentials credentials;
    IHS_SessionInfo info;
    char pin[5];
    unsigned width, height;
    bool pair;
    uint64_t host_id;
    pid_t pin_ui;
    atomic_int phase;
};

enum { DISCOVER, REQUEST, SUCCESS, FAILED };
volatile sig_atomic_t stopping, switch_host;
static void select_host(int sig) { (void)sig; switch_host = 1; }


static void stop_requested(int signal_number) {
    (void)signal_number;
    stopping = 1;
}

static void log_message(IHS_LogLevel level, const char *tag, const char *message) {
    if (level <= IHS_LogLevelInfo) fprintf(stderr, "[%s] %s\n", tag, message);
}

static uint64_t now_ms(void) {
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (uint64_t)time.tv_sec * 1000 + (uint64_t)time.tv_nsec / 1000000;
}

static void host_status(IHS_Client *client, const IHS_HostInfo *host, void *context) {
    struct request *request = context;
    if (request->host_id && request->host_id != host->clientId) return;
    if (IHS_IPAddressCompare(&host->address.ip, &request->target.ip) != 0 ||
        atomic_load(&request->phase) != DISCOVER) return;
    IHS_HostInfo direct = *host;
    direct.address = request->target;
    fprintf(stderr, "Steam host: %s\n", host->hostname);
    atomic_store(&request->phase, REQUEST);
    bool ok;
    if (request->pair) {
        ok = IHS_ClientAuthorizationRequest(client, &direct, request->pin);
    } else {
        IHS_StreamingRequest settings = {
            .streamingEnable = {.video = true, .input = true},
            .maxResolution = {(int)request->width, (int)request->height},
            .streamingInterface = IHS_StreamInterfaceBigPicture,
        };
        ok = IHS_ClientStreamingRequest(client, &direct, &settings);
    }
    if (!ok) atomic_store(&request->phase, FAILED);
}

static void authorized(IHS_Client *client, const IHS_HostInfo *host, uint64_t steam_id, void *context) {
    (void)host;
    struct request *request = context;
    request->credentials.steam_id = steam_id;
    IHS_ClientGetSecretKey(client, request->credentials.secret);
    atomic_store(&request->phase, SUCCESS);
}

static void authorization_failed(IHS_Client *client, const IHS_HostInfo *host,
                                 IHS_AuthorizationResult result, void *context) {
    (void)client;
    (void)host;
    struct request *request = context;
    fprintf(stderr, "Steam pairing failed (%d)\n", result);
    atomic_store(&request->phase, FAILED);
}

static void stream_ready(IHS_Client *client, const IHS_HostInfo *host, const IHS_SocketAddress *address,
                         const uint8_t *key, size_t size, void *context) {
    (void)client;
    (void)host;
    struct request *request = context;
    if (!address->port || !size || size > sizeof(request->info.sessionKey)) {
        atomic_store(&request->phase, FAILED);
        return;
    }
    request->info.address = *address;
    request->info.steamId = request->credentials.steam_id;
    request->info.sessionKeyLen = size;
    memcpy(request->info.sessionKey, key, size);
    atomic_store(&request->phase, SUCCESS);
}

static void stream_failed(IHS_Client *client, const IHS_HostInfo *host, IHS_StreamingResult result, void *context) {
    (void)client;
    (void)host;
    struct request *request = context;
    fprintf(stderr, "Steam rejected the streaming request (%d)\n", result);
    atomic_store(&request->phase, FAILED);
}

static int run_request(IHS_ClientConfig *config, struct request *request) {
    const IHS_ClientDiscoveryCallbacks discovery = {.discovered = host_status};
    const IHS_ClientAuthorizationCallbacks authorization = {.success = authorized, .failed = authorization_failed};
    const IHS_ClientStreamingCallbacks streaming = {.success = stream_ready, .failed = stream_failed};
    IHS_Client *client = IHS_ClientCreate(config);
    IHS_ClientSetLogFunction(client, log_message);
    IHS_ClientSetAuthorizationCallbacks(client, &authorization, request);
    IHS_ClientSetStreamingCallbacks(client, &streaming, request);
    IHS_ClientSetDiscoveryCallbacks(client, &discovery, request);
    uint64_t started = now_ms();
    uint64_t next_probe = started;
    unsigned sequence = 0;
    while (!stopping) {
        int phase = atomic_load(&request->phase);
        uint64_t now = now_ms();
        if (phase >= SUCCESS) break;
        if (request->pin_ui>0 && waitpid(request->pin_ui,NULL,WNOHANG)==request->pin_ui) {
            request->pin_ui=0;
            break;
        }
        if (phase == DISCOVER && now >= next_probe) {
            if (now - started >= 5000) {
                fputs("No Steam Remote Play reply to unicast UDP on port 27036\n", stderr);
                break;
            }
            CMsgRemoteClientBroadcastDiscovery message = CMSG_REMOTE_CLIENT_BROADCAST_DISCOVERY__INIT;
            message.has_seq_num = true;
            message.seq_num = sequence++;
            IHS_ClientSend(client, request->target, k_ERemoteClientBroadcastMsgDiscovery, &message.base);
            next_probe = now + 500;
        }
        if (now - started >= (request->pair ? 65000u : 25000u)) {
            fputs("Steam Remote Play request timed out\n", stderr);
            break;
        }
        usleep(20000);
    }
    IHS_ClientStop(client);
    IHS_ClientThreadedJoin(client);
    IHS_ClientDestroy(client);
    return atomic_load(&request->phase) == SUCCESS ? 0 : 1;
}

struct stream {
    struct player player;
    atomic_bool finished;
    atomic_bool received_video;
    uint64_t sps_signature;
    bool restart_video;
    unsigned queued;
    uint64_t draining_since;
    int player_status;
    unsigned width, height;
};

static void configure(IHS_Session *session, IHS_SessionConfig *config, void *context) {
    (void)session;
    struct stream *stream = context;
    config->maxWidth = stream->width;
    config->maxHeight = stream->height;
    config->enableAudio = false;
    config->enableHevc = false;
}

static void disconnected(IHS_Session *session, void *context) {
    (void)session;
    struct stream *stream = context;
    atomic_store(&stream->finished, true);
}

static int video_start(IHS_Session *session, const IHS_StreamVideoConfig *config, void *context) {
    (void)session;
    struct stream *stream = context;
    if (config->codec != IHS_StreamVideoCodecH264) return -1;
    fprintf(stderr, "Steam H.264 %ux%u → MiniPlay\n", config->width, config->height);
    return player_start(&stream->player);
}

static int capture_size_changed(IHS_Session *session, int width, int height, void *context) {
    (void)session;
    struct stream *stream = context;
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535) return -1;
    fprintf(stderr, "Steam capture %dx%d\n", width, height);
    (void)stream;
    return 0;
}

/* A capture-size notification describes the host window. Only a changed
 * H.264 sequence parameter set proves that the decoder needs reconfiguring. */
static uint64_t frame_sps_signature(const uint8_t *data, size_t size) {
    for (size_t i = 0; i + 4 < size; ++i) {
        if (data[i] || data[i+1] || data[i+2] != 1 || (data[i+3] & 31) != 7) continue;
        uint64_t hash = UINT64_C(14695981039346656037);
        for (size_t j = i + 3; j < size; ++j) {
            if (j + 2 < size && !data[j] && !data[j+1] &&
                (data[j+2] == 1 || (data[j+2] == 0 && j + 3 < size && data[j+3] == 1))) break;
            hash = (hash ^ data[j]) * UINT64_C(1099511628211);
        }
        return hash ? hash : 1;
    }
    return 0;
}

/* VideoToolbox Remote Play Main, one reference, IP only. Without a VUI
 * reorder bound the One Pro waits for a full level-sized DPB. Match only
 * the observed SPS layout, including the complete colour-only VUI. */
static int write_game_frame(struct player *player, const uint8_t *data, size_t size) {
    for (size_t i = 3; i + 14 < size && i < 512; ++i) {
        if (data[i-3] || data[i-2] || data[i-1] != 1 || data[i] != 0x27 ||
            data[i+1] != 77 || data[i+2] || data[i+4] != 0xab ||
            (data[i+5] & 0xf0) != 0x40) continue;
        size_t end = i + 6;
        while (end < size && end - i <= 16 && data[end]) ++end;
        if (end - i < 14 || end - i > 16 || end + 3 >= size ||
            data[end] || data[end+1] ||
            !(data[end+2] == 1 || (!data[end+2] && data[end+3] == 1))) continue;
        /* Unescape is unnecessary here: matched NALs contain no zero
         * bytes after constraint flags. Check VUI up to rbsp_stop_one_bit. */
        uint64_t tail = 0;
        for (size_t j = end - 6; j < end; ++j) tail = (tail << 8) | data[j];
        if (!data[end-1]) continue;
        unsigned pad = __builtin_ctz((unsigned)data[end-1]);
        if (((tail >> pad) & ((UINT64_C(1) << 40) - 1)) != UINT64_C(0x9a80808301)) continue;
        /* restriction=1, motion across boundaries allowed, ue(0,0,16,16,0,1),
         * then rbsp stop. Replace old restriction and trailing bits. */
        unsigned keep = 16 - pad - 2;
        uint64_t prefix = tail >> (pad + 2);
        uint64_t bits = (prefix << 27) | UINT64_C(0x7844235);
        unsigned len = (keep + 27 + 7) / 8;
        bits <<= len * 8 - keep - 27;
        uint8_t out[6];
        for (unsigned j = len; j; --j, bits >>= 8) out[j-1] = (uint8_t)bits;
        if (player_write(player, data, end - 2) ||
            player_write(player, out, len)) return -1;
        return player_write(player, data + end, size - end);
    }
    return player_write(player, data, size);
}

static IHS_StreamVideoSubmitResult video_frame(IHS_Session *session, IHS_Buffer *data,
                                               IHS_StreamVideoFrameFlag flags, void *context) {
    (void)session;
    struct stream *stream = context;
    const uint8_t *bytes = IHS_BufferPointer(data);
    uint64_t signature = frame_sps_signature(bytes, data->size);
    if (signature && stream->sps_signature && signature != stream->sps_signature) {
        fprintf(stderr, "H.264 parameters changed; restarting decoder\n");
        stream->restart_video = true;
    }
    if (signature) stream->sps_signature = signature;
    if (stream->restart_video) {
        if (!(flags & IHS_StreamVideoFrameKeyFrame) || !signature)
            return IHS_StreamVideoSubmitReportLost;
        stream->restart_video = false;
        player_finish(&stream->player, 1);
        if (player_start(&stream->player) != 0) return IHS_StreamVideoSubmitError;
    }
    /* The socket can otherwise hold seconds of small P frames during
     * display setup. Stop feeding dependent frames until a fresh IDR.
     * Never cut an access unit in half or discard a new keyframe. */
    int pending = 0;
    if (ioctl(stream->player.video, TIOCOUTQ, &pending)==0 && pending>0)
        ++stream->queued;
    else stream->queued=0;
    if (!stream->draining_since && stream->queued >= 3 &&
        !(flags & IHS_StreamVideoFrameKeyFrame))
        stream->draining_since = now_ms();
    if (stream->draining_since) {
        /* Let the reader catch up before asking for the next IDR.
         * Bound the wait in case the decoder itself needs more input. */
        if (pending && now_ms() - stream->draining_since < 250)
            return IHS_StreamVideoSubmitOK;
        stream->draining_since = 0;
        stream->queued = 0;
        if (!(flags & IHS_StreamVideoFrameKeyFrame)) {
            fprintf(stderr, "Steam video backlog, requesting fresh IDR\n");
            return IHS_StreamVideoSubmitReportLost;
        }
    }
    /* Callback supplies a complete access unit. The delimiter allows the
     * Annex B parser to emit it even when the host pauses on a static screen. */
    static const uint8_t aud[] = {0, 0, 0, 1, 9, 0x10};
    if (write_game_frame(&stream->player, bytes, data->size) < 0 ||
        player_write(&stream->player, aud, sizeof(aud)) < 0) {
        perror("Feeding H.264 to MiniPlay");
        stream->restart_video = true;
        return IHS_StreamVideoSubmitReportLost;
    }
    atomic_store(&stream->received_video, true);
    return IHS_StreamVideoSubmitOK;
}

static void video_stop(IHS_Session *session, void *context) {
    (void)session;
    struct stream *stream = context;
    stream->player_status = player_finish(&stream->player, 1);
}

static int run_stream(IHS_ClientConfig *config, struct request *request) {
    struct stream stream = {.player = {.video = -1}, .width = request->width, .height = request->height};
    const IHS_StreamSessionCallbacks lifecycle = {.configuring = configure, .disconnected = disconnected};
    const IHS_StreamVideoCallbacks video = {.start = video_start, .submit = video_frame, .stop = video_stop, .setCaptureSize = capture_size_changed};
    IHS_Session *session = IHS_SessionCreate(config, &request->info);
    IHS_SessionSetLogFunction(session, log_message);
    IHS_SessionSetSessionCallbacks(session, &lifecycle, &stream);
    IHS_SessionSetVideoCallbacks(session, &video, &stream);
    if (!IHS_SessionConnect(session)) {
        IHS_SessionDestroy(session);
        return 1;
    }
    uint64_t started = now_ms();
    while (!stopping && !switch_host && !atomic_load(&stream.finished)) {
        if (now_ms() - started > 20000 && !atomic_load(&stream.received_video)) {
            fputs("No H.264 arrived from Steam\n", stderr);
            break;
        }
        usleep(40000);
    }
    if (!atomic_load(&stream.finished)) IHS_SessionDisconnect(session);
    IHS_SessionThreadedJoin(session);
    IHS_SessionDestroy(session);
    if (stream.player.pid > 0) stream.player_status = player_finish(&stream.player, 1);
    return !atomic_load(&stream.received_video) || stream.player_status != 0;
}

static int random_bytes(void *data, size_t size) {
    FILE *random = fopen("/dev/urandom", "rb");
    if (!random) return -1;
    size_t read_size = fread(data, 1, size, random);
    fclose(random);
    return read_size == size ? 0 : -1;
}

static int credentials_save(const char *path, const struct credentials *credentials) {
    char temporary[512];
    int length = snprintf(temporary, sizeof(temporary), "%s.XXXXXX", path);
    if (length < 0 || (size_t)length >= sizeof(temporary)) return -1;
    int fd = mkstemp(temporary);
    if (fd < 0) return -1;
    int result = write(fd, credentials, sizeof(*credentials)) == sizeof(*credentials) ? fsync(fd) : -1;
    if (close(fd) < 0) result = -1;
    if (result == 0) result = rename(temporary, path);
    if (result != 0) unlink(temporary);
    return result;
}

static void usage(FILE *output) {
    fputs("XREAL Steam Remote Play receiver\n"
          "       xreal-steamlink play USB_FALLBACK_IPV4 1080p (host menu)\n"
          "Usage: xreal-steamlink pair HOST_IPV4\n"
          "       xreal-steamlink stream HOST_IPV4 [720p|1080p]\n"
          "       xreal-steamlink replay < video.h264\n", output);
}

static int run_command(int argc, char **argv, const struct host_choice *host) {
    if (argc == 2 && strcmp(argv[1], "--help") == 0) {
        usage(stdout);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "replay") == 0) return player_replay();
    struct request request = {.target.port = 27036, .width = 1920, .height = 1080};
    request.pair = argc == 3 && strcmp(argv[1], "pair") == 0;
    bool stream = (argc == 3 || argc == 4) && strcmp(argv[1], "stream") == 0;
    if ((!request.pair && !stream) || !IHS_IPAddressFromString(&request.target.ip, argv[2]) ||
        request.target.ip.family != IHS_IPAddressFamilyIPv4) {
        usage(stderr);
        return 2;
    }
    if (argc == 4 && strcmp(argv[3], "720p") == 0) {
        request.width = 1280;
        request.height = 720;
    } else if (argc == 4 && strcmp(argv[3], "1080p") != 0) {
        usage(stderr);
        return 2;
    }
    umask(077);
    signal(SIGINT, stop_requested);
    signal(SIGTERM, stop_requested);
    const char *directory = getenv("XREAL_STEAMLINK_STATE");
    if (!directory || !*directory) directory = "/usrdata/opt/var/steamlink";
    char path[448];
    request.host_id = host ? host->id : 0;
    int path_length = host && host->id ?
        snprintf(path,sizeof(path),"%s/host-%016llx.state",directory,(unsigned long long)host->id) :
        snprintf(path, sizeof(path), "%s/%s.state", directory, argv[2]);
    if (path_length < 0 || (size_t)path_length >= sizeof(path)) return 2;
    if (request.pair) {
        uint16_t random_pin;
        if ((mkdir(directory, 0700) < 0 && errno != EEXIST) ||
            random_bytes(&request.credentials, sizeof(request.credentials)) < 0 ||
            random_bytes(&random_pin, sizeof(random_pin)) < 0) {
            perror("Preparing Steam pairing");
            return 1;
        }
        snprintf(request.pin, sizeof(request.pin), "%04u", (unsigned)random_pin % 10000);
        if (host) {
            request.pin_ui=show_pin(host->ip,request.pin);
            if (request.pin_ui<=0) return 1;
        } else fprintf(stderr, "Enter PIN %s in Steam → Settings → Remote Play\n", request.pin);
    } else {
        FILE *saved = fopen(path, "rb");
        if (!saved && host && !strcmp(host->ip,"169.254.1.10")) {
            char legacy[512];
            snprintf(legacy,sizeof(legacy),"%s/%s.state",directory,host->ip);
            saved=fopen(legacy,"rb");
        }
        if (!saved) {
            fprintf(stderr, "No pairing file for %s. Run pair first.\n", argv[2]);
            return 1;
        }
        bool valid = fread(&request.credentials, sizeof(request.credentials), 1, saved) == 1 && fgetc(saved) == EOF;
        fclose(saved);
        if (!valid) {
            fputs("Invalid pairing file\n", stderr);
            return 1;
        }
    }
    IHS_ClientConfig config = {request.credentials.device_id, request.credentials.secret, "XREAL One Pro"};
    /* The game player returns surfaces as soon as conversion finishes.
     * Keep the conservative copy path for legacy players.
     * video_frame already supplies an AUD after each access unit. */
    const char *game = GAME_PLAYER;
    bool fast = access(game, X_OK) == 0;
    if (!request.pair && ((fast && setenv("XREAL_STEAM_AU","1",1)) || (fast && setenv("XREAL_PLAYER", game, 0)) ||
                          setenv("XREAL_LIVE_ZERO", fast ? "1" : "0", 0) ||
                          setenv("XREAL_VDEC_PENDING", fast ? "1" : "6", 0) ||
                          setenv("XREAL_LIVE_AUD", "0", 0))) {
        perror("Configuring Steam video");
        return 1;
    }
    int result = run_request(&config, &request);
    close_pin(request.pin_ui);
    if (result==0 && host) {
        char last[512];
        snprintf(last,sizeof(last),"%s/last",directory);
        FILE *f=fopen(last,"w");
        if (f) { fprintf(f,"%016llx\n",(unsigned long long)host->id); fclose(f); }
        if (!request.pair && access(path,F_OK)!=0) credentials_save(path,&request.credentials);
    }
    if (result == 0 && request.pair) {
        result = credentials_save(path, &request.credentials) != 0;
        if (result) perror("Saving Steam pairing");
        else fputs("Paired with Steam\n", stderr);
    } else if (result == 0) {
        result = run_stream(&config, &request);
    }
    return result;
}

int main(int argc,char **argv) {
    umask(077);
    signal(SIGINT,stop_requested);
    signal(SIGTERM,stop_requested);
    IHS_Init();
    int result=0;
    if (argc==4 && !strcmp(argv[1],"play") && !strcmp(argv[3],"1080p")) {
        const char *dir=getenv("XREAL_STEAMLINK_STATE");
        if (!dir || !*dir) dir="/usrdata/opt/var/steamlink";
        signal(SIGUSR1,select_host);
        setenv("XREAL_STEAM_MENU","1",1);
        const char *status=NULL;
        int automatic=1;
        while (!stopping) {
            struct host_choice h={0};
            int pair=choose_host(&h,dir,argv[2],automatic,status);
            if (pair<0 || stopping) break;
            automatic=0;
            switch_host=0;
            char *args[]={argv[0],pair?"pair":"stream",h.ip,argv[3],NULL};
            if (pair && run_command(3,args,&h)) {
                status="PAIRING CANCELLED OR FAILED";
                continue;
            }
            if (stopping) break;
            args[1]="stream";
            result=run_command(4,args,&h);
            if (!switch_host && !result) break;
            status=switch_host ? NULL : "CONNECTION FAILED - RETRY OR RE-PAIR";
        }
    } else result=run_command(argc,argv,NULL);
    IHS_Quit();
    return result;
}
