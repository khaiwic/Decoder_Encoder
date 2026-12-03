#ifndef LOGGER_H
#define LOGGER_H

#include "hamming74_decoder.h"
#include "huffman_decoder.h"
#include "rx.h"
#include <stddef.h>
#include <stdint.h>

#define LOGGER_CSV_TAG_HEADER "[CSV_HEADER]"
#define LOGGER_CSV_TAG_DATA "[CSV_DATA]"

typedef enum {
  DECODER_STREAM_TEMP = 0,
  DECODER_STREAM_HUMD = 1
} decoder_stream_t;

void logger_init(void);
void logger_print_banner(void);
void logger_print_csv_header(void);
const char *logger_stream_to_str(uint8_t stream);

void logger_print_hamming_result(const char *label, const rx_frame_t *frame, const hamming74_dec_metrics_t *ham, uint32_t elapsed_us);
void logger_print_huffman_table(const char *label, const huffman_dec_codebook_t *book, const huffman_dec_metrics_t *huff, uint32_t elapsed_us);
void logger_print_stream_decoded(const char *label, const char *unit, uint32_t batch_id, const uint8_t *data, size_t count);
void logger_print_probability_table(const char *label, const uint8_t *data, size_t len);
void logger_print_batch_summary(uint32_t batch_id, const uint8_t *temp, size_t temp_count, const uint8_t *humd, size_t humd_count);
void logger_log_decoder(uint32_t batch_id, const rx_frame_t *frame, const hamming74_dec_metrics_t *ham, const huffman_dec_metrics_t *huff, uint32_t elapsed_us, int status);

#endif

