# Module 2 — Kênh Truyền Nhiễu Gauss AWGN (`firmware/ESP-Channel`)

> **Nền tảng:** ESP32-S3, PlatformIO + **Arduino Core (`espressif32`)**.  
> **Vai trò:** Cầu nối trung gian giữa Khối 1 (TX) và Khối 3 (RX).

---

## 1. Kiến trúc luồng xử lý

```text
Serial1 RX (GPIO16, 115200 bps, RX buffer 8192 B)
   │  Cửa sổ trượt đồng bộ 0xAA 0x55 (timeout gói dở 2000 ms)
   ▼
Tách Frame: Header (16 B) │ Codebook (<= 514 B) │ Payload (<= 4096 B)
   │                                                    │
   │ (Giữ nguyên Header, Codebook & bit đệm cuối)       ▼
   │                                      BPSK (0→-1, 1→+1) + n ~ N(0, σ²) [Box–Muller]
   │                                                    │
   │                                                    ▼
   │                                      Quyết định cứng (y >= 0 → 1, y < 0 → 0) & đếm BER
   ▼                                                    ▼
Ghép lại Frame hoàn chỉnh ──────────────────────► Serial1 TX (GPIO17) ──► ESP32-S3 #3 (RX)
```

---

## 2. Kết nối phần cứng (`src/main.cpp`)

| Chân ESP32-S3 #2 | Chức năng | Kết nối | Ghi chú |
| :---: | :--- | :--- | :--- |
| **GPIO16** | `Serial1 RX` | `GPIO17 (UART1 TX)` của Khối 1 (hoặc TXD USB-TTL) | `115200 bps, 8N1, 3.3 V` |
| **GPIO17** | `Serial1 TX` | `UART RX` của Khối 3 (hoặc RXD USB-TTL) | Không nối tín hiệu `5 V` / RS-232 |
| **GND** | `GND` | `GND` chung giữa cả 3 board | Bắt buộc nối chung mass |
| **USB Console** | `Serial` (`UART0`) | PC (`115200 bps, LF`) | Nhập lệnh `sigma=...`, `stats` và xem log |
---

## 3. Tổ chức mã nguồn (`firmware/ESP-Channel/`)

- `platformio.ini`: Khai báo môi trường mặc định `esp32-s3-devkitm-1` và môi trường mở rộng `esp32-s3-devkitc-1` (`framework = arduino`).
- `include/channel_protocol.h` & `src/channel_protocol.cpp`: Thư viện C++11 thuần (tách khỏi Arduino API để kiểm thử trực tiếp trên PC/Docker):
  - `decodeHeader()`: Kiểm tra Magic `0xAA 0x55`, `stream <= 1`, `sample_count > 0`, `codebook_bytes <= 514`, `0 < payload_bits <= 4096*8`, và `payload_bytes == ceil(payload_bits / 8)`.
  - `receiveByte()` & `resetFrame()`: Nhận byte tuần tự `header -> codebook -> payload`; nếu header sai sẽ trượt từng byte (`memmove`/dịch mảng) để bắt lại `0xAA 0x55` khi có dữ liệu rác.
  - `standardNormal()`: Sinh mẫu phân phối chuẩn $\mathcal{N}(0, 1)$ theo biến đổi **Box–Muller** từ 2 số ngẫu nhiên 32-bit (`esp_random()` trên ESP32-S3), dùng công thức `(rng + 1.0) / 4294967297.0` để tránh $\log(0)$.
  - `applyAwgn()`: Duyệt đúng `payload_bits` theo thứ tự MSB-first (`0x80 >> (bit % 8)`), cộng nhiễu và lật bit nếu quyết định cứng khác bit gốc.
- `src/main.cpp`: Đọc Serial console, quản lý timeout gói dở `2000 ms`, in `[RX_UART]`, `[TX_UART]` (đủ chuỗi bit `0`/`1` trước và sau nhiễu) và dòng `[CHANNEL] ... errors=... BER=...`.
- `test/channel_core_test.cpp`: Unit test C++ đối chiếu trực tiếp với log thật trong `result of encoder/` (`transmit_uart.log` & `encoder.log`), kiểm tra bounding buffer, phân phối Gauss ($\mu \approx 0, \sigma^2 \approx 1$) và BER thực nghiệm so với lý thuyết.
- `test/uart_samples/`: Các gói mẫu `.bin` và `.hex.txt` (`temp`, `humd`, `batch`) để test nhanh qua Hercules + USB-TTL; `result/` lưu `log1.log`–`log4.log` thực nghiệm.

---

## 4. Mô hình toán học BPSK + AWGN & Điều khiển qua Serial

Xác suất lỗi bit lý thuyết trước khi giải mã Hamming(7,4):

$$\mathrm{BER}_{\text{th}}(\sigma) = Q\!\left(\frac{1}{\sigma}\right) = \frac{1}{2}\operatorname{erfc}\!\left(\frac{1}{\sqrt{2}\,\sigma}\right), \quad \sigma > 0$$

| Lệnh Serial (`115200, LF`) | Độ lệch chuẩn $\sigma$ | BER lý thuyết BPSK | Mục đích |
| :--- | :---: | :---: | :--- |
| `sigma=0` | `0` | `0%` | Tắt nhiễu, kiểm tra thông tuyến UART |
| `sigma=0.3` | `0.3` | `~0.043%` | Nhiễu nhẹ (nằm trong vùng Hamming sửa tốt) |
| `sigma=0.5` *(mặc định)* | `0.5` | `~2.275%` | Nhiễu trung bình (`DEFAULT_SIGMA = 0.5`) |
| `sigma=1` | `1.0` | `~15.866%` | Nhiễu mạnh (vượt ngưỡng 1 lỗi/khối để khảo sát mất đồng bộ) |
| `stats` | — | — | In tổng `frames`, `bits`, `errors` và `BER` cộng dồn |

*(Chấp nhận $\sigma \in [0, 10]$; lệnh `p=...` của bản BSC cũ chỉ in hướng dẫn chuyển sang `sigma=...`.)*

---
