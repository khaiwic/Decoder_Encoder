#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <cmath>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "channel_protocol.h"

using Bytes = std::vector<uint8_t>;
uint32_t zeroRandom() { return 0; }
uint32_t maxRandom() { return UINT32_MAX; }
std::mt19937 generator(123456);
uint32_t seededRandom() { return generator(); }
// Box-Muller: u1 gan 0, u2 gan 0.5 -> mau Gauss am, khoang -6.66.
uint32_t negativeNoiseRandom() {
  static unsigned index = 0;
  const uint32_t values[] = {0, 0x7FFFFFFFu};
  return values[index++ % 2];
}

// Doc CHINH goi TX trong log, khong tu tao lai mot giao thuc khac.
std::vector<Bytes> loadLoggedFrames() {
  std::ifstream file("result of encoder/transmit_uart.log");
  assert(file.is_open());
  std::vector<Bytes> frames;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line.find_first_not_of("01") != std::string::npos) continue;
    assert(line.size() % 8 == 0);
    Bytes bytes;
    for (size_t i = 0; i < line.size(); i += 8) {
      bytes.push_back(uint8_t(std::stoul(line.substr(i, 8), nullptr, 2)));
    }
    frames.push_back(bytes);
  }
  assert(frames.size() == 2);
  return frames;
}

Bytes forwarded(const channel::Frame &reader) {
  Bytes result(reader.header, reader.header + channel::HEADER_BYTES);
  result.insert(result.end(), reader.codebook,
                reader.codebook + reader.info.codebook_bytes);
  result.insert(result.end(), reader.payload,
                reader.payload + reader.info.payload_bytes);
  return result;
}

void readFrame(channel::Frame &reader, const Bytes &bytes) {
  for (size_t i = 0; i < bytes.size(); ++i) {
    const bool complete = channel::receiveByte(reader, bytes[i]);
    assert(complete == (i + 1 == bytes.size()));
  }
}

void testLoggedFrames(const std::vector<Bytes> &frames) {
  // Doi chieu payload voi bitstream Hamming doc lap trong encoder.log.
  std::ifstream encoder("result of encoder/encoder.log");
  assert(encoder.is_open());
  std::vector<std::string> hamming;
  std::string line;
  while (std::getline(encoder, line)) {
    if (line.find("Hamming Bitstream (") == std::string::npos) continue;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    hamming.push_back(line.substr(line.find(": ") + 2));
  }
  assert(hamming.size() == 2);

  for (size_t i = 0; i < frames.size(); ++i) {
    channel::Frame reader;
    readFrame(reader, frames[i]);
    const channel::Header &h = reader.info;
    assert(h.mode == 0 && h.stream == i && h.seq_id == i + 1);
    assert(h.sample_count == 128);
    assert(h.codebook_bytes == (i == 0 ? 4 : 10));
    assert(h.payload_bits == (i == 0 ? 224 : 399));
    assert(h.payload_bytes == (i == 0 ? 28 : 50));
    assert(frames[i].size() == (i == 0 ? 48 : 76));
    assert(hamming[i].size() == h.payload_bits);
    for (uint32_t bit = 0; bit < h.payload_bits; ++bit) {
      assert(((reader.payload[bit / 8] >> (7 - bit % 8)) & 1) ==
             unsigned(hamming[i][bit] - '0'));
    }

    assert(channel::applyAwgn(reader.payload, h.payload_bits, 0, zeroRandom) == 0);
    assert(forwarded(reader) == frames[i]);
    // Ham random luon tra 0 tao nhieu DUONG lon: moi bit duoc quyet dinh la 1.
    const uint32_t errors = channel::applyAwgn(reader.payload, h.payload_bits, 1, zeroRandom);
    const Bytes noisy = forwarded(reader);
    const size_t offset = channel::HEADER_BYTES + h.codebook_bytes;
    for (size_t j = 0; j < offset; ++j) assert(noisy[j] == frames[i][j]);
    uint32_t countedErrors = 0;
    for (uint32_t bit = 0; bit < uint32_t(h.payload_bytes) * 8; ++bit) {
      const uint8_t mask = uint8_t(0x80u >> (bit % 8));
      const bool changed = ((noisy[offset + bit / 8] ^ frames[i][offset + bit / 8]) & mask) != 0;
      if (changed) ++countedErrors;
      if (bit < h.payload_bits) {
        assert((noisy[offset + bit / 8] & mask) != 0);
      } else {
        assert(!changed); // Bit dem khong chiu nhieu.
      }
    }
    assert(errors == countedErrors);
    printf("Logged frame seq=%u: %lu bytes, %lu payload bits, AWGN/padding PASS\n",
           unsigned(h.seq_id), static_cast<unsigned long>(frames[i].size()),
           static_cast<unsigned long>(h.payload_bits));
  }
}

void testFraming(const std::vector<Bytes> &frames) {
  channel::Header info;
  // Tu choi codebook/payload qua lon va length khong khop.
  const size_t fields[] = {0, 3, 8, 10, 14};
  for (size_t offset : fields) {
    Bytes bad = frames[0];
    bad[offset] = 0xFF;
    assert(!channel::decodeHeader(bad.data(), info));
  }
  Bytes zeroBits = frames[0];
  for (size_t i = 10; i < 14; ++i) zeroBits[i] = 0;
  assert(!channel::decodeHeader(zeroBits.data(), info));
  Bytes zeroSamples = frames[0];
  zeroSamples[6] = zeroSamples[7] = 0;
  assert(!channel::decodeHeader(zeroSamples.data(), info));

  Bytes stream = {0x00, 0xAA, 0xAA, 0x55, 0xFF};
  Bytes bad = frames[0];
  bad[14] = 0xFF;
  stream.insert(stream.end(), bad.begin(), bad.end());
  for (const Bytes &bytes : frames) stream.insert(stream.end(), bytes.begin(), bytes.end());
  channel::Frame reader;
  unsigned count = 0;
  for (uint8_t byte : stream) {
    if (!channel::receiveByte(reader, byte)) continue;
    assert(count < frames.size());
    assert(forwarded(reader) == frames[count++]);
    channel::resetFrame(reader);
  }
  assert(count == 2 && reader.headerReceived == 0);

  // Goi do dang bi bo khi firmware goi reset() sau timeout.
  for (size_t i = 0; i < 21; ++i) assert(!channel::receiveByte(reader, frames[0][i]));
  assert(reader.headerReceived > 0);
  channel::resetFrame(reader);
  readFrame(reader, frames[1]);
  assert(forwarded(reader) == frames[1]);

  // Gioi han buffer: codebook 514B + payload 4096B.
  channel::resetFrame(reader);
  Bytes largest(channel::HEADER_BYTES + channel::MAX_CODEBOOK_BYTES +
                channel::MAX_PAYLOAD_BYTES, 0xAA);
  const uint8_t header[] = {0xAA, 0x55, 0, 1, 0x12, 0x34, 0, 128,
                           2, 2, 0, 0, 0x80, 0, 0x10, 0};
  memcpy(largest.data(), header, sizeof(header));
  readFrame(reader, largest);
  assert(reader.info.seq_id == 0x1234);
  assert(forwarded(reader) == largest);

  // Header cho phep codebook rong: byte sau header phai vao thang payload.
  channel::resetFrame(reader);
  Bytes noCodebook = frames[0];
  noCodebook[8] = noCodebook[9] = 0;
  noCodebook.erase(noCodebook.begin() + 16, noCodebook.begin() + 20);
  readFrame(reader, noCodebook);
  assert(reader.codebookReceived == 0);
  assert(forwarded(reader) == noCodebook);
}

void testNoise() {
  // Hai cuc tri RNG van phai cho ket qua huu han, khong log(0).
  assert(std::isfinite(channel::standardNormal(zeroRandom)));
  assert(std::isfinite(channel::standardNormal(maxRandom)));

  uint8_t bytes[] = {0xCC, 0xAA, 0xA5, 0xCC};
  assert(channel::applyAwgn(bytes + 1, 13, 0, zeroRandom) == 0);
  assert(bytes[1] == 0xAA && bytes[2] == 0xA5);
  assert(channel::applyAwgn(bytes + 1, 13, 1, maxRandom) == 0); // Nhieu gan 0.
  assert(channel::applyAwgn(bytes + 1, 13, 1, zeroRandom) == 7); // Nhieu duong lon.
  assert(bytes[1] == 0xFF && bytes[2] == 0xFD);
  assert(channel::applyAwgn(bytes + 1, 13, 1, negativeNoiseRandom) == 13);
  assert(bytes[1] == 0 && bytes[2] == 0x05); // Nhieu am lon, giu 3 bit dem.
  assert(bytes[0] == 0xCC && bytes[3] == 0xCC);

  // Kiem tra mau Gauss co trung binh gan 0 va phuong sai gan 1.
  generator.seed(123456);
  const unsigned samples = 100000;
  double sum = 0;
  double sumSquares = 0;
  for (unsigned i = 0; i < samples; ++i) {
    const double z = channel::standardNormal(seededRandom);
    sum += z;
    sumSquares += z * z;
  }
  const double mean = sum / samples;
  const double variance = sumSquares / samples - mean * mean;
  assert(std::abs(mean) < 0.02 && std::abs(variance - 1.0) < 0.03);
  printf("Gaussian samples: mean=%.5f variance=%.5f\n", mean, variance);

  // BER BPSK + AWGN: Q(1/sigma) = 0.5 * erfc(1 / (sqrt(2) * sigma)).
  // Kiem tra ca luong toan bit 0 va toan bit 1 de bat loi anh xa/nguong.
  uint8_t payload[channel::MAX_PAYLOAD_BYTES] = {};
  for (double sigma : {0.5, 1.0}) {
    for (uint8_t value : {uint8_t(0), uint8_t(0xFF)}) {
      generator.seed(123456);
      uint32_t errors = 0;
      const unsigned rounds = 8;
      const double bits = rounds * sizeof(payload) * 8;
      for (unsigned i = 0; i < rounds; ++i) {
        memset(payload, value, sizeof(payload));
        errors += channel::applyAwgn(payload, sizeof(payload) * 8, sigma, seededRandom);
      }
      const double ber = errors / bits;
      const double theory = 0.5 * std::erfc(1.0 / (std::sqrt(2.0) * sigma));
      const double tolerance = 6 * std::sqrt(theory * (1.0 - theory) / bits);
      assert(std::abs(ber - theory) < tolerance);
      printf("AWGN sigma=%.1f input=%02X: BER=%.6f theory=%.6f\n",
             sigma, unsigned(value), ber, theory);
    }
  }
}

int main() {
  const auto frames = loadLoggedFrames();
  testLoggedFrames(frames);
  testFraming(frames);
  testNoise();
  puts("PASS: real TX logs, framing, padding, Gaussian distribution, BPSK/AWGN BER");
}
