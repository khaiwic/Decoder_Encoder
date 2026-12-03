#ifndef RX_H
#define RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RX_FRAME_MAGIC_0 0xAAU
#define RX_FRAME_MAGIC_1 0x55U
#define RX_FRAME_HEADER_SIZE 16U
#define RX_MAX_CODEBOOK_BYTES 514U
#define RX_MAX_PAYLOAD_BYTES 1024U
#define RX_FRAME_TIMEOUT_MS 2000

typedef enum {
  RX_OK = 0,
  RX_ERR_NOT_READY
} rx_status_t;

typedef struct {
  uint8_t mode;
  uint8_t stream;
  uint16_t seq_id;
  uint16_t sample_count;
  uint16_t codebook_bytes;
  uint32_t payload_bits;
  uint16_t payload_bytes;
  uint8_t header[RX_FRAME_HEADER_SIZE];
  uint8_t codebook[RX_MAX_CODEBOOK_BYTES];
  uint8_t payload[RX_MAX_PAYLOAD_BYTES];
} rx_frame_t;

rx_status_t rx_init(void);
void rx_reset(void);
bool rx_poll_frame(rx_frame_t *out_frame);
void rx_print_received_bits(const rx_frame_t *frame);

#endif

