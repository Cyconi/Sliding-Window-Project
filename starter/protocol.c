#include "protocol.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Standard CRC-32 lookup table generation / polynomial */
static uint32_t crc_table[256];
static bool crc_table_computed = false;

static void make_crc_table(void)
{
    for (uint32_t i = 0; i < 256; i++)
    {
        uint32_t c = i;
        for (int j = 0; j < 8; j++)
        {
            if (c & 1)
                c = 0xEDB88320U ^ (c >> 1);
            else
                c = c >> 1;
        }
        crc_table[i] = c;
    }
    crc_table_computed = true;
}

uint32_t calculate_crc32(const uint8_t *data, const size_t length)
{
    if (!crc_table_computed)
        make_crc_table();

    uint32_t c = 0xFFFFFFFFU;
    for (size_t i = 0; i < length; i++)
        c = crc_table[(c ^ data[i]) & 0xFFU] ^ (c >> 8);

    return c ^ 0xFFFFFFFFU;
}

int64_t get_time_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1)
    {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (int64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/*
 * Serializes packet into network byte order buffer:
 * Byte 0: type (lower 2 bits packed)
 * Bytes 1-2: seq (uint16_t, network order)
 * Bytes 3-4: length (uint16_t, network order)
 * Bytes 5-8: crc32 (uint32_t, network order)
 * Bytes 9+: payload
 */
size_t serialize_packet(const struct packet *pkt, uint8_t *buf, const size_t max_len)
{
    if (pkt == NULL || buf == NULL || pkt->hdr.length > MAX_PAYLOAD_SIZE)
        return 0;

    const size_t total_len = (size_t) HEADER_SIZE + (size_t) pkt->hdr.length;
    if (total_len > max_len)
        return 0;

    buf[0] = (uint8_t) (pkt->hdr.type & 0x03u);

    const uint16_t net_seq = htons(pkt->hdr.seq);
    memcpy(buf + 1, &net_seq, sizeof(net_seq));

    const uint16_t net_len = htons(pkt->hdr.length);
    memcpy(buf + 3, &net_len, sizeof(net_len));

    memcpy(buf + HEADER_SIZE, pkt->payload, pkt->hdr.length);

    /* Compute CRC-32 over [type (1B), seq (2B), length (2B), payload] */
    uint8_t hash_buf[5 + MAX_PAYLOAD_SIZE];
    hash_buf[0] = buf[0];
    memcpy(hash_buf + 1, &net_seq, sizeof(net_seq));
    memcpy(hash_buf + 3, &net_len, sizeof(net_len));
    memcpy(hash_buf + 5, pkt->payload, pkt->hdr.length);

    const uint32_t final_crc = calculate_crc32(hash_buf, 5 + (size_t) pkt->hdr.length);
    const uint32_t net_crc = htonl(final_crc);
    memcpy(buf + 5, &net_crc, sizeof(net_crc));

    return total_len;
}

bool deserialize_packet(const uint8_t *buf, const size_t len, struct packet *pkt)
{
    if (buf == NULL || pkt == NULL || len < HEADER_SIZE)
        return false;

    pkt->hdr.type = (uint8_t) (buf[0] & 0x03u);

    uint16_t net_seq;
    memcpy(&net_seq, buf + 1, sizeof(net_seq));
    pkt->hdr.seq = ntohs(net_seq);

    uint16_t net_len;
    memcpy(&net_len, buf + 3, sizeof(net_len));
    pkt->hdr.length = ntohs(net_len);

    if (pkt->hdr.length > MAX_PAYLOAD_SIZE || (size_t) HEADER_SIZE + (size_t) pkt->hdr.length > len)
        return false;

    uint32_t net_crc;
    memcpy(&net_crc, buf + 5, sizeof(net_crc));
    pkt->hdr.crc32 = ntohl(net_crc);

    memcpy(pkt->payload, buf + HEADER_SIZE, pkt->hdr.length);

    uint8_t hash_buf[5 + MAX_PAYLOAD_SIZE];
    hash_buf[0] = buf[0];
    memcpy(hash_buf + 1, buf + 1, 4); /* net_seq (2B) + net_len (2B) */
    memcpy(hash_buf + 5, pkt->payload, pkt->hdr.length);

    const uint32_t computed_crc = calculate_crc32(hash_buf, 5 + (size_t) pkt->hdr.length);
    if (computed_crc != pkt->hdr.crc32)
        return false;

    return true;
}