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
#define MAX_WINDOW_SIZE 256

struct send_slot
{
    uint16_t seq;
    uint16_t len;
    uint8_t payload[MAX_PAYLOAD_SIZE];
};

static void usage(const char *program)
{
    fprintf(stderr, "Usage: %s <network-ip> <network-port> [window-size]\n", program);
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

static void print_acked_line(const uint16_t seq, const uint8_t *payload, const uint16_t len)
{
    printf("acked [seq=%u]: ", seq);
    fwrite(payload, 1, len, stdout);
    if (len == 0 || payload[len - 1] != '\n')
        putchar('\n');

    fflush(stdout);
}

int main(const int argc, char **argv)
{
    if (argc != 3 && argc != 4)
    {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    const uint16_t port = (uint16_t) strtoul(argv[2], NULL, 10);
    if (port == 0)
    {
        fprintf(stderr, "Invalid port: %s\n", argv[2]);
        return EXIT_FAILURE;
    }

    size_t window_size = 1;
    if (argc == 4)
    {
        char *endptr = NULL;
        errno = 0;
        const unsigned long parsed = strtoul(argv[3], &endptr, 10);
        if (errno != 0 || endptr == argv[3] || *endptr != '\0' || parsed == 0 || parsed > MAX_WINDOW_SIZE)
        {
            fprintf(stderr, "Invalid window-size (must be 1..%d): %s\n", MAX_WINDOW_SIZE, argv[3]);
            return EXIT_FAILURE;
        }
        window_size = (size_t) parsed;
    }

    struct sockaddr_in network;
    if (!udp_addr_init(&network, argv[1], port))
        return EXIT_FAILURE;

    const int client_fd = udp_socket_create(true);
    if (client_fd < 0)
        return EXIT_FAILURE;

    setvbuf(stdin, NULL, _IONBF, 0);
    printf("Go-Back-N client ready (window=%zu). Type or paste lines; Ctrl+D exits after pending ACKs.\n", window_size);
    fflush(stdout);

    struct send_slot window[MAX_WINDOW_SIZE];
    memset(window, 0, sizeof(window));
    uint16_t next_seq = 0;
    bool stdin_eof = false;
    bool timer_running = false;
    int64_t base_sent_at_ms = 0;

    char line_buf[BUFFER_SIZE];
    uint8_t rx_buf[BUFFER_SIZE];

    for (;;)
    {
        const uint16_t base = 0;
        const uint16_t inflight = (uint16_t)(next_seq - base);

        if (stdin_eof && inflight == 0)
            break;

        if (inflight > 0 && timer_running && get_time_ms() - base_sent_at_ms >= ACK_TIMEOUT_MS)
        {
            for (uint16_t i = 0; i < inflight; i++)
            {
                const struct send_slot *slot = &window[(uint16_t)(base + i) % MAX_WINDOW_SIZE];
                if (!send_data_packet(client_fd, &network, slot->seq, slot->payload, slot->len))
                {
                    close(client_fd);
                    return EXIT_FAILURE;
                }
            }
            base_sent_at_ms = get_time_ms();
        }

        int timeout_ms = -1;
        if (inflight > 0 && timer_running)
        {
            const int64_t remaining = ACK_TIMEOUT_MS - (get_time_ms() - base_sent_at_ms);
            timeout_ms = (remaining <= 0) ? 0 : (int) remaining;
        }

        struct pollfd watched[2] =
        {
            {
                .fd = (!stdin_eof && (uint16_t) (next_seq - base) < window_size) ? STDIN_FILENO : -1,
                .events = POLLIN,
                .revents = 0,
            },
            {
                .fd = client_fd,
                .events = POLLIN,
                .revents = 0,
            },
        };

        if (poll(watched, 2, timeout_ms) == -1)
        {
            if (errno == EINTR)
                continue;

            perror("poll");
            close(client_fd);
            return EXIT_FAILURE;
        }

        if (!stdin_eof && ((uint16_t)(next_seq - base)) < window_size && (watched[0].revents & (POLLIN | POLLHUP)))
        {
            if (fgets(line_buf, sizeof(line_buf), stdin) != NULL)
            {
                size_t len = strlen(line_buf);
                if (len > MAX_PAYLOAD_SIZE)
                {
                    fprintf(stderr, "Line exceeds MAX_PAYLOAD_SIZE (%u), truncating\n", MAX_PAYLOAD_SIZE);
                    len = MAX_PAYLOAD_SIZE;
                }

                struct send_slot *slot = &window[next_seq % MAX_WINDOW_SIZE];
                slot->seq = next_seq;
                slot->len = (uint16_t) len;
                memcpy(slot->payload, line_buf, len);

                if (!send_data_packet(client_fd, &network, slot->seq, slot->payload, slot->len))
                {
                    close(client_fd);
                    return EXIT_FAILURE;
                }

                if (base == next_seq)
                {
                    timer_running = true;
                    base_sent_at_ms = get_time_ms();
                }

                next_seq = (uint16_t) (next_seq + 1);
            }
            else
                stdin_eof = true;
        }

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
            if (!deserialize_packet(rx_buf, (size_t) received, &pkt))
                continue;

            const uint16_t cur_inflight = (uint16_t) (next_seq - base);
            const uint16_t ack_offset = (uint16_t) (pkt.hdr.seq - base);
            if (pkt.hdr.type == MSG_ACK && cur_inflight > 0 && ack_offset < cur_inflight)
            {
                for (uint16_t i = 0; i <= ack_offset; i++)
                {
                    const struct send_slot *slot = &window[(uint16_t)(base + i) % MAX_WINDOW_SIZE];
                    print_acked_line(slot->seq, slot->payload, slot->len);
                }

                if ((uint16_t)(pkt.hdr.seq + 1) != next_seq)
                {
                    timer_running = true;
                    base_sent_at_ms = get_time_ms();
                }
                else
                    timer_running = false;
            }
        }
    }

    close(client_fd);
    return EXIT_SUCCESS;
}