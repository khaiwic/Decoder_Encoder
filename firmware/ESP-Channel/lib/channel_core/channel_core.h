#pragma once

#include <stddef.h>
#include <stdint.h>

constexpr size_t CHANNEL_HEADER_BYTES = 16U;
constexpr size_t CHANNEL_MAX_CODEBOOK_BYTES = 514U;
constexpr size_t CHANNEL_MAX_PAYLOAD_BYTES = 1024U;

typedef uint32_t (*channel_rng_fn_t)(void);

typedef struct {
  uint8_t mode;
  uint8_t stream;
  uint16_t seq_id;
  uint16_t sample_count;
  uint16_t codebook_bytes;
  uint32_t payload_bits;
  uint16_t payload_bytes;
} channel_header_t;

typedef struct {
  uint8_t header[CHANNEL_HEADER_BYTES];
  uint8_t codebook[CHANNEL_MAX_CODEBOOK_BYTES];
  uint8_t payload[CHANNEL_MAX_PAYLOAD_BYTES];
  channel_header_t info;
  size_t header_received;
  size_t codebook_received;
  size_t payload_received;
} channel_frame_t;

void channel_reset_frame(channel_frame_t &frame);
bool channel_decode_header(const uint8_t header[], channel_header_t &info);
bool channel_receive_byte(channel_frame_t &frame, uint8_t received_byte);
uint32_t channel_apply_awgn(uint8_t payload[], uint32_t payload_bits, double sigma, channel_rng_fn_t rng_fn);
double channel_ber_theory(double sigma);
double channel_sigma_to_snr_db(double sigma);
double channel_snr_db_to_sigma(double snr_db);

