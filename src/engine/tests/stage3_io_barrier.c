/* Deterministic barriers for the dynamically linked resident integration test. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static int arrived = -1, proceed = -1, arm = -1;
static const char *mode;
static atomic_flag used = ATOMIC_FLAG_INIT;

static int inherited_fd(const char *name) {
    const char *value = getenv(name);
    return value ? atoi(value) : -1;
}

__attribute__((constructor)) static void configure(void) {
    mode = getenv("PROLOGUE_TEST_BARRIER");
    arrived = inherited_fd("PROLOGUE_TEST_ARRIVED");
    proceed = inherited_fd("PROLOGUE_TEST_PROCEED");
    arm = inherited_fd("PROLOGUE_TEST_ARM");
}

static void park(const char *phase) {
    if (!mode || strcmp(mode, phase) || syscall(SYS_gettid) == getpid()) return;
    const int saved_errno = errno;
    char byte = 0;
    if (arm < 0 || read(arm, &byte, 1) == 1) {
        if (!atomic_flag_test_and_set_explicit(&used, memory_order_relaxed)) {
            if (write(arrived, "!", 1) != 1) _exit(71);
            ssize_t status;
            do { status = read(proceed, &byte, 1); } while (status < 0 && errno == EINTR);
            if (status != 1) _exit(72);
        }
    }
    errno = saved_errno;
}

int clock_gettime(clockid_t clock, struct timespec *time) {
    // Sanitizer allocation can read the clock while the loader is still resolving symbols.
    if (clock == CLOCK_MONOTONIC) park("cpu");
    return (int)syscall(SYS_clock_gettime, clock, time);
}

int connect(int fd, const struct sockaddr *address, socklen_t size) {
    int (*original)(int, const struct sockaddr *, socklen_t) = dlsym(RTLD_NEXT, "connect");
    const int status = original(fd, address, size);
    if (status == 0) park("connected");
    return status;
}

int fsync(int fd) {
    int (*original)(int) = dlsym(RTLD_NEXT, "fsync");
    park("publication");
    return original(fd);
}

ssize_t write(int fd, const void *bytes, size_t size) {
    ssize_t (*original)(int, const void *, size_t) = dlsym(RTLD_NEXT, "write");
    const char trace[] = "\"kind\":\"graph\"";
    const char inputs[] = "\"kind\":\"ingress\"";
    if (size >= sizeof(trace) - 1 && memmem(bytes, size, trace, sizeof(trace) - 1)) park("trace");
    if (size >= sizeof(inputs) - 1 && memmem(bytes, size, inputs, sizeof(inputs) - 1)) park("inputs");
    return original(fd, bytes, size);
}
