#include "rx.h"

#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#define RX_UART_NODE DT_NODELABEL(uart1)
#define RX_RING_SIZE 2048U
#define RX_BIT_PRINT_CHUNK 64U

typedef enum {
  RX_STATE_MAGIC_0 = 0,
  RX_STATE_MAGIC_1,
  RX_STATE_HEADER,
  RX_STATE_CODEBOOK,
  RX_STATE_PAYLOAD
} rx_parser_state_t;

static const struct device *const s_rx_uart = DEVICE_DT_GET(RX_UART_NODE);
static uint8_t s_ring[RX_RING_SIZE];
static volatile uint16_t s_ring_head = 0U;
static volatile uint16_t s_ring_tail = 0U;

static rx_parser_state_t s_state = RX_STATE_MAGIC_0;
static rx_frame_t s_cur_frame;
static size_t s_pos = 0U;
static int64_t s_last_byte_ms = 0;

static void uart1_isr(const struct device *dev, void *user_data) {
  ARG_UNUSED(user_data);
  uint8_t chunk[64];

  uart_irq_update(dev);
  while (uart_irq_rx_ready(dev)) {
    int len = uart_fifo_read(dev, chunk, sizeof(chunk));
    if (len <= 0) {
      break;
    }
    for (int i = 0; i < len; i++) {
      uint16_t next = (uint16_t)((s_ring_head + 1U) & (RX_RING_SIZE - 1U));
      if (next != s_ring_tail) {
        s_ring[s_ring_head] = chunk[i];
        s_ring_head = next;
      }
    }
  }
}

static bool ring_pop(uint8_t *out_byte) {
  if (s_ring_tail == s_ring_head) {
    return false;
  }
  *out_byte = s_ring[s_ring_tail];
  s_ring_tail = (uint16_t)((s_ring_tail + 1U) & (RX_RING_SIZE - 1U));
  return true;
}

static uint16_t read_u16_be(const uint8_t *p) {
  return (uint16_t)(((uint16_t)p[0] << 8U) | (uint16_t)p[1]);
}

static uint32_t read_u32_be(const uint8_t *p) {
  return ((uint32_t)p[0] << 24U) | ((uint32_t)p[1] << 16U) |
         ((uint32_t)p[2] << 8U) | (uint32_t)p[3];
}

static void reset_parser(void) {
  s_state = RX_STATE_MAGIC_0;
  s_pos = 0U;
}

static bool parse_and_validate_header(rx_frame_t *frame) {
  frame->mode = frame->header[2];
  frame->stream = frame->header[3];
  frame->seq_id = read_u16_be(&frame->header[4]);
  frame->sample_count = read_u16_be(&frame->header[6]);
  frame->codebook_bytes = read_u16_be(&frame->header[8]);
  frame->payload_bits = read_u32_be(&frame->header[10]);
  frame->payload_bytes = read_u16_be(&frame->header[14]);

  if (frame->mode != 0U || frame->stream > 1U) {
    return false;
  }
  if (frame->sample_count == 0U || frame->sample_count > 128U) {
    return false;
  }
  if (frame->codebook_bytes < 4U || frame->codebook_bytes > RX_MAX_CODEBOOK_BYTES || (frame->codebook_bytes % 2U) != 0U) {
    return false;
  }
  if (frame->payload_bits == 0U || (frame->payload_bits % 7U) != 0U) {
    return false;
  }
  uint32_t expected_bytes = (frame->payload_bits + 7U) / 8U;
  if (frame->payload_bytes != expected_bytes || frame->payload_bytes > RX_MAX_PAYLOAD_BYTES) {
    return false;
  }
  return true;
}

static void print_bytes_as_bits(const uint8_t *buf, size_t len) {
  char chunk[RX_BIT_PRINT_CHUNK + 1U];
  size_t pos = 0U;

  for (size_t i = 0U; i < len; i++) {
    uint8_t b = buf[i];
    for (int bit = 7; bit >= 0; bit--) {
      chunk[pos++] = ((b >> (uint8_t)bit) & 1U) ? '1' : '0';
      if (pos == RX_BIT_PRINT_CHUNK) {
        chunk[pos] = '\0';
        printk("%s", chunk);
        pos = 0U;
      }
    }
  }
  if (pos > 0U) {
    chunk[pos] = '\0';
    printk("%s", chunk);
  }
}

rx_status_t rx_init(void) {
  if (!device_is_ready(s_rx_uart)) {
    return RX_ERR_NOT_READY;
  }

  uart_irq_rx_disable(s_rx_uart);
  rx_reset();
  uart_irq_callback_user_data_set(s_rx_uart, uart1_isr, NULL);
  uart_irq_rx_enable(s_rx_uart);
  return RX_OK;
}

void rx_reset(void) {
  s_ring_tail = s_ring_head;
  reset_parser();
}

bool rx_poll_frame(rx_frame_t *out_frame) {
  if (out_frame == NULL) {
    return false;
  }

  int64_t now = k_uptime_get();
  if (s_state != RX_STATE_MAGIC_0 && (now - s_last_byte_ms) > RX_FRAME_TIMEOUT_MS) {
    reset_parser();
  }

  uint8_t b;
  while (ring_pop(&b)) {
    s_last_byte_ms = k_uptime_get();

    switch (s_state) {
    case RX_STATE_MAGIC_0:
      if (b == RX_FRAME_MAGIC_0) {
        s_cur_frame.header[0] = b;
        s_state = RX_STATE_MAGIC_1;
      }
      break;

    case RX_STATE_MAGIC_1:
      if (b == RX_FRAME_MAGIC_1) {
        s_cur_frame.header[1] = b;
        s_pos = 2U;
        s_state = RX_STATE_HEADER;
      } else if (b != RX_FRAME_MAGIC_0) {
        s_state = RX_STATE_MAGIC_0;
      }
      break;

    case RX_STATE_HEADER:
      s_cur_frame.header[s_pos++] = b;
      if (s_pos == RX_FRAME_HEADER_SIZE) {
        if (!parse_and_validate_header(&s_cur_frame)) {
          reset_parser();
          break;
        }
        s_pos = 0U;
        s_state = RX_STATE_CODEBOOK;
      }
      break;

    case RX_STATE_CODEBOOK:
      s_cur_frame.codebook[s_pos++] = b;
      if (s_pos == s_cur_frame.codebook_bytes) {
        s_pos = 0U;
        s_state = RX_STATE_PAYLOAD;
      }
      break;

    case RX_STATE_PAYLOAD:
      s_cur_frame.payload[s_pos++] = b;
      if (s_pos == s_cur_frame.payload_bytes) {
        *out_frame = s_cur_frame;
        reset_parser();
        return true;
      }
      break;
    }
  }

  return false;
}

void rx_print_received_bits(const rx_frame_t *frame) {
  if (frame == NULL) {
    return;
  }

  size_t total_bytes = (size_t)RX_FRAME_HEADER_SIZE + (size_t)frame->codebook_bytes + (size_t)frame->payload_bytes;
  printk("[RX_UART] Seq=%u | Mode=%u | Stream=%u | Header=%uB | Codebook=%uB | Payload=%uB (%u bits) | Total=%uB (%u bits):\n",
         (unsigned)frame->seq_id, (unsigned)frame->mode, (unsigned)frame->stream,
         (unsigned)RX_FRAME_HEADER_SIZE, (unsigned)frame->codebook_bytes,
         (unsigned)frame->payload_bytes, (unsigned)frame->payload_bits,
         (unsigned)total_bytes, (unsigned)(total_bytes * 8U));
  print_bytes_as_bits(frame->header, RX_FRAME_HEADER_SIZE);
  print_bytes_as_bits(frame->codebook, frame->codebook_bytes);
  print_bytes_as_bits(frame->payload, frame->payload_bytes);
  printk("\n");
}
