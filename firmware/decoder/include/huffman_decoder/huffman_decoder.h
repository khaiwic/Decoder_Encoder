#ifndef HUFFMAN_DECODER_H
#define HUFFMAN_DECODER_H

#include <stddef.h>
#include <stdint.h>

#define HUFFMAN_MAX_SYMBOLS 256U
#define HUFFMAN_MAX_CODE_LEN 32U

typedef enum {
  HUFFMAN_DEC_OK = 0,
  HUFFMAN_DEC_ERR_PARAM,
  HUFFMAN_DEC_ERR_CODEBOOK,
  HUFFMAN_DEC_ERR_DESYNC
} huffman_dec_status_t;

typedef struct {
  uint8_t symbol;
  uint8_t len;
  uint32_t code;
} huffman_dec_entry_t;

typedef struct {
  uint16_t used_symbols_count;
  uint8_t max_len;
  huffman_dec_entry_t entries[HUFFMAN_MAX_SYMBOLS];
  uint32_t first_code[HUFFMAN_MAX_CODE_LEN + 1U];
  uint16_t first_idx[HUFFMAN_MAX_CODE_LEN + 1U];
  uint16_t len_count[HUFFMAN_MAX_CODE_LEN + 1U];
} huffman_dec_codebook_t;

typedef struct {
  size_t expected_samples;
  size_t decoded_samples;
  size_t bits_consumed;
  size_t padding_bits;
} huffman_dec_metrics_t;

huffman_dec_status_t huffman_deserialize_codebook(const uint8_t *buf, size_t len, huffman_dec_codebook_t *book);
huffman_dec_status_t huffman_decode(const huffman_dec_codebook_t *book, const uint8_t *in_bits, size_t in_bits_count, uint8_t *out_data, size_t expected_samples, huffman_dec_metrics_t *metrics);

#endif

