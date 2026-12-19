/* Compile from the receiver root on macOS:
 * cc -O2 -Wl,-dead_strip -Iihslib/include -Iihslib/src -Iprotobuf-c tests/game_frame.c -o /tmp/game_frame
 */
#define main receiver_main
#include "../src/main.c"
#undef main
#include <assert.h>

static unsigned char output[1024];
static size_t used;

int player_write(struct player *player, const void *data, size_t size) {
    (void)player;
    assert(size <= sizeof(output) - used);
    memcpy(output + used, data, size);
    used += size;
    return 0;
}

static void check(const unsigned char *in, size_t n, const unsigned char *expected, size_t m) {
    used = 0;
    assert(write_game_frame(NULL, in, n) == 0);
    assert(used == m && !memcmp(output, expected, m));
}

int main(void) {
    static const unsigned char full[] = {
        0,0,0,1,0x27,0x4d,0,0x28,0xab,0x40,0x36,1,0x13,0xc9,0x2c,0xd4,4,4,0x18,8,
        0,0,0,1,9,0xf0
    };
    static const unsigned char low_delay[] = {
        0,0,0,1,0x27,0x4d,0,0x28,0xab,0x40,0x36,1,0x13,0xc9,0x2c,0xd4,4,4,0x18,0x1e,0x11,8,0xd4,
        0,0,0,1,9,0xf0
    };
    check(full, sizeof full, low_delay, sizeof low_delay);
    check(full+1, sizeof full-1, low_delay+1, sizeof low_delay-1);
    check(low_delay, sizeof low_delay, low_delay, sizeof low_delay);
    for (size_t n = 0; n <= 23; n++) check(full, n, full, n);
    unsigned char other[sizeof full];
    memcpy(other, full, sizeof full);
    other[5] = 100;
    check(other, sizeof other, other, sizeof other);
    return 0;
}
