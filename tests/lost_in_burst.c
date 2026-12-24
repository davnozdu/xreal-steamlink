/* cc -g -w -include sys/time.h -Iihslib/include -Iihslib/src -Iihslib/src/session -Iihslib/src/session/channels -Iprotobuf-c tests/lost_in_burst.c src/thread.c ihslib/src/session/window.c ihslib/src/ihs_buffer.c ihslib/src/protobuf/*.c protobuf-c/protobuf-c/protobuf-c.c -Wl,-undefined,dynamic_lookup -o /tmp/t && /tmp/t */
/* The worker's own decision, with the real ch_data.c: a stall delivers 118 ms of frames at once
 * with a hole, the answer comes 7 ms later. No packet may be given up. A hole that is never
 * answered must not stop the picture. */
#undef NDEBUG
#include "session/channels/ch_data.c"
#include <unistd.h>
static int frames, nacks, losts, ids[64];
static bool start(IHS_SessionChannel *c) { return true; }
static void stop(IHS_SessionChannel *c) {}
static void data(IHS_SessionChannel *c, const IHS_SessionDataFrameHeader *h, IHS_Buffer *b) { ids[frames++] = *IHS_BufferPointer(b); }
bool IHS_SessionChannelInitializePacket(IHS_SessionChannel *c, IHS_SessionPacket *p, IHS_SessionPacketType t, bool crc, int32_t id) {
    memset(p, 0, sizeof *p); p->header.type = t; p->header.packetId = id; IHS_BufferInit(&p->body, 64, 64); return true; }
bool IHS_SessionChannelQueuePacket(IHS_SessionChannel *c, IHS_SessionPacket *p, bool r) { if (p->header.type == IHS_SessionPacketTypeUnreliableNack) nacks++; else losts++; return true; }
void IHS_SessionPacketClear(IHS_SessionPacket *p, bool f) { IHS_BufferClear(&p->body, f); }
void IHS_SessionFrameClear(IHS_SessionFrame *p, bool f) { IHS_BufferClear(&p->body, f); }
uint32_t IHS_SessionPacketTimestamp() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t) (t.tv_sec * 65536 + t.tv_nsec * 65536 / 1000000000); }
void IHS_SessionDisconnect(IHS_Session *s) {}
void IHS_BaseLog(IHS_Base *b, IHS_LogLevel l, const char *t, const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); }
static IHS_SessionChannelDataClass cls = {.start = start, .stop = stop, .dataFrame = data};
static void get(IHS_SessionChannelData *c, int id, int hostMs) { /* two packets a frame */
    IHS_SessionPacket p; memset(&p, 0, sizeof p); IHS_BufferInit(&p.body, 16, 16);
    uint8_t v[2] = {k_EStreamDataPacket, id}; IHS_BufferAppendMem(&p.body, id % 2 ? v + 1 : v, id % 2 ? 1 : 2);
    p.header.type = id % 2 ? IHS_SessionPacketTypeUnreliableFrag : IHS_SessionPacketTypeUnreliable;
    p.header.packetId = id; p.header.fragmentId = 1 - id % 2; p.header.sendTimestamp = 9000000 + IHS_SESSION_PACKET_TIMESTAMP_FROM_MILLIS(hostMs);
    IHS_SessionChannelDataReceived(&c->base, &p); IHS_BufferClear(&p.body, true); }
int main(void) {
    IHS_SessionChannelData c; memset(&c, 0, sizeof c); c.base.cls = &cls.base; c.base.type = IHS_SessionChannelTypeDataVideo;
    IHS_SessionChannelDataInit(&c.base, 64);
    for (int i = 0; i < 16; i++) if (i != 3 && i != 4) get(&c, i, i / 2 * 17);
    usleep(7000); get(&c, 3, 125); get(&c, 4, 125); usleep(20000);
    printf("burst: %d of 8 frames, %d requests\n", frames, nacks); fflush(stdout);
    assert(frames == 8 && nacks == 1 && losts == 0); /* one request for the whole hole */ for (int i = 0; i < 8; i++) assert(ids[i] == i * 2);
    for (int i = 17; i < 30; i++) { get(&c, i, 130 + i / 2 * 17); if (i % 2) usleep(17000); }
    usleep(10000); printf("never answered: goes on with frame %d, %d in all\n", ids[8] / 2, frames);
    assert(frames == 14 && ids[8] == 18);
    IHS_SessionChannelDataStopped(&c.base); IHS_SessionChannelDataDeinit(&c.base); puts("PASS"); return 0; }
