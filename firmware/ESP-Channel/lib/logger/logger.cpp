#include "logger.h"

#include <Arduino.h>

static uint32_t s_seq_id = 0U;

static void print_bits(const uint8_t data[], size_t length) {
  for (size_t i = 0U; i < length; ++i) {
    char bin[9];
    for (unsigned bit = 0U; bit < 8U; ++bit) {
      bin[bit] = ((data[i] & (0x80U >> bit)) != 0U) ? '1' : '0';
    }
    bin[8] = '\0';
    Serial.print(bin);
  }
}

void logger_print_banner(double sigma, int rx_pin, int tx_pin, uint32_t baud) {
  Serial.println();
  Serial.println("========================================================================");
  Serial.println("       HE THONG TRUYEN TIN ESP32-S3 - KHOI 2: KENH TRUYEN AWGN          ");
  Serial.println("       Mo hinh: BPSK + Nhieu Gauss N(0, sigma^2) + Quyet dinh cung      ");
  Serial.println("========================================================================");
  Serial.printf(" UART1 RX=GPIO%d | TX=GPIO%d | Baud=%lu | Sigma=%.4f (SNR=%.2f dB)\n",
                rx_pin, tx_pin, static_cast<unsigned long>(baud),
                sigma, channel_sigma_to_snr_db(sigma));
  Serial.println("------------------------------------------------------------------------");
}

void logger_print_csv_header(void) {
  Serial.println("[CSV_HEADER] seq_id,batch_id,frame_seq,stream,payload_bits,sigma,snr_db,errors,ber_actual,ber_theory");
}

void logger_print_frame(const char *state_tag, const char *frame_tag, const char *pin_desc, const channel_frame_t *frame) {
  if (frame == nullptr) {
    return;
  }

  size_t total_bytes = CHANNEL_HEADER_BYTES + frame->info.codebook_bytes + frame->info.payload_bytes;
  Serial.printf("\n[STATE: %s] %s...\n", state_tag, pin_desc);
  Serial.printf("[%s] Seq=%u | Mode=%u | Stream=%u | Header=%uB | Codebook=%uB | Payload=%uB (%lu bits) | Total=%uB (%lu bits):\n",
                frame_tag,
                unsigned(frame->info.seq_id),
                unsigned(frame->info.mode),
                unsigned(frame->info.stream),
                unsigned(CHANNEL_HEADER_BYTES),
                unsigned(frame->info.codebook_bytes),
                unsigned(frame->info.payload_bytes),
                static_cast<unsigned long>(frame->info.payload_bits),
                unsigned(total_bytes),
                static_cast<unsigned long>(total_bytes * 8U));
  print_bits(frame->header, CHANNEL_HEADER_BYTES);
  print_bits(frame->codebook, frame->info.codebook_bytes);
  print_bits(frame->payload, frame->info.payload_bytes);
  Serial.println();
}

void logger_print_channel_metrics(uint32_t batch_id, const channel_frame_t *frame, double sigma, uint32_t errors) {
  if (frame == nullptr) {
    return;
  }

  const char *stream_name = (frame->info.stream == 0U) ? "TEMP" : "HUMD";
  double ber_actual = (frame->info.payload_bits > 0U) ? (double(errors) / frame->info.payload_bits) : 0.0;
  double ber_theory = channel_ber_theory(sigma);
  double snr_db = channel_sigma_to_snr_db(sigma);

  Serial.printf("[CHANNEL] seq=%u mode=%u stream=%s bits=%lu model=AWGN sigma=%.6f snr_db=%.2f errors=%lu BER=%.6f (theory=%.6f)\n",
                unsigned(frame->info.seq_id),
                unsigned(frame->info.mode),
                stream_name,
                static_cast<unsigned long>(frame->info.payload_bits),
                sigma,
                snr_db,
                static_cast<unsigned long>(errors),
                ber_actual,
                ber_theory);

  s_seq_id++;
  Serial.printf("[CSV_DATA] %lu,%lu,%u,%s,%lu,%.6f,%.2f,%lu,%.6f,%.6f\n",
                static_cast<unsigned long>(s_seq_id),
                static_cast<unsigned long>(batch_id),
                unsigned(frame->info.seq_id),
                stream_name,
                static_cast<unsigned long>(frame->info.payload_bits),
                sigma,
                snr_db,
                static_cast<unsigned long>(errors),
                ber_actual,
                ber_theory);
}

void logger_print_stats(uint32_t frames, uint64_t total_bits, uint64_t total_errors, double sigma) {
  double ber = total_bits ? (double(total_errors) / double(total_bits)) : 0.0;
  Serial.printf("[STATS] frames=%lu bits=%llu errors=%llu BER=%.6f | sigma=%.4f (SNR=%.2f dB, theory_BER=%.6f)\n",
                static_cast<unsigned long>(frames),
                static_cast<unsigned long long>(total_bits),
                static_cast<unsigned long long>(total_errors),
                ber,
                sigma,
                channel_sigma_to_snr_db(sigma),
                channel_ber_theory(sigma));
}

