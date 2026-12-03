# Module 3 — Máy Thu RX Decoder (`firmware/decoder`)

> **Nền tảng:** ESP32-S3, Zephyr RTOS.  
> **Vai trò:** Giải mã.

---

## 1. Kiến trúc luồng giải mã

```text
fixed_uart_frames.h (các frame [TX_UART] nhúng từ log sau Khối 2)
   │
   ▼
Kiểm tra Header 16 byte (0xAA 0x55, stream 0/1, sample_count <= 128, payload_bytes)
   │
   ▼
hamming74_decode(): Đọc từng từ mã 7 bit [d1 d2 d3 d4 p1 p2 p3]
   │  Tính syndrome s = [s1 s2 s3], sửa tối đa 1 bit lỗi/từ mã, tách 4 bit tin
   ▼
build_huffman_tree() & huffman_decode():
   │  Tái tạo cây Canonical từ (symbol, len), giải mã MSB-first đủ sample_count mẫu,
   │  kiểm tra bit đệm cuối (<= 3 bit, phải toàn 0)
   ▼
Ghép cặp (temp_rx[i], humd_rx[i]) & In [PAIRED_SAMPLES], [BATCH] / [STREAM_STATS]
```

> **Trạng thái hiện tại:** `firmware/decoder` đọc danh sách frame cố định trong `src/fixed_uart_frames.h` khi khởi động (chưa triển khai nhận trực tiếp qua UART1; đặc tả nâng cấp nhận UART1 thời gian thực nằm trong [Order_decoder.md](file:///C:/Users/ADMIN/Documents/Decoder_and_Encoder/Documents/Order_decoder.md)).

---

## 2. Tổ chức mã nguồn & Công cụ (`firmware/decoder/`)

- `CMakeLists.txt` & `prj.conf`: Cấu hình project `huffman_decoder_rx`, bật `CONFIG_SERIAL=y`, `CONFIG_CONSOLE=y`, `CONFIG_UART_CONSOLE=y`, `CONFIG_PRINTK=y`, `CONFIG_MAIN_STACK_SIZE=12288`.
- `src/decoder_fixed_uart.c`: Toàn bộ bộ giải mã C tĩnh (dùng các mảng `static` BSS gồm `huffman_payload[1024]`, `decoded_values[128]`, `huffman_tree[511]`, `temp_rx[128]`, `humd_rx[128]` để không cấp phát động và không tràn stack).
- `src/fixed_uart_frames.h`: Mảng hằng `fixed_frames[]` chứa các gói `[TX_UART]` (mặc định nhúng 2 frame từ `results/lo2/input/log1.txt`).
- `sourcepy/embed_uart_log.py`: Kiểm tra tính hợp lệ (`AA 55`, `mode`, `stream`, `sequence`, tổng byte `16 + codebook_bytes + payload_bytes`) từ một file log `[TX_UART]` và sinh lại `src/fixed_uart_frames.h`.
- `sourcepy/organize_run.py`: Lưu file input và output terminal vào thư mục mới `results/lo<N>/{input, output}`.
- `results/`: Lưu 5 lượt chạy thực nghiệm (`lo1`–`lo5`) và bảng tổng hợp `summary.csv`.
- `docs/Tom_tat_kien_thuc_module.tex` & `.pdf`: Tài liệu tóm tắt lý thuyết toán học của module decoder.

---

## 3. Chi tiết thuật toán giải mã trong `decoder_fixed_uart.c`

### A. Giải mã Hamming(7,4) (`hamming74_decode`)
- Với mỗi từ mã 7 bit $r = [r_0\, r_1\, r_2\, r_3\, r_4\, r_5\, r_6]$ tương ứng $[d_1\, d_2\, d_3\, d_4\, p_1\, p_2\, p_3]$:
  - $s_1 = r_0 \oplus r_1 \oplus r_2 \oplus r_4$
  - $s_2 = r_1 \oplus r_2 \oplus r_3 \oplus r_5$
  - $s_3 = r_0 \oplus r_1 \oplus r_3 \oplus r_6$
- Ánh xạ syndrome `s = (s1 << 2) | (s2 << 1) | s3` theo bảng `syndrome_for_position[7] = {5, 7, 6, 3, 4, 2, 1}`: khi `s != 0`, đảo bit lỗi duy nhất tại vị trí tương ứng và tăng `corrected_words`.

### B. Tái tạo cây & Giải mã Canonical Huffman (`build_huffman_tree`, `huffman_decode`)
- Đọc `symbol_count` (`uint16_t` BE) và `K` cặp `(symbol, length)` theo đúng thứ tự `(length tăng dần, symbol tăng dần)`.
- Tính mã canonical `code = (code + 1) << (length - previous_length)` và chèn vào cây nhị phân `huffman_tree[511]`.
- Kiểm tra tính đầy đủ của cây: nếu `K == 1` thì `length == 1`; nếu `K > 1` phải thỏa mãn bất đẳng thức Kraft chặt (`code + 1 == 1 << previous_length`).
- Đọc từng bit MSB-first từ `huffman_payload`:
  - Khi đi tới nút lá, xuất `symbol` và quay về gốc `node = 0`.
  - Khi `written == expected_samples` (`128`), kiểm tra phần bit dư cuối do đóng gói nibble Hamming(7,4): `padding_bits <= 3` và toàn bộ phải bằng `0` (`trailing_bits_are_zero()`), nếu sai trả về `DECODE_WRONG_OUTPUT_SIZE`.
  - Các mã trạng thái (`decode_status_t`): `DECODE_OK`, `DECODE_BAD_ARGUMENT`, `DECODE_BAD_BIT_LENGTH`, `DECODE_BAD_CODEBOOK`, `DECODE_INVALID_PREFIX`, `DECODE_TRUNCATED_CODE`, `DECODE_WRONG_OUTPUT_SIZE`.
- Tính `min / avg / max` bằng số học nguyên fixed-point `(sum * 100 + count / 2) / count` để in 2 chữ số thập phân mà không phụ thuộc `float` `printf`.

---

## 4. Tổng hợp kết quả thực nghiệm (`firmware/decoder/results/summary.csv`)

| Lượt | Input | Số frame | Mẫu TEMP | Mẫu HUMD | Trạng thái | Ghi chú thực tế |
| :---: | :--- | :---: | :---: | :---: | :--- | :--- |
| `lo1` | `channel_result.txt` | 1 | 128 | — | `RECOVERED_WITH_CODEBOOK` | Khôi phục thành công `TEMP` đơn ký hiệu |
| `lo2` | `log1.txt` | 2 | 128 | 126 | `PARTIAL` | `TEMP` đủ `128/128`; `HUMD` dừng ở `126/128` do nhiễu vượt ngưỡng 1 bit/khối |
| `lo3` | `log2.txt` | 2 | 128 | 128 | `OK` | Cả `TEMP` và `HUMD` đủ `128/128`, in bảng ghép cặp `[PAIRED_SAMPLES]` |
| `lo4` | `log3.txt` | 2 | 128 | 128 | `HUMD_PADDING_ERROR` | `HUMD` đọc đủ `128` symbol nhưng bit đệm cuối khác `0` do lỗi bit cuối |
| `lo5` | `log4.txt` | 0 | 0 | 0 | `EMPTY` | File log đầu vào rỗng |

---
