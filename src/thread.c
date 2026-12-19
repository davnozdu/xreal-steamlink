#include "ihs_thread.h"

#include <pthread.h>
#include <stdlib.h>

struct IHS_Thread {
    pthread_t handle;
    IHS_ThreadFunction *function;
    void *context;
};
struct IHS_Mutex { pthread_mutex_t handle; };
struct IHS_Cond { pthread_cond_t handle; };

static void *run_thread(void *context) {
    IHS_Thread *thread = context;
    thread->function(thread->context);
    return NULL;
}

IHS_Thread *IHS_ThreadCreate(IHS_ThreadFunction *function, const char *name, void *context) {
    (void)name;
    IHS_Thread *thread = malloc(sizeof(*thread));
    if (!thread) return NULL;
    thread->function = function;
    thread->context = context;
    if (pthread_create(&thread->handle, NULL, run_thread, thread) == 0) return thread;
    free(thread);
    return NULL;
}

void IHS_ThreadJoin(IHS_Thread *thread) {
    pthread_join(thread->handle, NULL);
    free(thread);
}

IHS_Mutex *IHS_MutexCreate(void) {
    IHS_Mutex *mutex = malloc(sizeof(*mutex));
    if (!mutex) return NULL;
    /* ihslib's SDL backend uses recursive mutexes. Its disconnect callback
     * re-enters the session lock while interrupting the worker. */
    pthread_mutexattr_t attr;
    if (pthread_mutexattr_init(&attr) == 0) {
        int rc = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
        if (!rc) rc = pthread_mutex_init(&mutex->handle, &attr);
        pthread_mutexattr_destroy(&attr);
        if (!rc) return mutex;
    }
    free(mutex);
    return NULL;
}

void IHS_MutexDestroy(IHS_Mutex *mutex) {
    pthread_mutex_destroy(&mutex->handle);
    free(mutex);
}

bool IHS_MutexLock(IHS_Mutex *mutex) { return pthread_mutex_lock(&mutex->handle) == 0; }
bool IHS_MutexUnlock(IHS_Mutex *mutex) { return pthread_mutex_unlock(&mutex->handle) == 0; }

IHS_Cond *IHS_CondCreate(void) {
    IHS_Cond *cond = malloc(sizeof(*cond));
    if (!cond) return NULL;
    if (pthread_cond_init(&cond->handle, NULL) == 0) return cond;
    free(cond);
    return NULL;
}

void IHS_CondDestroy(IHS_Cond *cond) {
    pthread_cond_destroy(&cond->handle);
    free(cond);
}

void IHS_CondSignal(IHS_Cond *cond) { pthread_cond_signal(&cond->handle); }
bool IHS_CondWait(IHS_Cond *cond, IHS_Mutex *mutex) {
    return pthread_cond_wait(&cond->handle, &mutex->handle) == 0;
}
