#include "channel_protocol.h"
#include <math.h>

namespace channel {

// 1. DOC HEADER
// Big endian: byte cao dung truoc. Vi du 00 80 = 0 * 256 + 128 = 128.
static uint16_t readU16(const uint8_t bytes[], size_t start) {
  return uint16_t(bytes[start]) * 256u + bytes[start + 1];
}

static uint32_t readU32(const uint8_t bytes[], size_t start) {
  uint32_t value = 0;
  for (size_t i = 0; i < 4; ++i) {
    value = value * 256u + bytes[start + i];
  }
  return value;
}

bool decodeHeader(const uint8_t header[], Header &info) {
  if (header[0] != 0xAA || header[1] != 0x55) return false;

  info.mode = header[2];
  info.stream = header[3];
  info.seq_id = readU16(header, 4);
  info.sample_count = readU16(header, 6);
  info.codebook_bytes = readU16(header, 8);
  info.payload_bits = readU32(header, 10);
  info.payload_bytes = readU16(header, 14);

  // Kiem tra tung dieu kien, tranh nhan goi vuot kich thuoc mang.
  if (info.stream > 1) return false;
  if (info.sample_count == 0) return false;
  if (info.codebook_bytes > MAX_CODEBOOK_BYTES) return false;
  if (info.payload_bits == 0) return false;
  if (info.payload_bits > MAX_PAYLOAD_BYTES * 8) return false;

  // Chia cho 8, lam tron len. Vi du 399 bit can 50 byte.
  const uint32_t expectedBytes = (info.payload_bits + 7) / 8;
  if (info.payload_bytes != expectedBytes) return false;

  return true;
}

// 2. NHAN GOI THEO THU TU: HEADER -> CODEBOOK -> PAYLOAD
bool receiveByte(Frame &frame, uint8_t receivedByte) {
  // Buoc A: nhan 16 byte header.
  if (frame.headerReceived < HEADER_BYTES) {
    frame.header[frame.headerReceived] = receivedByte;
    frame.headerReceived++;

    if (frame.headerReceived == HEADER_BYTES) {
      const bool headerIsValid = decodeHeader(frame.header, frame.info);
      if (!headerIsValid) {
        // Header sai: bo byte dau, giu 15 byte sau va cho them 1 byte.
        // Nhu vay van tim duoc dau goi neu truoc no co du lieu rac.
        for (size_t i = 0; i < HEADER_BYTES - 1; ++i) {
          frame.header[i] = frame.header[i + 1];
        }
        frame.headerReceived = HEADER_BYTES - 1;
      }
    }
    return false;  // Moi nhan header, chua du goi.
  }

  // Buoc B: nhan bang ma Huffman. Neu codebook dai 0 byte thi bo qua.
  if (frame.codebookReceived < frame.info.codebook_bytes) {
    frame.codebook[frame.codebookReceived] = receivedByte;
    frame.codebookReceived++;
    return false;
  }

  // Buoc C: nhan payload.
  frame.payload[frame.payloadReceived] = receivedByte;
  frame.payloadReceived++;

  // Chi bao du goi khi da nhan du so byte payload ghi trong header.
  return frame.payloadReceived == frame.info.payload_bytes;
}

// 3. CHUAN BI NHAN GOI TIEP THEO
void resetFrame(Frame &frame) {
  frame.headerReceived = 0;
  frame.codebookReceived = 0;
  frame.payloadReceived = 0;
}

// 4. SINH NHIEU GAUSS
double standardNormal(RandomNumberFunction randomNumber) {
  // Doi so ngau nhien 32 bit thanh u1, u2 trong (0,1).
  // Cong 1 va chia 2^32 + 1 de khong bao gio goi log(0).
  const double u1 = (double(randomNumber()) + 1.0) / 4294967297.0;
  const double u2 = (double(randomNumber()) + 1.0) / 4294967297.0;
  const double twoPi = 6.283185307179586;
  return sqrt(-2.0 * log(u1)) * cos(twoPi * u2);
}

// 5. BIT -> BPSK -> CONG NHIEU GAUSS -> QUYET DINH LAI BIT
uint32_t applyAwgn(uint8_t payload[], uint32_t payloadBits, double sigma,
                   RandomNumberFunction randomNumber) {
  if (sigma <= 0.0) return 0;
  uint32_t bitErrors = 0;

  for (uint32_t bit = 0; bit < payloadBits; ++bit) {
    const uint32_t byteIndex = bit / 8;
    const uint32_t bitInByte = bit % 8;
    const uint8_t mask = 0x80u >> bitInByte;
    const bool originalBit = (payload[byteIndex] & mask) != 0;

    // BPSK chuan hoa bien do: bit 0 la -1, bit 1 la +1.
    const double signal = originalBit ? 1.0 : -1.0;
    const double noise = sigma * standardNormal(randomNumber);
    const double receivedSignal = signal + noise;

    // Quyet dinh cung: gia tri >= 0 thanh bit 1, gia tri < 0 thanh bit 0.
    const bool receivedBit = receivedSignal >= 0.0;
    if (receivedBit != originalBit) {
      payload[byteIndex] = payload[byteIndex] ^ mask;
      bitErrors++;
    }
  }

  // Chi duyet payloadBits nen cac bit dem o cuoi khong bi thay doi.
  return bitErrors;
}

}  // namespace channel
