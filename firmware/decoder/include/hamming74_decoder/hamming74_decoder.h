#ifndef HAMMING74_DECODER_H
#define HAMMING74_DECODER_H

#include <stddef.h>
#include <stdint.h>

#define HAMMING74_L 7U
#define HAMMING74_K 4U
#define HAMMING74_R 3U
#define HAMMING74_MAX_ERR_LOG 16U

typedef enum {
  HAMMING74_DEC_OK = 0,
  HAMMING74_DEC_ERR_PARAM,
  HAMMING74_DEC_ERR_LENGTH,
  HAMMING74_DEC_ERR_OVERFLOW
} hamming74_dec_status_t;

typedef struct {
  size_t in_bits_count;
  size_t total_blocks;
  size_t clean_blocks;
  size_t corrected_blocks;
  size_t out_bits_count;
  size_t out_bytes_count;
  size_t err_log_count;
  uint16_t err_block[HAMMING74_MAX_ERR_LOG];
  uint8_t err_syndrome[HAMMING74_MAX_ERR_LOG];
  uint8_t err_bit_pos[HAMMING74_MAX_ERR_LOG];
} hamming74_dec_metrics_t;

hamming74_dec_status_t hamming74_decode(const uint8_t *in_buf, size_t in_bits_count, uint8_t *out_buf, size_t max_out_len, size_t *out_bits_count, hamming74_dec_metrics_t *metrics);

#endif

