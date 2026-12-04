#ifndef PROJECT_SOCKET_H
#define PROJECT_SOCKET_H

#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* Creates an IPv4 UDP socket. If nonblocking is true, sets O_NONBLOCK. */
int udp_socket_create(bool nonblocking);

/* Binds an IPv4 UDP socket to addr_host (e.g., "127.0.0.1") and port. */
bool udp_socket_bind(int sock_fd, const char *addr_host, uint16_t port, struct sockaddr_in *bound_addr);

/* Populates a sockaddr_in structure from an IPv4 string and host-order port. */
bool udp_addr_init(struct sockaddr_in *addr, const char *ip_str, uint16_t port);

/* Sends raw bytes to dest_addr; returns bytes sent or -1 on error. */
ssize_t udp_send_to(int sock_fd, const void *buf, size_t len, const struct sockaddr_in *dest_addr);

/* Receives raw bytes into buf; optionally records sender address.
 * Returns bytes received, 0 if non-blocking and no data is ready (EAGAIN/EWOULDBLOCK),
 * or -1 on error. */
ssize_t udp_recv_from(int sock_fd, void *buf, size_t max_len, struct sockaddr_in *src_addr);

#endif
