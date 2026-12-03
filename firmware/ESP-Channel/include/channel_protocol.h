#pragma once

#include <stddef.h>
#include <stdint.h>

// Thu vien chi xu ly du lieu. UART duoc dieu khien trong main.cpp.
namespace channel {

constexpr size_t HEADER_BYTES = 16;
constexpr size_t MAX_CODEBOOK_BYTES = 514;
constexpr size_t MAX_PAYLOAD_BYTES = 4096;

// Thong tin doc duoc tu 16 byte header cua may phat.
struct Header {
  uint8_t mode;            // Hai goi ENCODER trong log co mode = 0.
  uint8_t stream;          // 0: nhiet do TEMP; 1: do am HUMD.
  uint16_t seq_id;         // So thu tu goi.
  uint16_t sample_count;   // So mau, hien tai la 128.
  uint16_t codebook_bytes; // So byte bang ma Huffman.
  uint32_t payload_bits;   // So bit du lieu co nghia, khong tinh bit dem.
  uint16_t payload_bytes;  // So byte chua payload, ke ca bit dem.
};

// Mot goi gom 3 phan. Moi phan co mang luu rieng cho de theo doi.
struct Frame {
  uint8_t header[HEADER_BYTES];
  uint8_t codebook[MAX_CODEBOOK_BYTES];
  uint8_t payload[MAX_PAYLOAD_BYTES];
  Header info;

  // Dem so byte da nhan cua tung phan.
  size_t headerReceived = 0;
  size_t codebookReceived = 0;
  size_t payloadReceived = 0;
};

// Doc thong tin va kiem tra header. Tra ve false neu header sai.
bool decodeHeader(const uint8_t header[], Header &info);

// Nhan 1 byte: header truoc, codebook tiep theo, payload cuoi cung.
// Tra ve true khi DU GOI. Xu ly goi xong phai goi resetFrame().
bool receiveByte(Frame &frame, uint8_t receivedByte);

// Dua cac bo dem ve 0 de bat dau nhan goi moi.
void resetFrame(Frame &frame);

// Kieu cua ham sinh so ngau nhien: khong nhan tham so, tra ve uint32_t.
// Tren ESP truyen esp_random; khi test tren PC truyen ham ngau nhien cua test.
typedef uint32_t (*RandomNumberFunction)();

// Sinh 1 mau Gauss chuan N(0,1) bang bien doi Box-Muller.
double standardNormal(RandomNumberFunction randomNumber);

// Mo phong BPSK + AWGN: 0 -> -1, 1 -> +1; cong N(0,sigma^2), so voi 0.
// sigma >= 0; sigma = 0 giu nguyen. Tra ve so bit sai sau quyet dinh.
uint32_t applyAwgn(uint8_t payload[], uint32_t payloadBits, double sigma,
                   RandomNumberFunction randomNumber);

}  // namespace channel
