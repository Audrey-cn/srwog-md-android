// Android M0 kernel hooks for libSceNet.
//
// The socket/epoll backend (ps4_net_host.c) is excluded for M0, so the kernel never owns a
// guest net descriptor: every hook reports "not mine" / EBADF.

#include <errno.h>
#include "ps4_net.h"
#include "ps4_net_core.h"

bool ps4_net_kernel_owns(int32_t fd) {
    (void)fd;
    return false;
}

int32_t ps4_net_kernel_close(GuestContext *ctx, int32_t fd) {
    (void)ctx; (void)fd;
    errno = EBADF;
    return -1;
}

int64_t ps4_net_kernel_read(GuestContext *ctx, int32_t fd, void *buf, uint64_t nbytes) {
    (void)ctx; (void)fd; (void)buf; (void)nbytes;
    errno = EBADF;
    return -1;
}

int64_t ps4_net_kernel_write(GuestContext *ctx, int32_t fd, const void *buf, uint64_t nbytes) {
    (void)ctx; (void)fd; (void)buf; (void)nbytes;
    errno = EBADF;
    return -1;
}

int32_t ps4_net_kernel_fcntl(GuestContext *ctx, int32_t fd, int32_t cmd, int64_t arg) {
    (void)ctx; (void)fd; (void)cmd; (void)arg;
    errno = EBADF;
    return -1;
}

Ps4NetObjectKind ps4_net_object_kind(int32_t id) {
    (void)id;
    return PS4_NET_OBJ_NONE;
}
