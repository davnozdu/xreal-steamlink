/* Build as tests/game_frame.c. Redirect only the DP control file to a fixture. */
#include <fcntl.h>
#include <assert.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
static char fixture[]="/tmp/xreal-dp-test-XXXXXX";
static int open_fixture(const char *path,int flags,...) {
    assert(!strcmp(path,"/tmp/dp.mode"));
    return open(fixture,flags);
}
#define open open_fixture
#define main receiver_main
#include "../src/main.c"
#undef main
#undef open
static void check_mode(const char *expected) {
    char buf[16]={0};
    int fd=open(fixture,O_RDONLY);
    assert(fd>=0 && read(fd,buf,sizeof(buf))==(ssize_t)strlen(expected));
    assert(!strcmp(buf,expected));
    close(fd);
}
int main(void) {
    int fd=mkstemp(fixture);
    assert(fd>=0 && write(fd,"on\n",3)==3);
    close(fd);
    struct stream session={0};
    session.owns_dp_pause=change_dp_mode("on\n","off\n");
    assert(session.owns_dp_pause);
    check_mode("off\n");
    struct stream other={0};
    other.owns_dp_pause=change_dp_mode("on\n","off\n");
    assert(!other.owns_dp_pause);
    restore_dp(&other);
    check_mode("off\n");
    restore_dp(&session);
    check_mode("on\n");
    restore_dp(&session);
    check_mode("on\n");
    unlink(fixture);
    assert(!change_dp_mode("on\n","off\n"));
}
