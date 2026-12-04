#include "protocol.h"
#include "socket.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFFER_SIZE 4096

static bool send_ack(const int server_fd, const struct sockaddr_in *peer, const uint16_t seq)
{
    struct packet ack_pkt;
    memset(&ack_pkt, 0, sizeof(ack_pkt));
    ack_pkt.hdr.type = MSG_ACK;
    ack_pkt.hdr.seq = seq;
    ack_pkt.hdr.length = 0;

    uint8_t out_buf[HEADER_SIZE];
    const size_t out_len = serialize_packet(&ack_pkt, out_buf, sizeof(out_buf));
    if (out_len == 0)
    {
        fprintf(stderr, "Failed to serialize ACK for seq %u\n", seq);
        return false;
    }

    if (udp_send_to(server_fd, out_buf, out_len, peer) < 0)
        return false;

    return true;
}

int main(const int argc, char **argv)
{
    if (argc != 2)
    {
        fprintf(stderr, "Usage: %s <listen-port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    const uint16_t port = (uint16_t) strtoul(argv[1], NULL, 10);
    if (port == 0)
    {
        fprintf(stderr, "Invalid port: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    const int server_fd = udp_socket_create(false);
    if (server_fd < 0)
        return EXIT_FAILURE;

    if (!udp_socket_bind(server_fd, "127.0.0.1", port, NULL))
    {
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("UDP server listening on 127.0.0.1:%u\n", port);
    fflush(stdout);

    uint16_t expected_seq = 0;

    for (;;)
    {
        uint8_t buffer[BUFFER_SIZE];
        struct sockaddr_in peer;
        const ssize_t length = udp_recv_from(server_fd, buffer, sizeof(buffer), &peer);
        if (length < 0)
            continue;
        if (length == 0)
            continue;

        struct packet pkt;
        /* Corrupted or truncated datagram: drop silently and let client retry. */
        if (!deserialize_packet(buffer, (size_t) length, &pkt))
            continue;

        if (pkt.hdr.type != MSG_DATA)
            continue;

        if (pkt.hdr.seq == expected_seq)
        {
            printf("received [seq=%u]: ", pkt.hdr.seq);
            fwrite(pkt.payload, 1, pkt.hdr.length, stdout);
            if (pkt.hdr.length == 0 || pkt.payload[pkt.hdr.length - 1] != '\n')
                putchar('\n');

            fflush(stdout);

            send_ack(server_fd, &peer, pkt.hdr.seq);
            expected_seq = (uint16_t) (expected_seq + 1);
        }
        else if (pkt.hdr.seq < expected_seq) /* Duplicate of an already-processed packet: do not print again, resend ACK. */
            send_ack(server_fd, &peer, pkt.hdr.seq);
    }
}