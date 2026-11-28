#pragma once
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace gpu::native {
inline void* CreateEvent() {
    int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (fd == 0) { int next = fcntl(fd, F_DUPFD_CLOEXEC, 3); close(fd); fd = next; }
    return fd < 0 ? nullptr : reinterpret_cast<void*>(intptr_t(fd));
}
inline bool WaitEvent(void* event, int timeout = -1) {
    if (!event) return false;
    pollfd p{int(intptr_t(event)), POLLIN, 0};
    for (;;) {
        int result = poll(&p, 1, timeout);
        if (result < 0 && errno == EINTR) continue;
        if (result <= 0 || !(p.revents & POLLIN)) return false;
        uint64_t value;
        ssize_t n = read(p.fd, &value, sizeof(value));
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        return n == sizeof(value);
    }
}
inline void CloseEvent(void* event) { if (event) close(int(intptr_t(event))); }
}
