// Creality Print 7.3.1: print_manage/utils/mdns.h joins the mDNS group,
// selects an interface, then binds INADDR_ANY:0 on the same thread.
// Track the socket by Linux cookie, not just its reusable descriptor.
#include <netinet/in.h>
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>

static _Thread_local uint64_t discovery;
static _Thread_local struct in_addr interface;

static uint64_t socket_cookie(int fd)
{
    uint64_t cookie = 0;
    socklen_t len = sizeof(cookie);
    return getsockopt(fd, SOL_SOCKET, SO_COOKIE, &cookie, &len) == 0 ? cookie : 0;
}

int setsockopt(int fd, int level, int opt, const void *value, socklen_t len)
{
    int rc = syscall(SYS_setsockopt, fd, level, opt, value, len);
    if (rc == 0 && level == IPPROTO_IP && opt == IP_ADD_MEMBERSHIP &&
        len == sizeof(struct ip_mreq)) {
        const struct ip_mreq *group = value;
        if (group->imr_multiaddr.s_addr == htonl(0xe00000fb) && // 224.0.0.251
            group->imr_interface.s_addr != INADDR_ANY) {
            discovery = socket_cookie(fd);
            interface = group->imr_interface;
        }
    }
    return rc;
}

int bind(int fd, const struct sockaddr *addr, socklen_t len)
{
    if (discovery && socket_cookie(fd) == discovery) {
        discovery = 0;
        const struct sockaddr_in *in = (const struct sockaddr_in *)addr;
        if (len == sizeof(*in) && in && in->sin_family == AF_INET &&
            in->sin_port == 0 && in->sin_addr.s_addr == INADDR_ANY) {
            // Use one address per socket so Avahi keeps its wildcard listener.
            struct sockaddr_in local = *in;
            local.sin_addr = interface;
            local.sin_port = htons(5353);
            if (syscall(SYS_bind, fd, &local, sizeof(local)) == 0)
                return 0;
        }
    }
    // Keep the upstream behaviour if the mDNS port cannot be shared.
    return syscall(SYS_bind, fd, addr, len);
}
