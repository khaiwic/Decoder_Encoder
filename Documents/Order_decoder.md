# NHIỆM VỤ: Xây dựng toàn bộ Firmware Khối 3 — RX Decoder (ESP32-S3 Zephyr RTOS)

## 1. Bối cảnh & Tài liệu tham chiếu bắt buộc
- **Workspace:** `C:\Users\ADMIN\Documents\Decoder_and_Encoder`
- **Firmware mục tiêu:** `firmware/decoder/` (chạy trên `esp32s3_devkitc/esp32s3/procpu`, Zephyr RTOS, build dir `build/decoder`).
- **Đọc trước toàn bộ code Khối 1 (`firmware/encoder/`) để bảo đảm tương thích 100% ở mức bit & byte:**
  - `firmware/encoder/CMakeLists.txt`, `firmware/encoder/prj.conf`, `firmware/encoder/app.overlay`, `.clang-format`
  - `firmware/encoder/src/main.c`, `firmware/encoder/src/factory.c`
  - `firmware/encoder/include/Tx/tx.h`, `firmware/encoder/include/Tx/tx.c`
  - `firmware/encoder/include/huffman_encoder/huffman_encoder.h`, `firmware/encoder/include/huffman_encoder/huffman_encoder.c`
  - `firmware/encoder/include/hamming74_encoder/hamming74_encoder.h`, `firmware/encoder/include/hamming74_encoder/hamming74_encoder.c`
  - `firmware/encoder/include/logger/logger.h`, `firmware/encoder/include/logger/logger.c`
  - Dữ liệu mẫu thực tế: `firmware/encoder/results/lo1/collect.log`, `firmware/encoder/results/lo1/encoder.log`, `firmware/encoder/results/lo1/transmit_uart.log`
- **Cơ sở lý thuyết bắt buộc tuân thủ:**
  - Giải mã nguồn Canonical Huffman: `Documents/drive-download-20260815T074908Z-1-001/LTTT05SCodeVer2022a.pdf`
  - Giải mã khối tuyến tính Hamming(7,4): `Documents/drive-download-20260815T074908Z-1-001/LTTT06CCodeBlkCodeVer2022a.pdf`

---

## 2. Quy ước dữ liệu bắt buộc (TRÁNH HIỂU NHẦM BẢN 512 BYTE CŨ)
> [!IMPORTANT]
> Phiên bản cũ đóng gói mỗi mẫu SHT30 gồm `4 byte` (`512 byte` cho `128` mẫu). **Phiên bản hiện tại KHÔNG dùng định dạng 4 byte/mẫu nữa.**

- Nhiệt độ và độ ẩm bên Tx đã được tách thành **2 luồng độc lập** và làm tròn thành **số nguyên dương 8-bit (`1 byte / mẫu`)**:
  - `stream = 0 (TEMP)`: mảng `128 byte` `temp_rx[0..127]` (`uint8_t`, đơn vị $^\circ\text{C}$, miền `[0, 255]`).
  - `stream = 1 (HUMD)`: mảng `128 byte` `humd_rx[0..127]` (`uint8_t`, đơn vị $\% \text{RH}$, miền `[0, 100]`).
- Một lô `128` cặp `(Temp, Humd)` được truyền qua UART chỉ gồm **ĐÚNG 2 FRAME** (`Seq=1` cho `TEMP`, `Seq=2` cho `HUMD` — không phải 4 frame).
- Mỗi frame giải mã ra `sample_count = 128 byte` (`128` mẫu hoàn chỉnh của luồng tương ứng). Khi đủ cả `TEMP` và `HUMD`, ghép lại theo cùng chỉ số `i = 0..127` để thu được `128` cặp `(temp_rx[i], humd_rx[i])` theo đúng thứ tự thời gian đo.

---

## 3. Đặc tả phần cứng UART1 & Cấu trúc Frame nhận (`tx.h` / `tx.c`)

### A. Cấu hình phần cứng & DeviceTree (`app.overlay`, `prj.conf`)
- **Console (Serial Monitor USB):** mặc định theo `esp32s3_devkitc` (`zephyr,console`), bật `CONFIG_STDOUT_CONSOLE=y`, `CONFIG_SERIAL=y`, `CONFIG_CONSOLE=y`, `CONFIG_UART_CONSOLE=y`, `CONFIG_CBPRINTF_FP_SUPPORT=y`.
- **UART1 nhận dữ liệu từ Khối 1 / Khối 2:** cấu hình node `&uart1` ở tốc độ `115200 bps` (`current-speed = <115200>;`, `pinctrl-0 = <&uart1_default>;`, `pinctrl-names = "default";`):
  - `RX = GPIO18` (nối với chân `TX` của Khối 2 / `GPIO17` của Khối 1)
  - `TX = GPIO17` (dự phòng)
  - `GND` nối chung giữa các board.

### B. Cấu trúc Frame nhị phân (`[Header 16B] + [Codebook] + [Payload]`, Big-Endian, MSB-first)
1. **Header (`16 byte`, `TX_FRAME_HEADER_SIZE = 16U`):**

| Offset | Kích thước | Kiểu | Trường | Giá trị / Ý nghĩa |
| :---: | :---: | :--- | :--- | :--- |
| `0` | 1 B | `uint8_t` | `magic_0` | `0xAA` |
| `1` | 1 B | `uint8_t` | `magic_1` | `0x55` |
| `2` | 1 B | `uint8_t` | `mode` | `0` = `ENCODER` (Canonical Huffman + Hamming 7,4) |
| `3` | 1 B | `uint8_t` | `stream` | `0` = `TEMP`, `1` = `HUMD` |
| `4..5` | 2 B | `uint16_t` BE | `seq_id` | Số thứ tự frame từ Tx |
| `6..7` | 2 B | `uint16_t` BE | `sample_count` | Số mẫu gốc trong luồng (mặc định `128`) |
| `8..9` | 2 B | `uint16_t` BE | `codebook_len` | Tổng số byte của phần `Codebook` (`2 + 2*K`) |
| `10..13` | 4 B | `uint32_t` BE | `payload_bit_count` | Tổng số bit Hamming hợp lệ trong `Payload` (bội số của `7`) |
| `14..15` | 2 B | `uint16_t` BE | `payload_len` | Số byte phần `Payload` (`(payload_bit_count + 7) / 8`) |

2. **Codebook (`codebook_len` byte):**
   - `codebook[0..1]` (`uint16_t` BE): `K = used_symbols_count` (`1 <= K <= 256`).
   - `codebook_len` phải bằng `2 + 2 * K` (nếu sai khác, báo lỗi `RX_ERR_BAD_FRAME`).
   - Tiếp theo là `K` cặp liên tiếp `(symbol: uint8_t, len: uint8_t)` theo thứ tự Canonical Huffman (`len` tăng dần, cùng `len` thì `symbol` tăng dần).
   - **Quy tắc tái tạo bảng từ mã Canonical Huffman:**
     - Gán `cur_code = 0`, `prev_len = entries[0].len`, từ mã của `entries[0]` là `0` (độ dài `prev_len` bit; kể cả trường hợp đặc biệt **`K == 1`** như luồng `TEMP` của Lô #1 có `symbol = 25, len = 1`, từ mã là `0`).
     - Với `i = 1 .. K - 1`: `cur_code = (cur_code + 1U) << (entries[i].len - prev_len)`, `prev_len = entries[i].len`.

3. **Payload (`payload_len` byte, chứa `payload_bit_count` bit hợp lệ đóng gói MSB-first):**
   - Bit thứ `bit_idx` (`0 <= bit_idx < payload_bit_count`) nằm ở:
     ```c
     uint8_t bit_val = (payload[bit_idx >> 3U] >> (7U - (bit_idx & 7U))) & 1U;
     ```
   - Chứa `num_blocks = payload_bit_count / 7U` từ mã Hamming(7,4) nối tiếp nhau. Các bit dư từ `payload_bit_count` đến `payload_len * 8 - 1` (0..7 bit cuối của byte cuối cùng) là **bit đệm `0` căn chỉnh byte**, phải bỏ qua.

---

## 4. Cơ sở toán học & Thuật toán giải mã chuẩn bit-level

### A. Tầng 1: Giải mã khối tuyến tính Hamming(7,4) (`LTTT06`, $c = [a \mid p_1]$)
Khối 1 dùng mã hệ thống $l = 7, k = 4, r = 3, R = 4/7, d_{\min} = 3$ với bit 6 là MSB (`a0`) và bit 0 là LSB (`p3`):
- **Ma trận sinh $G = [I_4 \mid P]$ (`0x45, 0x27, 0x16, 0x0B`):**
  - `g0 = [1 0 0 0 1 0 1]`
  - `g1 = [0 1 0 0 1 1 1]`
  - `g2 = [0 0 1 0 1 1 0]`
  - `g3 = [0 0 0 1 0 1 1]`
- **Ma trận kiểm tra chẵn lẻ $H = [P^T \mid I_3]$ (`0x74, 0x3A, 0x69`):**
  - `h0 = [1 1 1 0 1 0 0]` (`0x74`)
  - `h1 = [0 1 1 1 0 1 0]` (`0x3A`)
  - `h2 = [1 1 0 1 0 0 1]` (`0x69`)
- **Tính Syndrome $s = r \cdot H^T \pmod 2$ (3 bit `[s0 s1 s2]`):**
  - Với mỗi khối 7-bit `r` (`bit 6 .. bit 0`):
    - `s0 = popcount7(r & 0x74U) & 1U`
    - `s1 = popcount7(r & 0x3AU) & 1U`
    - `s2 = popcount7(r & 0x69U) & 1U`
    - `s = (s0 << 2U) | (s1 << 1U) | s2`
- **Bảng tra sửa lỗi 1 bit chuẩn theo $H$:**
  - `s = 0` (`000`) $\rightarrow$ `mask = 0x00` (Không lỗi)
  - `s = 1` (`001`) $\rightarrow$ `mask = 0x01` (Lỗi bit 0 / `p3`, cột 6)
  - `s = 2` (`010`) $\rightarrow$ `mask = 0x02` (Lỗi bit 1 / `p2`, cột 5)
  - `s = 3` (`011`) $\rightarrow$ `mask = 0x08` (Lỗi bit 3 / `a3`, cột 3)
  - `s = 4` (`100`) $\rightarrow$ `mask = 0x04` (Lỗi bit 2 / `p1`, cột 4)
  - `s = 5` (`101`) $\rightarrow$ `mask = 0x40` (Lỗi bit 6 / `a0`, cột 0)
  - `s = 6` (`110`) $\rightarrow$ `mask = 0x10` (Lỗi bit 4 / `a2`, cột 2)
  - `s = 7` (`111`) $\rightarrow$ `mask = 0x20` (Lỗi bit 5 / `a1`, cột 1)
  - Dạng mảng C hằng:
    ```c
    static const uint8_t s_syndrome_err_mask[8] = {0x00U, 0x01U, 0x02U, 0x08U, 0x04U, 0x40U, 0x10U, 0x20U};
    ```
- **Sửa lỗi & trích xuất 4 bit tin:**
  - `uint8_t corrected = (r ^ s_syndrome_err_mask[s & 7U]) & 0x7FU;`
  - `uint8_t nibble = (corrected >> 3U) & 0x0FU;` (lấy `[a0 a1 a2 a3]`).
  - Ghi lại từng nibble MSB-first vào buffer `huffman_rx_bitstream` (`total_huff_bits_cap = num_blocks * 4U`).
  - Thống kê bắt buộc trong `hamming74_dec_metrics_t`: `total_blocks`, `clean_blocks` (`s == 0`), `corrected_blocks` (`s != 0`), tổng bit xuất, tỷ lệ lỗi khối, và danh sách vị trí khối/bit đã được sửa (giới hạn lưu log gọn).

### B. Tầng 2: Giải mã Canonical Huffman (`LTTT05`)
- Tái tạo bảng giải mã trực tiếp từ `Codebook` nhận được trong frame (`symbol`, `len`, `canonical_code`).
- Duyệt từng bit MSB-first trên `huffman_rx_bitstream`:
  - Tích lũy `code_acc = (code_acc << 1U) | bit; cur_len++;`
  - So khớp `(code_acc, cur_len)` với bảng Canonical Huffman (hoặc dùng mảng `first_code[len]` / `count[len]` chuẩn Canonical để tra $O(L_{\max})$ không cấp phát cây con trỏ).
  - Khi khớp một ký hiệu: ghi vào `out_samples[decoded_count++] = symbol; code_acc = 0U; cur_len = 0U;`.
- **Điều kiện dừng BẮT BUỘC:**
  - **Dừng ngay lập tức khi `decoded_count == frame.sample_count` (`128` mẫu)** để bỏ qua `0..3` bit đệm `0` mà `hamming74_encode` có thể chèn ở cuối nhóm 4 bit cuối cùng (ví dụ: `HUMD` lô #1 có `227` bit Huffman $\rightarrow$ `57` nibble = `228` bit sau Hamming, thừa 1 bit đệm `0` ở cuối).
  - Nếu hết `num_blocks * 4` bit mà vẫn `decoded_count < sample_count`, hoặc `cur_len > HUFFMAN_MAX_CODE_LEN` không khớp từ mã nào (thường do kênh nhiễu gây $\ge 2$ bit lỗi trên một khối Hamming làm trượt đồng bộ), đánh dấu trạng thái `HUFFMAN_DEC_ERR_DESYNC` nhưng vẫn báo số mẫu đã giải mã được (`decoded_count / sample_count`).

---

## 5. Kiến trúc mã nguồn & Yêu cầu kỹ thuật nhúng (Embedded C17 / Zephyr)
1. **Cấu trúc thư mục đề xuất trong `firmware/decoder/`:**
   - `CMakeLists.txt` (dùng đúng cơ chế `ar qcs` tránh lỗi `ranlib.exe` khóa file trên Windows như `firmware/encoder/CMakeLists.txt`), `prj.conf`, `app.overlay`.
   - `src/main.c`: tối giản tuyệt đối (`#include "decoder_factory.h"` và `int main(void) { decoder_factory_run(); return 0; }`).
   - `src/decoder_factory.h` & `src/decoder_factory.c`: state machine điều phối nhận frame UART1, giải mã, ghép cặp theo lô, đo thời gian bằng `k_cycle_get_32()`.
   - `include/Rx/rx.h` & `rx.c`: driver nhận frame trên `DEVICE_DT_GET(DT_NODELABEL(uart1))` (bắt đồng bộ `0xAA 0x55`, timeout từng byte tránh treo vô hạn khi mất byte, đọc `Header 16B`, kiểm tra giới hạn buffer `codebook_len <= 514`, `payload_len <= 512`, đọc đủ `codebook` + `payload`).
   - `include/hamming74_decoder/hamming74_decoder.h` & `.c`: tính syndrome, sửa lỗi 1 bit, tách nibble, tự kiểm tra `G * H^T = 0` và `hamming74_dec_metrics_t`.
   - `include/huffman_decoder/huffman_decoder.h` & `.c`: parse serialized codebook, dựng mã Canonical, giải mã bitstream tới `sample_count`.
   - `include/decoder_logger/decoder_logger.h` & `.c`: in ma trận 128 mẫu, bảng phân bố xác suất, bảng mã Canonical Huffman tái tạo, thống kê Hamming(7,4), thống kê môi trường & cặp `(Temp, Humd)`, phát marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]`.
   - `include/control_pannel/control_pannel.h` & `.c`: hỗ trợ các lệnh qua Serial Console như `LISTEN` (chờ nhận frame UART1), `SELFTEST` (chạy kiểm thử nội bộ với dữ liệu mẫu + tiêm lỗi 1 bit không cần nối dây), `STATUS` / `IDLE`.
2. **Ràng buộc Embedded C17 & Zephyr:**
   - Không dùng `malloc`/`calloc`, không cấp phát mảng lớn trên stack; gom buffer (`codebook_buf`, `payload_buf`, `huffman_rx_buf`, `temp_rx[128]`, `humd_rx[128]`) vào `static` BSS.
   - Không viết bất kỳ mã CRC-8 hay CRC-32 nào (đúng yêu cầu toàn dự án).
   - Luôn ép kiểu `(double)` cho `float` và `(unsigned)` cho `size_t`/`uint32_t` trong `printk()`.
   - Hạn chế chú thích dư thừa; tuân thủ `.clang-format` (`BasedOnStyle: LLVM`, `ColumnLimit: 0`).

---

## 6. Yêu cầu hiển thị Serial & Lưu log kết quả
Khi giải mã xong từng frame và đủ 1 cặp `(TEMP + HUMD)` của lô, in ra Serial Console đầy đủ:
1. **Thông tin Frame nhận được & chuỗi bit nhận:** `Seq`, `Mode`, `Stream`, `SampleCount`, `CodebookLen`, `PayloadBits`, `PayloadLen`.
2. **Kết quả giải mã kênh Hamming(7,4):** số khối `total_blocks`, số khối sạch, số khối đã sửa 1 bit lỗi (`corrected_blocks`), vị trí bit lỗi đã sửa trên từng khối lỗi, thời gian giải mã Hamming (`us`).
3. **Bảng mã Canonical Huffman tái tạo & kết quả giải mã nguồn:** `K` ký hiệu, bảng `(STT | Gia tri | Hex | 8-bit | l_i | Tu ma)`, trạng thái giải mã (`128/128` mẫu hoặc lỗi desync), thời gian giải mã Huffman (`us`).
4. **Dữ liệu khôi phục 128 mẫu & Phân bố xác suất tại Rx:**
   - Ma trận `128` giá trị khôi phục của `TEMP` (`temp_rx[0..127]`) và `HUMD` (`humd_rx[0..127]`), trình bày 16 giá trị/dòng giống `logger.c`.
   - Bảng phân bố xác suất $p(x)$ tăng dần và Entropy $H(X)$ tái tạo từ dữ liệu sau giải mã.
5. **Tổng hợp Lô & Môi trường (sau khi nhận đủ cả `TEMP` và `HUMD`):**
   - Thống kê: `T_tb`, `T_min`, `T_max` ($^\circ\text{C}$); `RH_tb`, `RH_min`, `RH_max` ($\%\text{RH}$).
   - Bảng xem nhanh các cặp `(i, temp_rx[i], humd_rx[i])` tiêu biểu (hoặc đầy đủ khi yêu cầu).
   - Dòng `[CSV_DATA]` bên Decoder và cặp marker `[LOG_STAGE_START]` / `[LOG_STAGE_END]` để script Python `firmware/decoder/sourcepy/collect_decoder_logs.py` (nếu có) tự tách lưu vào `firmware/decoder/results/lo<N>/`.

---

## 7. Golden Test Vector & Tiêu chí nghiệm thu (Từ `lo1/transmit_uart.log`)

### A. Dữ liệu kiểm thử chuẩn (Lô #1 thực tế của Khối 1)
- **Frame 1 (`TEMP` — `48 byte`, `384 bit`, `Seq=1`, `Stream=0`, `SampleCount=128`, `Codebook=4B`, `Payload=28B / 224 bits`):**
  - Payload gồm `32` khối Hamming(7,4) toàn `0x00`, Codebook `(25, len=1)`.
  - **Kỳ vọng giải mã:** `temp_rx[0..127]` gồm đủ `128` giá trị `25`; `T_tb = 25.00 °C`, `H(T) = 0.0000`, `clean_blocks = 32/32`.
- **Frame 2 (`HUMD` — `76 byte`, `608 bit`, `Seq=2`, `Stream=1`, `SampleCount=128`, `Codebook=10B`, `Payload=50B / 399 bits`):**
  - Codebook: `K=4` (`55:1`, `56:2`, `53:3`, `54:3` $\rightarrow$ mã `0, 10, 110, 111`), Payload gồm `57` khối Hamming(7,4) (`399 bit` + `1 bit` đệm cuối byte thứ 50).
  - **Kỳ vọng giải mã:** `humd_rx[0..127]` khớp `100%` bảng trong `firmware/encoder/results/lo1/collect.log` (`53`: `8` mẫu, `54`: `24` mẫu, `55`: `61` mẫu, `56`: `35` mẫu); `RH_tb = 54.96 %RH`, `H(RH) = 1.7239`, `clean_blocks = 57/57`.

### B. Tiêu chí nghiệm thu bắt buộc
1. **Build sạch trên Zephyr:**
   ```powershell
   west build -p auto -b esp32s3_devkitc/esp32s3/procpu -s C:\Users\ADMIN\Documents\Decoder_and_Encoder\firmware\decoder -d C:\Users\ADMIN\Documents\Decoder_and_Encoder\build\decoder
   ```
   Phải thành công (`exit code 0`), `0` lỗi và `0` cảnh báo biên dịch (`-Wall`/`-Wdouble-promotion`).
2. **Kiểm thử tự động (`SELFTEST`) đạt 100%:**
   - Giải mã đúng nguyên vẹn `Frame 1` và `Frame 2` từ dữ liệu nhị phân của `lo1/transmit_uart.log`.
   - Tiêm lỗi **1 bit bất kỳ** (lần lượt tại từng vị trí `0..6`) vào mỗi khối Hamming(7,4) của `Payload` $\rightarrow$ Hamming Decoder phải phát hiện đúng vị trí, sửa sai toàn bộ và khôi phục **`128/128`** mẫu `TEMP` và `HUMD` khớp 100% bản gốc.
3. **Kiểm thử giao tiếp UART1 thực tế với Khối 1:**
   - Nối `GPIO17 (TX)` của Khối 1 sang `GPIO18 (RX)` của Khối 3 + chung `GND`.
   - Khi Khối 1 chạy `TRANSMIT_UART`, Khối 3 tự động bắt đúng cả 2 frame `TEMP` & `HUMD` và in đầy đủ kết quả giải mã của lô đo.
