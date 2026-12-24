/* cc -g -fsanitize=address -w -Iihslib/include -Iihslib/src -Iprotobuf-c tests/lost_packets.c ihslib/src/session/window.c ihslib/src/ihs_buffer.c -Wl,-undefined,dynamic_lookup -o /tmp/t && /tmp/t
 * The hole report behind UnreliableNack, over random losses, repeats and the id wrap. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "session/window.h"
#include "ihs_buffer.h"
static void add(IHS_SessionPacketsWindow *w, int id) {
    IHS_SessionPacket p; memset(&p, 0, sizeof p); IHS_BufferInit(&p.body, 16, 16);
    uint8_t v[2] = {id, id >> 8}; IHS_BufferAppendMem(&p.body, v, 2);
    p.header.type = id % 4 ? IHS_SessionPacketTypeUnreliableFrag : IHS_SessionPacketTypeUnreliable;
    p.header.packetId = id; p.header.fragmentId = id % 4 ? id % 4 : 3; p.header.sendTimestamp = 1000000 + id;
    assert(IHS_SessionPacketsWindowAdd(w, &p)); IHS_BufferClear(&p.body, true); }
int main(void) {
    IHS_SessionPacketsWindow *w = IHS_SessionPacketsWindowCreate(64);
    IHS_SessionPacketsGap g; IHS_SessionFrame f; memset(&f, 0, sizeof f); IHS_BufferInit(&f.body, 1024, 4096);
    assert(!IHS_SessionPacketsWindowFindGap(w, &g));
    srand(1);
    int next = 65000 - 65000 % 4, want = next, asked = 0;           /* crosses 65535 -> 0 */
    for (int round = 0; round < 4000; round++) {
        int first = next, n = 1 + rand() % 20; char have[20] = {0};
        for (int i = 0; i < n; i++, next++) if (i == 0 || i == n - 1 || rand() % 4) { add(w, next & 0xffff); have[i] = 1; }
        while (IHS_SessionPacketsWindowFindGap(w, &g)) {            /* the host's side: resend what is not marked */
            int hole = first; while (have[hole - first]) hole++;
            int after = hole; while (!have[after - first]) after++;
            assert(g.lastContiguousId == (uint16_t) (hole - 1) && g.nextReceivedId == (uint16_t) after);
            for (int i = after; i < next; i++) assert(!!(g.received[(i - after) / 8] >> ((i - after) % 8) & 1) == have[i - first]);
            assert(g.receivedSize == (next - after + 7) / 8);
            for (int i = hole; i < after; i++) { add(w, i & 0xffff); have[i - first] = 1; asked++; }
        }
        while (IHS_SessionPacketsWindowPoll(w, &f)) {
            assert(f.body.size == 8);
            for (int i = 0; i < 4; i++, want++) { uint8_t *b = IHS_BufferPointerAt(&f.body, i * 2); assert((b[0] | b[1] << 8) == (want & 0xffff)); }
            IHS_BufferClear(&f.body, false);
            for (int i = 1; i <= 4; i++) add(w, (want - i) & 0xffff); /* came twice, already shown */
        }
    }
    assert(want == next - next % 4);
    /* Given up: the broken frame goes, the whole one behind it stays */
    IHS_SessionPacketsWindow *v = IHS_SessionPacketsWindowCreate(64);
    add(v, 0); add(v, 2); add(v, 3); assert(IHS_SessionPacketsWindowSkipGap(v) == 0);
    for (int i = 4; i < 8; i++) add(v, i);
    assert(!IHS_SessionPacketsWindowPoll(v, &f) && IHS_SessionPacketsWindowSkipGap(v) == 4);
    assert(IHS_SessionPacketsWindowPoll(v, &f) && *IHS_BufferPointer(&f.body) == 4 && !IHS_SessionPacketsWindowFindGap(v, &g));
    printf("PASS: %d packets, %d sent again, every frame whole and in order\n", want, asked); return 0;
}
