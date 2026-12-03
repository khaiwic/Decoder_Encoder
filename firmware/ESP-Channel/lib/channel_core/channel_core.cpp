#include "channel_core.h"

#include <math.h>
#include <string.h>

static uint16_t read_u16_be(const uint8_t bytes[], size_t start) {
  return (uint16_t)(((uint16_t)bytes[start] << 8U) | (uint16_t)bytes[start + 1U]);
}

static uint32_t read_u32_be(const uint8_t bytes[], size_t start) {
  return ((uint32_t)bytes[start] << 24U) | ((uint32_t)bytes[start + 1U] << 16U) |
         ((uint32_t)bytes[start + 2U] << 8U) | (uint32_t)bytes[start + 3U];
}

static double standard_normal(channel_rng_fn_t rng_fn) {
  double u1 = (double(rng_fn()) + 1.0) / 4294967297.0;
  double u2 = (double(rng_fn()) + 1.0) / 4294967297.0;
  return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}

void channel_reset_frame(channel_frame_t &frame) {
  frame.header_received = 0U;
  frame.codebook_received = 0U;
  frame.payload_received = 0U;
}

bool channel_decode_header(const uint8_t header[], channel_header_t &info) {
  if (header[0] != 0xAAU || header[1] != 0x55U) {
    return false;
  }

  info.mode = header[2];
  info.stream = header[3];
  info.seq_id = read_u16_be(header, 4U);
  info.sample_count = read_u16_be(header, 6U);
  info.codebook_bytes = read_u16_be(header, 8U);
  info.payload_bits = read_u32_be(header, 10U);
  info.payload_bytes = read_u16_be(header, 14U);

  if (info.mode != 0U || info.stream > 1U || info.sample_count == 0U || info.sample_count > 128U) {
    return false;
  }
  if (info.codebook_bytes < 4U || info.codebook_bytes > CHANNEL_MAX_CODEBOOK_BYTES || (info.codebook_bytes % 2U) != 0U) {
    return false;
  }
  if (info.payload_bits == 0U || info.payload_bits > CHANNEL_MAX_PAYLOAD_BYTES * 8U) {
    return false;
  }
  if (info.payload_bytes != (uint16_t)((info.payload_bits + 7U) / 8U)) {
    return false;
  }
  return true;
}

bool channel_receive_byte(channel_frame_t &frame, uint8_t received_byte) {
  if (frame.header_received < CHANNEL_HEADER_BYTES) {
    frame.header[frame.header_received++] = received_byte;
    if (frame.header_received == CHANNEL_HEADER_BYTES) {
      if (!channel_decode_header(frame.header, frame.info)) {
        memmove(frame.header, frame.header + 1U, CHANNEL_HEADER_BYTES - 1U);
        frame.header_received = CHANNEL_HEADER_BYTES - 1U;
      }
    }
    return false;
  }

  if (frame.codebook_received < frame.info.codebook_bytes) {
    frame.codebook[frame.codebook_received++] = received_byte;
    return false;
  }

  frame.payload[frame.payload_received++] = received_byte;
  return frame.payload_received == frame.info.payload_bytes;
}

uint32_t channel_apply_awgn(uint8_t payload[], uint32_t payload_bits, double sigma, channel_rng_fn_t rng_fn) {
  if (sigma <= 0.0 || rng_fn == nullptr) {
    return 0U;
  }

  uint32_t bit_errors = 0U;
  for (uint32_t bit = 0U; bit < payload_bits; ++bit) {
    uint32_t byte_idx = bit >> 3U;
    uint8_t mask = (uint8_t)(0x80U >> (bit & 7U));
    bool orig_bit = (payload[byte_idx] & mask) != 0U;

    double signal = orig_bit ? 1.0 : -1.0;
    double rx_val = signal + sigma * standard_normal(rng_fn);
    bool rx_bit = (rx_val >= 0.0);

    if (rx_bit != orig_bit) {
      payload[byte_idx] ^= mask;
      bit_errors++;
    }
  }
  return bit_errors;
}

double channel_ber_theory(double sigma) {
  if (sigma <= 0.0) {
    return 0.0;
  }
  return 0.5 * erfc(1.0 / (sqrt(2.0) * sigma));
}

double channel_sigma_to_snr_db(double sigma) {
  if (sigma <= 0.0) {
    return 99.99;
  }
  return 10.0 * log10(1.0 / (2.0 * sigma * sigma));
}

double channel_snr_db_to_sigma(double snr_db) {
  return 1.0 / sqrt(2.0 * pow(10.0, snr_db / 10.0));
}

