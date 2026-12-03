#pragma once

#include "channel_core.h"
#include <stdint.h>

void logger_print_banner(double sigma, int rx_pin, int tx_pin, uint32_t baud);
void logger_print_csv_header(void);
void logger_print_frame(const char *state_tag, const char *frame_tag, const char *pin_desc, const channel_frame_t *frame);
void logger_print_channel_metrics(uint32_t batch_id, const channel_frame_t *frame, double sigma, uint32_t errors);
void logger_print_stats(uint32_t frames, uint64_t total_bits, uint64_t total_errors, double sigma);

