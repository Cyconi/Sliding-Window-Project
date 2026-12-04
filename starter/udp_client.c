#include "protocol.h"
#include "socket.h"
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUFFER_SIZE 4096
#define ACK_TIMEOUT_MS 200

static void usage(const char *program)
{
    fprintf(stderr, "Usage: %s <network-ip> <network-port>\n", program);
}

static bool send_data_packet(const int client_fd, const struct sockaddr_in *network, const uint16_t seq, const uint8_t *payload, const uint16_t payload_len)
{
    if (payload_len > MAX_PAYLOAD_SIZE)
    {
        fprintf(stderr, "Payload too large (%u > %u)\n", payload_len, MAX_PAYLOAD_SIZE);
        return false;
    }

    struct packet pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.hdr.type = MSG_DATA;
    pkt.hdr.seq = seq;
    pkt.hdr.length = payload_len;
    memcpy(pkt.payload, payload, payload_len);

    uint8_t wire_buf[HEADER_SIZE + MAX_PAYLOAD_SIZE];
    const size_t wire_len = serialize_packet(&pkt, wire_buf, sizeof(wire_buf));
    if (wire_len == 0)
    {
        fprintf(stderr, "Failed to serialize DATA packet seq=%u\n", seq);
        return false;
    }

    if (udp_send_to(client_fd, wire_buf, wire_len, network) < 0)
        return false;

    return true;
}

int main(const int argc, char **argv)
{
    if (argc != 3)
    {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    const uint16_t port = (uint16_t) strtoul(argv[2], NULL, 10);
    struct sockaddr_in network;
    if (!udp_addr_init(&network, argv[1], port))
        return EXIT_FAILURE;

    const int client_fd = udp_socket_create(true);
    if (client_fd < 0)
        return EXIT_FAILURE;

    setvbuf(stdin, NULL, _IONBF, 0);
    printf("Stop-and-Wait client ready. Type or paste lines; Ctrl+D exits after pending ACK.\n");
    fflush(stdout);

    uint16_t next_seq = 0;
    bool has_inflight = false;
    bool stdin_eof = false;
    uint8_t inflight_payload[MAX_PAYLOAD_SIZE];
    uint16_t inflight_len = 0;
    int64_t sent_at_ms = 0;

    char line_buf[BUFFER_SIZE];
    uint8_t rx_buf[BUFFER_SIZE];

    for (;;)
    {
        /* Exit once stdin reaches EOF and there is no unacknowledged packet left. */
        if (stdin_eof && !has_inflight)
            break;

        /* Retransmit if the current packet's timer has expired. */
        if (has_inflight)
        {
            const int64_t now = get_time_ms();
            if (now - sent_at_ms >= ACK_TIMEOUT_MS)
            {
                if (!send_data_packet(client_fd, &network, next_seq, inflight_payload, inflight_len))
                {
                    close(client_fd);
                    return EXIT_FAILURE;
                }
                sent_at_ms = get_time_ms();
            }
        }

        int timeout_ms = -1;
        if (has_inflight)
        {
            const int64_t elapsed = get_time_ms() - sent_at_ms;
            const int64_t remaining = ACK_TIMEOUT_MS - elapsed;
            timeout_ms = (remaining <= 0) ? 0 : (int) remaining;
        }

        struct pollfd watched[2] =
        {
            {
                /* Only watch stdin when no packet is currently waiting for an ACK. */
                .fd = (!has_inflight && !stdin_eof) ? STDIN_FILENO : -1,
                .events = POLLIN,
                .revents = 0,
            },
            {
                .fd = client_fd,
                .events = POLLIN,
                .revents = 0,
            },
        };

        const int ready = poll(watched, 2, timeout_ms);
        if (ready == -1)
        {
            if (errno == EINTR)
                continue;
            perror("poll");
            close(client_fd);
            return EXIT_FAILURE;
        }

        /* Read one message when Stop-and-Wait is idle. */
        if (!has_inflight && !stdin_eof && (watched[0].revents & (POLLIN | POLLHUP)))
        {
            if (fgets(line_buf, sizeof(line_buf), stdin) != NULL)
            {
                size_t len = strlen(line_buf);
                if (len > MAX_PAYLOAD_SIZE)
                {
                    fprintf(stderr, "Line exceeds MAX_PAYLOAD_SIZE (%u), truncating\n", MAX_PAYLOAD_SIZE);
                    len = MAX_PAYLOAD_SIZE;
                }

                memcpy(inflight_payload, line_buf, len);
                inflight_len = (uint16_t) len;

                if (!send_data_packet(client_fd, &network, next_seq, inflight_payload, inflight_len))
                {
                    close(client_fd);
                    return EXIT_FAILURE;
                }

                has_inflight = true;
                sent_at_ms = get_time_ms();
            }
            else
                stdin_eof = true;
        }

        /* Check for incoming ACKs from the server via the proxy. */
        if (watched[1].revents & POLLIN)
        {
            const ssize_t received = udp_recv_from(client_fd, rx_buf, sizeof(rx_buf), NULL);
            if (received < 0)
            {
                close(client_fd);
                return EXIT_FAILURE;
            }
            if (received == 0)
                continue;

            struct packet pkt;
            /* Corrupted or malformed packet: ignore and wait for ACK or timeout. */
            if (!deserialize_packet(rx_buf, (size_t) received, &pkt))
                continue;

            if (pkt.hdr.type == MSG_ACK && has_inflight && pkt.hdr.seq == next_seq)
            {
                printf("acked [seq=%u]: ", pkt.hdr.seq);
                fwrite(inflight_payload, 1, inflight_len, stdout);
                if (inflight_len == 0 || inflight_payload[inflight_len - 1] != '\n')
                    putchar('\n');
                fflush(stdout);

                has_inflight = false;
                next_seq = (uint16_t) (next_seq + 1);
            }
        }
    }

    close(client_fd);
    return EXIT_SUCCESS;
}