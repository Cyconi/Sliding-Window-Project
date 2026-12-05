#ifndef PROJECT_SOCKET_H
#define PROJECT_SOCKET_H

#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

int udp_socket_create(bool nonblocking);
bool udp_socket_bind(int sock_fd, const char *addr_host, uint16_t port, struct sockaddr_in *bound_addr);
bool udp_addr_init(struct sockaddr_in *addr, const char *ip_str, uint16_t port);
ssize_t udp_send_to(int sock_fd, const void *buf, size_t len, const struct sockaddr_in *dest_addr);
ssize_t udp_recv_from(int sock_fd, void *buf, size_t max_len, struct sockaddr_in *src_addr);

#endif
