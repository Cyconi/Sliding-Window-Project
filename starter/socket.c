#include "socket.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int udp_socket_create(const bool nonblocking)
{
    const int sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0)
    {
        perror("socket");
        return -1;
    }

    if (nonblocking)
    {
        const int flags = fcntl(sock_fd, F_GETFL, 0);
        if (flags < 0 || fcntl(sock_fd, F_SETFL, flags | O_NONBLOCK) < 0)
        {
            perror("fcntl");
            close(sock_fd);
            return -1;
        }
    }

    return sock_fd;
}

bool udp_addr_init(struct sockaddr_in* addr, const char* ip_str, const uint16_t port)
{
    if (addr == NULL || ip_str == NULL || port == 0)
        return false;

    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port = htons(port);

    if (inet_pton(AF_INET, ip_str, &addr->sin_addr) != 1)
    {
        fprintf(stderr, "Invalid IPv4 address: %s\n", ip_str);
        return false;
    }

    return true;
}

bool udp_socket_bind(const int sock_fd, const char* addr_host, const uint16_t port, struct sockaddr_in* bound_addr)
{
    struct sockaddr_in local;
    if (!udp_addr_init(&local, addr_host, port))
        return false;

    if (bind(sock_fd, (const struct sockaddr*)&local, sizeof(local)) < 0)
    {
        perror("bind");
        return false;
    }

    if (bound_addr != NULL)
    {
        socklen_t len = sizeof(*bound_addr);
        if (getsockname(sock_fd, (struct sockaddr*)bound_addr, &len) < 0)
        {
            perror("getsockname");
            return false;
        }
    }

    return true;
}

ssize_t udp_send_to(const int sock_fd, const void* buf, const size_t len, const struct sockaddr_in* dest_addr)
{
    if (buf == NULL || dest_addr == NULL)
    {
        errno = EINVAL;
        return -1;
    }

    for (;;)
    {
        const ssize_t sent = sendto(sock_fd, buf, len, 0, (const struct sockaddr*)dest_addr, sizeof(*dest_addr));
        if (sent < 0)
        {
            if (errno == EINTR)
                continue;

            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return 0;

            perror("sendto");
            return -1;
        }
        return sent;
    }
}

ssize_t udp_recv_from(const int sock_fd, void* buf, const size_t max_len, struct sockaddr_in* src_addr)
{
    if (buf == NULL || max_len == 0)
    {
        errno = EINVAL;
        return -1;
    }

    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);
    memset(&from, 0, sizeof(from));

    for (;;)
    {
        const ssize_t received = recvfrom(sock_fd, buf, max_len, 0, (struct sockaddr*)&from, &from_len);
        if (received < 0)
        {
            if (errno == EINTR)
                continue;

            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return 0;

            perror("recvfrom");
            return -1;
        }

        if (src_addr != NULL)
            *src_addr = from;

        return received;
    }
}
