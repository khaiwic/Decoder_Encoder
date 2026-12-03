#include <Arduino.h>
#include <esp_random.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "channel_protocol.h"

// TX GPIO17 -> KENH GPIO16; KENH GPIO17 -> RX GPIO16. Noi chung GND.
// Mot UART du de nhan tu may phat va gui sang may thu (cung baud).
constexpr int FROM_TX_PIN = 16;
constexpr int TO_RX_PIN = 17;
constexpr uint32_t LINK_BAUD = 115200;
constexpr uint32_t FRAME_TIMEOUT_MS = 2000;
constexpr double DEFAULT_SIGMA = 0.5;  // Do lech chuan nhieu Gauss, bien do BPSK = 1.

channel::Frame frame;  // Cac bo dem duoc khoi tao bang 0 trong thu vien.
double noiseSigma = DEFAULT_SIGMA;
uint32_t lastByteMs = 0;
uint32_t forwardedFrames = 0;
uint64_t totalBits = 0;
uint64_t totalErrors = 0;

// In moi byte thanh dung 8 ky tu 0/1, ke ca cac bit 0 o dau.
// Vi du byte 0x05 duoc in thanh 00000101.
void printBits(const uint8_t data[], size_t length) {
  for (size_t i = 0; i < length; ++i) {
    char binaryByte[9];
    for (unsigned bit = 0; bit < 8; ++bit) {
      const bool isOne = (data[i] & (0x80u >> bit)) != 0;
      binaryByte[bit] = isOne ? '1' : '0';
    }
    binaryByte[8] = '\0';
    Serial.print(binaryByte);
  }
}

// Dung chung cho hai log RX/TX: thong tin goi, sau do la ca dong bit.
void printFrameData(const char *tag) {
  const size_t totalBytes = channel::HEADER_BYTES + frame.info.codebook_bytes +
                            frame.info.payload_bytes;

  Serial.printf("[%s] Seq=%u | Mode=%u | Stream=%u | Header=%uB | "
                "Codebook=%uB | Payload=%uB (%lu bits) | Total=%uB (%lu bits):\n",
                tag, unsigned(frame.info.seq_id), unsigned(frame.info.mode),
                unsigned(frame.info.stream), unsigned(channel::HEADER_BYTES),
                unsigned(frame.info.codebook_bytes), unsigned(frame.info.payload_bytes),
                static_cast<unsigned long>(frame.info.payload_bits),
                unsigned(totalBytes), static_cast<unsigned long>(totalBytes * 8));

  // Noi lien ba phan, khong chen khoang trang hay xuong dong giua chung.
  printBits(frame.header, channel::HEADER_BYTES);
  printBits(frame.codebook, frame.info.codebook_bytes);
  printBits(frame.payload, frame.info.payload_bytes);
  Serial.println();
}

// Goi goc vua nhan tu may phat, TRUOC khi them nhieu Gauss.
void printReceivedFrame() {
  Serial.printf("\n[STATE: RECEIVE_UART] Da nhan goi tu may phat qua UART1 "
                "(RX=GPIO%d, %lubps)...\n",
                FROM_TX_PIN, static_cast<unsigned long>(LINK_BAUD));
  printFrameData("RX_UART");
}

// Goi SAU khi them nhieu Gauss va quyet dinh lai bit, gui sang ESP thu.
void printForwardedFrame() {
  Serial.printf("\n[STATE: TRANSMIT_UART] Da gui goi SAU KENH AWGN qua UART1 "
                "(TX=GPIO%d, %lubps)...\n",
                TO_RX_PIN, static_cast<unsigned long>(LINK_BAUD));
  printFrameData("TX_UART");
}

void forwardFrame() {
  // Chi mo phong AWGN tren payload; giu nguyen header, codebook va bit dem.
  const uint32_t errors = channel::applyAwgn(
      frame.payload, frame.info.payload_bits, noiseSigma, esp_random);

  // Gui header + codebook + payload da quyet dinh lai sau nhieu Gauss.
  const size_t headerSent = Serial1.write(frame.header, channel::HEADER_BYTES);
  const size_t codebookSent = Serial1.write(frame.codebook, frame.info.codebook_bytes);
  const size_t payloadSent = Serial1.write(frame.payload, frame.info.payload_bytes);
  if (headerSent != channel::HEADER_BYTES ||
      codebookSent != frame.info.codebook_bytes ||
      payloadSent != frame.info.payload_bytes) {
    Serial.println("[ERROR] UART khong gui du goi");
    return;
  }

  ++forwardedFrames;
  totalBits += frame.info.payload_bits;
  totalErrors += errors;
  printForwardedFrame();
  Serial.printf("[CHANNEL] seq=%u mode=%u stream=%s bits=%lu model=AWGN "
                "sigma=%.6f errors=%lu BER=%.6f\n",
                unsigned(frame.info.seq_id), unsigned(frame.info.mode),
                frame.info.stream == 0 ? "TEMP" : "HUMD",
                static_cast<unsigned long>(frame.info.payload_bits),
                noiseSigma, static_cast<unsigned long>(errors),
                double(errors) / frame.info.payload_bits);
}

// Nhap sigma=0.5 + Enter de chon do lech chuan nhieu Gauss.
void handleCommand(const char *command) {
  if (strncmp(command, "sigma=", 6) == 0) {
    char *end = nullptr;
    const double value = strtod(command + 6, &end);
    if (end != command + 6 && *end == '\0' && isfinite(value) &&
        value >= 0.0 && value <= 10.0) {
      noiseSigma = value;
      Serial.printf("[CONFIG] model=AWGN sigma=%.6f (do lech chuan, khong phai BER)\n", value);
    } else {
      Serial.println("[ERROR] Dung sigma=0..10, vi du sigma=0.5");
    }
  } else if (strncmp(command, "p=", 2) == 0) {
    Serial.println("[HELP] Kenh da doi sang AWGN: dung sigma=0 hoac sigma=0.5 thay p");
  } else if (strcmp(command, "stats") == 0) {
    Serial.printf("[STATS] frames=%lu bits=%llu errors=%llu BER=%.6f\n",
                  static_cast<unsigned long>(forwardedFrames),
                  static_cast<unsigned long long>(totalBits),
                  static_cast<unsigned long long>(totalErrors),
                  totalBits ? double(totalErrors) / totalBits : 0.0);
  } else {
    Serial.println("[HELP] sigma=0 | sigma=0.5 | sigma=1 | stats");
  }
}

void readConsole() {
  static char command[40];
  static size_t length = 0;
  static bool overflow = false;
  for (unsigned i = 0; i < 64 && Serial.available(); ++i) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r' || c == '\n') {
      if (overflow) {
        Serial.println("[ERROR] Lenh qua dai");
      } else if (length) {
        command[length] = '\0';
        handleCommand(command);
      }
      length = 0;
      overflow = false;
    } else if (length < sizeof(command) - 1 && !overflow) {
      command[length++] = c;
    } else {
      overflow = true;
    }
  }
}

void setup() {
  Serial.begin(115200);  // Console rieng, khong gui log sang may thu.
  Serial1.setRxBufferSize(8192);
  Serial1.begin(LINK_BAUD, SERIAL_8N1, FROM_TX_PIN, TO_RX_PIN);

  Serial.println("\nESP KENH: UART -> BPSK + AWGN + quyet dinh bit -> UART");
  Serial.printf("RX=GPIO%d TX=GPIO%d baud=%lu sigma=%.6f\n",
                FROM_TX_PIN, TO_RX_PIN,
                static_cast<unsigned long>(LINK_BAUD), noiseSigma);
  Serial.println("[HELP] sigma=0: tat nhieu | sigma=0.5: mac dinh | sigma=1 | stats");
}

void loop() {
  readConsole();
  const bool receivingFrame = frame.headerReceived > 0;
  if (receivingFrame && millis() - lastByteMs > FRAME_TIMEOUT_MS) {
    channel::resetFrame(frame);
    Serial.println("[WARN] Goi thieu byte qua 2 giay: bo goi, tim lai header");
  }

  while (Serial1.available()) {
    const uint8_t byte = static_cast<uint8_t>(Serial1.read());
    lastByteMs = millis();
    const bool frameIsComplete = channel::receiveByte(frame, byte);
    if (frameIsComplete) {
      printReceivedFrame();
      forwardFrame();
      channel::resetFrame(frame);
      break;  // Xu ly console truoc khi doc goi tiep theo.
    }
  }
  delay(1);
}
