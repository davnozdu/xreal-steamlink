/* cc -g -fsanitize=address -w -Wl,-dead_strip -Iihslib/include -Iihslib/src -Iprotobuf-c tests/channel_remove.c -Wl,-undefined,dynamic_lookup -o /tmp/t && /tmp/t
 * A host that restarts audio and video (e.g. after a quality change) closes and reopens channels in the middle of the list. */
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include "../ihslib/src/session/channels/channel.c"
#include "../ihslib/src/session/channels/ch_control_video.c"
static int starts, stops;
void IHS_BaseLog(IHS_Base *b, IHS_LogLevel l, const char *t, const char *f, ...) { (void)b; (void)l; (void)t; (void)f; }
static void stopped(IHS_SessionChannel *c) { (void)c; stops++; }
static const IHS_SessionChannelClass cls = {.stopped = stopped, .instanceSize = sizeof(IHS_SessionChannel)};
static int offered;
CStartVideoDataMsg *cstart_video_data_msg__unpack(ProtobufCAllocator *a, size_t n, const uint8_t *d) {
    static CStartVideoDataMsg m; m.channel = offered; return &m; }
void cstart_video_data_msg__free_unpacked(CStartVideoDataMsg *m, ProtobufCAllocator *a) { (void)m; (void)a; }
uint8_t *IHS_BufferPointer(const IHS_Buffer *b) { (void)b; return NULL; }
IHS_SessionChannel *IHS_SessionChannelDataVideoCreate(IHS_Session *s, const CStartVideoDataMsg *m) {
    starts++; return IHS_SessionChannelCreate(&cls, s, IHS_SessionChannelTypeDataVideo, m->channel, NULL); }
static void control(IHS_Session *s, EStreamControlMessage t, int id) {
    IHS_SessionChannel c = {.session = s}; IHS_Buffer b = {0}; offered = id;
    IHS_SessionChannelControlOnVideo(&c, t, &b, NULL); }
int main(void) {
    static IHS_Session s;
    for (int i = 0; i < 3; i++) IHS_SessionChannelAdd(&s, IHS_SessionChannelCreate(&cls, &s, i, i, NULL));
    IHS_SessionChannelAdd(&s, IHS_SessionChannelCreate(&cls, &s, IHS_SessionChannelTypeDataAudio, 3, NULL));
    control(&s, k_EStreamControlStartVideoData, 4);
    assert(s.numChannels == 5 && starts == 1);
    IHS_SessionChannelRemove(&s, 3);                    /* audio, in the middle */
    assert(s.numChannels == 4);
    control(&s, k_EStreamControlStopVideoData, 0);
    assert(s.numChannels == 3 && !IHS_SessionChannelForType(&s, IHS_SessionChannelTypeDataVideo));
    control(&s, k_EStreamControlStartVideoData, 5);
    assert(starts == 2 && IHS_SessionChannelFor(&s, 5));
    control(&s, k_EStreamControlStartVideoData, 5);     /* repeated message: keep the running decoder */
    assert(starts == 2);
    control(&s, k_EStreamControlStartVideoData, 6);     /* new channel without a stop: follow the host */
    assert(starts == 3 && IHS_SessionChannelFor(&s, 6) && !IHS_SessionChannelFor(&s, 5) && s.numChannels == 4);
    puts("PASS"); return 0;
}
