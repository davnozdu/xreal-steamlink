/* The first packet that arrives is the middle of a frame (its start was lost, there is no hole to ask for).
 * cc -g -fsanitize=address -w -Iihslib/include -Iihslib/src -Iprotobuf-c tests/lost_start.c ihslib/src/session/window.c ihslib/src/ihs_buffer.c -Wl,-undefined,dynamic_lookup -o /tmp/t && /tmp/t */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "session/window.h"
#include "ihs_buffer.h"
static bool add(IHS_SessionPacketsWindow *w, int id, int fragment, int count) {
    IHS_SessionPacket p; memset(&p, 0, sizeof p); IHS_BufferInit(&p.body, 16, 16); IHS_BufferAppendMem(&p.body, (const uint8_t *)"x", 1);
    p.header.type = fragment ? IHS_SessionPacketTypeUnreliableFrag : IHS_SessionPacketTypeUnreliable;
    p.header.packetId = id; p.header.fragmentId = fragment ? fragment : count - 1; p.header.sendTimestamp = 65536 + id;
    return IHS_SessionPacketsWindowAddOrReset(w, &p); }
int main(void) {
    IHS_SessionFrame f; memset(&f, 0, sizeof f); IHS_BufferInit(&f.body, 1024, 4096);
    for (int reset = 0; reset < 2; reset++) {
        IHS_SessionPacketsWindow *w = IHS_SessionPacketsWindowCreate(64);
        IHS_SessionPacketsGap gap; int id = 3, got = 0;
        if (reset) { add(w, 0, 0, 3); assert(!add(w, 500, 1, 0)); id = 501; }   /* resync inside a frame */
        for (int k = id == 3 ? 3 : 2; k < 6; k++) add(w, id++, k, 0);           /* the rest of that frame */
        assert(!IHS_SessionPacketsWindowPoll(w, &f) && !IHS_SessionPacketsWindowFindGap(w, &gap));
        assert(IHS_SessionPacketsWindowSkipHeadless(w) == 0);                    /* no next frame yet */
        for (int n = 0; n < 40; n++) {
            for (int k = 0; k < 4; k++) add(w, id++, k, 4);
            IHS_SessionPacketsWindowSkipHeadless(w);
            while (IHS_SessionPacketsWindowPoll(w, &f)) { got++; assert(f.body.size == 4); IHS_BufferClear(&f.body, false); }
        }
        assert(got == 40 && IHS_SessionPacketsWindowSkipHeadless(w) == 0);
        add(w, id++, 0, 3); add(w, id++, 1, 0);                                  /* a frame still arriving is kept */
        assert(IHS_SessionPacketsWindowSkipHeadless(w) == 0 && IHS_SessionPacketsWindowSize(w) == 2);
        IHS_SessionPacketsWindowDestroy(w);
    }
    puts("PASS"); return 0;
}
