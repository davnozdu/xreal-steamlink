/* ACKs that arrive just as the 10 ms retransmission timer fires. Build with -fsanitize=address;
 * -DRETR='"old.c"' runs another version of the file. */
#undef NDEBUG
#ifndef RETR
#define RETR "session/retransmission.c"
#endif
#include RETR
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdatomic.h>
static IHS_SessionRetransmission r; static atomic_int sent, acked;
bool IHS_SessionQueuePacket(IHS_Session *s, IHS_SessionPacket *p, bool re) { sent++; IHS_BufferClear(&p->body, true); return true; }
void IHS_SessionPacketClear(IHS_SessionPacket *p, bool f) { IHS_BufferClear(&p->body, f); }
void IHS_BaseLog(IHS_Base *b, IHS_LogLevel l, const char *t, const char *f, ...) { usleep(rand() % 1500); } /* a busy CPU: widens the race */
static void *one(void *base) {
    for (int i = 0; i < 1200; i++) {
        IHS_SessionPacket p; memset(&p, 0, sizeof p); IHS_BufferInit(&p.body, 64, 64);
        IHS_BufferFillMem(&p.body, 0, 0, IHS_PACKET_HEADER_SIZE + 8); IHS_BufferOffsetBy(&p.body, IHS_PACKET_HEADER_SIZE);
        p.header.channelId = 1; p.header.packetId = (uint16_t) ((intptr_t) base * 2000 + i);
        IHS_RetransmissionQueue(&r, &p);
        usleep(5000 + rand() % 6000);
        if (IHS_RetransmissionCancel(&r, 1, p.header.packetId, 0)) acked++;
    }
    return NULL; }
int main(void) {
    static IHS_Session s; IHS_TimerInit(); s.timers = IHS_TimerCreate(); IHS_RetransmissionInit(&r, &s);
    pthread_t t[24]; for (intptr_t i = 0; i < 24; i++) pthread_create(&t[i], NULL, one, (void *) i);
    for (int i = 0; i < 24; i++) pthread_join(t[i], NULL);
    usleep(30000); assert(IHS_QueueIsEmpty(r.queue)); IHS_TimerDestroy(s.timers); IHS_RetransmissionDeinit(&r);
    printf("PASS: 28800 packets, %d sent again, %d acked in time\n", sent, acked); return 0; }
