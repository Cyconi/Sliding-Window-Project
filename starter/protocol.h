#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define MAX_PAYLOAD_SIZE 4000
#define HEADER_SIZE 9

/* Message types */
#define MSG_DATA 0x00
#define MSG_ACK  0x01

/* Packet structure */
struct header
{
    uint8_t type;     // 2 bits used (MSG_DATA or MSG_ACK)
    uint16_t seq;     // Sequence number
    uint16_t length;  // Payload length in bytes
    uint32_t crc32;   // Integrity checksum over header fields + payload
};

struct packet
{
    struct header hdr;
    uint8_t payload[MAX_PAYLOAD_SIZE];
};

/* Returns true if seq 'a' is strictly before seq 'b' in a uint16_t space */
static inline bool seq_lt16(uint16_t a, uint16_t b)
{
    return (int16_t)(a - b) < 0;
}

/* Returns true if seq 'a' is in half-open range [start, end) */
static inline bool seq_in_window16(const uint16_t seq, const uint16_t start, const uint16_t end)
{
    return (uint16_t)(seq - start) < (uint16_t)(end - start);
}

/* Function prototypes */
uint32_t calculate_crc32(const uint8_t *data, size_t length);
size_t serialize_packet(const struct packet *pkt, uint8_t *buf, size_t max_len);
bool deserialize_packet(const uint8_t *buf, size_t len, struct packet *pkt);
int64_t get_time_ms(void);

#endif
