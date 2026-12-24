/* cc -g -fsanitize=address -w -Iihslib/include -Iihslib/src -Iprotobuf-c tests/late_frames.c ihslib/src/session/window.c ihslib/src/ihs_buffer.c -Wl,-undefined,dynamic_lookup -o /tmp/t && /tmp/t
 * With -DOLD: the previous order (discard by age first) loses a frame that arrived whole. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "session/window.h"
#include "ihs_buffer.h"
#define MS(x) ((uint32_t)((x) * 65536 / 1000))
static void add(IHS_SessionPacketsWindow *w, int id, int ms, int fragment, int count) {
    IHS_SessionPacket p; memset(&p, 0, sizeof p); IHS_BufferInit(&p.body, 16, 16); IHS_BufferAppendMem(&p.body, (const uint8_t *)"x", 1);
    p.header.type = fragment ? IHS_SessionPacketTypeUnreliableFrag : IHS_SessionPacketTypeUnreliable;
    p.header.packetId = id; p.header.fragmentId = fragment ? fragment : count - 1; p.header.sendTimestamp = MS(1000 + ms);
    assert(IHS_SessionPacketsWindowAdd(w, &p)); }
int main(void) {
    IHS_SessionPacketsWindow *w = IHS_SessionPacketsWindowCreate(64);
    IHS_SessionFrame f; memset(&f, 0, sizeof f); IHS_BufferInit(&f.body, 1024, 4096);
    uint32_t lost = 0; int got = 0;
    for (int i = 0; i < 6; i++) add(w, i, i * 16, 0, 1);  /* an 80 ms stall, then all six whole frames */
#ifdef OLD
    lost += IHS_SessionPacketsWindowDiscard(w, MS(60));
#endif
    while (IHS_SessionPacketsWindowNext(w, &f, MS(60), &lost)) { got++; IHS_BufferClear(&f.body, false); }
    printf("whole frames: %d of 6, packets dropped %u\n", got, lost);
    assert(got == 6 && lost == 0);
    add(w, 6, 100, 0, 2);                                  /* fragment 7 is lost for good */
    add(w, 8, 116, 0, 1);
    assert(!IHS_SessionPacketsWindowNext(w, &f, MS(60), &lost) && lost == 0);   /* may still come */
    add(w, 9, 170, 0, 1);
    assert(IHS_SessionPacketsWindowNext(w, &f, MS(60), &lost) && lost == 2);    /* no endless wait */
    puts("PASS"); return 0;
}
