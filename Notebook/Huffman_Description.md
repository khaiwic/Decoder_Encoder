# THUẬT TOÁN MÃ HÓA  & gIẢINGUỒN HUFFMAN (HUFFMAN SOURCE CODING)

> **Môn học:** Lý thuyết Thông tin  
> **Dự án:** Hệ thống truyền thông tin trên 3 ESP32-S3 sử dụng cảm biến SHT30  
> **Khối Encoder:** Máy phát TX [`firmware/encoder`]
> **Khối Decoder:** Máy thu RX [`firmware/decoder`]  

---

## 1. Mục tiêu

### 1.1. Khái niệm Mã hóa nguồn (Source Coding)
Mã hóa nguồn là quá trình biểu diễn thông tin từ nguồn phát bằng một chuỗi ký hiệu nhị phân (bit) sao cho **số bit trung bình dùng để biểu diễn một tin là nhỏ nhất**, bằng cách loại bỏ tính dư thừa thống kê (statistical redundancy) của dữ liệu.

### 1.2. Vị trí trong chuỗi truyền tin
```text
[SHT30 -> temp[128], humd[128]] ---> [Canonical Huffman Encoder] ---> [Hamming(7,4) Encoder] ---> [UART1 TX]
                                                    |
                                                    v
[Canonical Huffman Decoder] <--- [Hamming(7,4) Decoder] <--- [Kênh BPSK + AWGN (ESP-Channel)]
```

- **Thu thập & tiền xử lý tại Khối 1 (`factory.c`, `sht30_driver.c`):** Cảm biến SHT30 được đọc ở chế độ Single-Shot (`0x2400`) trả về 6 byte I²C (`T_MSB, T_LSB, CRC_T, RH_MSB, RH_LSB, CRC_RH`; bỏ qua 2 byte CRC-8 của cảm biến), quy đổi sang nhiệt độ ($^\circ\text{C}$) và độ ẩm ($\%\text{RH}$), sau đó làm tròn nửa lên và kẹp ngưỡng thành **2 luồng 8-bit độc lập** (`1 byte/mẫu`):
  - `temp[128]`: nhiệt độ ($0 \dots 255\;\circ\text{C}$, `stream = 0`).
  - `humd[128]`: độ ẩm ($0 \dots 100\;\%\text{RH}$, `stream = 1`).
- **Đầu vào của Huffman Encoder:** Với cỡ lô cố định `SHT30_BATCH_SAMPLE_COUNT = 128` mẫu (chu kỳ lấy mẫu `1000 ms`), mỗi lần gọi `huffman_encode()` xử lý **$N = 128$ byte** ($1.024$ bit) của một luồng (`TEMP` hoặc `HUMD`). Mỗi lô đo phát đi gồm 2 frame độc lập (tổng `256` byte gốc).
- **Đầu ra:** Luồng bit nén có độ dài biến thiên (Variable-length bitstream, đóng gói MSB-first) kèm theo **Canonical Codebook** để máy thu (RX) tái tạo lại bảng mã và giải mã chính xác $100\%$ (Lossless Compression) khi kênh không có lỗi tồn dư.

---

## 2. Cơ sở Lý thuyết Thông tin

### 2.1. p(x) and I(p(x)).  
Xác suất xuất hiện của ký hiệu $s_i$ là:
$$P(s_i) = \frac{f(s_i)}{N}$$

Lượng tin riêng của ký hiệu $p_i$:
$$I(s_i) = -\log_2 P(s_i) \quad (\text{bit})$$

### 2.2. Entropy của Nguồn tin $H(X)$
Entropy biểu thị lượng tin trung bình chứa trong một byte của dữ liệu SHT30:
$$H(X) = -\sum_{i=1}^{M} P(x_i) \log_2 P(x_i) \quad (\text{bit/byte})$$

### 2.3. Định lý Mã hóa nguồn Shannon và Hiệu suất mã hóa
Độ dài từ mã trung bình $\bar{L}$ của mã Huffman tối ưu thỏa mãn:
$$H(X) \le \bar{L} < H(X) + 1 \quad (\text{bit/byte})$$
Trong đó:
$$\bar{L} = \sum_{i=1}^{M} P(s_i) \cdot l_i$$
*($l_i$ là độ dài từ mã nhị phân gán cho byte $s_i$).*

Hiệu suất mã hóa nguồn:
$$\eta = \frac{H(X)}{\bar{L}} \le 1$$
---

## 3. Quy trình Thuật toán Canonical Huffman tại Máy phát (TX)

```mermaid
flowchart TD
    A["1. Thống kê tần suất (s_freq[256]) & tính H(X)"] --> B["2. Xây dựng Cây Huffman (Min-Heap s_heap)"]
    B --> C["3. Lấy độ dài & Chuẩn hóa Canonical Codebook"]
    C --> D["4. Đóng gói Bitstream nén (MSB-first)"]
    D --> E["5. Đóng gói Header 16B & Codebook (tx.c)"]
```

### Bước 1: Thống kê tần số xuất hiện (Histogram) & Entropy
- Khởi tạo mảng đếm tần suất tĩnh `s_freq[256] = {0}`.
- Duyệt qua toàn bộ `in_len` ($N = 128$) byte của luồng dữ liệu đầu vào và tăng bộ đếm tương ứng: `s_freq[in_data[i]]++`.
- Tính trực tiếp Entropy $H(X)$ trên phân bố vừa thu được và đếm tổng số ký hiệu phân biệt có mặt (`used_symbols`, $M \le 256$).

### Bước 2: Xây dựng Cây nhị phân Huffman (Huffman Tree)
1. Tạo một nút lá trong mảng tĩnh `s_tree_nodes[512]` cho mỗi ký hiệu có $f(s_i) > 0$.
2. Đưa tất cả nút lá vào **hàng đợi ưu tiên nhỏ nhất (`min_heap_t s_heap`)** với khóa ưu tiên là tần suất `weight`.
3. Xử lý các trường hợp:
   - Nếu `used_symbols == 1` (tất cả 128 mẫu trùng một giá trị): bỏ qua bước ghép cây, gán thẳng độ dài từ mã $l = 1$ bit (`(depth == 0) ? 1U : depth`).
   - Nếu `used_symbols > 1`: lặp đến khi `s_heap` chỉ còn đúng **1 nút** (nút gốc `root_idx`):
     - Lấy ra 2 nút có tần suất nhỏ nhất: `left` và `right`.
     - Tạo nút cha mới có trọng số `weight[left] + weight[right]`, gán 2 con và đẩy ngược vào `s_heap`.

### Bước 3: Tính độ dài & Sinh bảng mã Canonical Huffman
- Duyệt cây từ `root_idx` bằng DFS (`compute_tree_depths()`) để lấy độ dài từ mã tối ưu $l_i$ cho từng ký hiệu `s_raw_lengths[symbol]` (bảo đảm **đặc tính tiền tố / Prefix-free**: không có từ mã nào là tiền tố của từ mã khác).
- Gom $M$ cặp `(symbol, len)` vào `out_book->entries[]` và sắp xếp bằng `qsort()` theo thứ tự tăng dần của `(len, symbol)`.
- Sinh bảng mã **Canonical Huffman** xác định duy nhất từ danh sách độ dài:
  - Ký hiệu đầu tiên (`i = 0`) nhận từ mã toàn bit `0` (`cur_code = 0`) với độ dài `prev_len = entries[0].len`.
  - Với mỗi ký hiệu kế tiếp (`i >= 1`), tính từ mã Canonical bằng phép tăng và dịch trái:
    $$\text{cur\_code} = (\text{cur\_code} + 1) \ll (\text{cur\_len} - \text{prev\_len})$$

### Bước 4: Đóng gói dòng bit (Bitstream Packing MSB-first)
- Duyệt lại `in_len` byte đầu vào, tra `(s_canonical_codes[sym], s_canonical_lens[sym])` và ghi từng bit theo thứ tự **MSB-first**:
  `out_bitstream[bit_pos >> 3U] |= (1U << (7U - (bit_pos & 7U)))`.
- Lưu tổng số bit nén hợp lệ `coded_valid_bits = bit_pos` và số byte đã đóng gói `coded_bytes_count = (bit_pos + 7U) / 8U`. Các bit còn dư ở byte cuối mặc định mang giá trị `0` (zero-padding).

---

## 4. Hợp đồng Chia sẻ Codebook & Khung truyền UART giữa TX và RX

Để tối ưu băng thông và đồng bộ tuyệt đối giữa Khối 1 (TX) và Khối 3 (RX) mà không cần gửi cấu trúc con trỏ cây, hệ thống sử dụng **Canonical Huffman Codebook** tuần tự hóa qua hàm `huffman_serialize_codebook()`:

- **2 byte đầu (`uint16_t` Big-Endian):** `used_symbols_count` ($M$).
- **Theo sau là $M$ cặp `(symbol: uint8_t, len: uint8_t)`:** tổng dung lượng `codebook_bytes = 2 + 2 * M` byte, đã được sắp tăng dần theo `(len, symbol)`.

Dữ liệu sau Huffman được mã hóa tiếp qua **Hamming(7,4)** với từ mã hệ thống $c = [a_1 a_2 a_3 a_4 \mid p_1 p_2 p_3]$ và đóng gói vào khung truyền UART thống nhất (tất cả trường nhiều byte dùng **Big-Endian**, **không** chèn CRC):

| Offset | Kích thước | Trường | Giá trị / Ý nghĩa |
| :---: | :---: | :--- | :--- |
| `0..1` | 2 B | `magic` | `0xAA`, `0x55` |
| `2` | 1 B | `mode` | `0` = `ENCODER` |
| `3` | 1 B | `stream` | `0` = `TEMP`, `1` = `HUMD` |
| `4..5` | 2 B | `seq_id` | Số thứ tự frame (`uint16_t` BE) |
| `6..7` | 2 B | `sample_count` | `128` (`uint16_t` BE) |
| `8..9` | 2 B | `codebook_bytes` | `2 + 2 * used_symbols_count` (`uint16_t` BE) |
| `10..13` | 4 B | `payload_bits` | Số bit Hamming(7,4) hợp lệ (`uint32_t` BE, bội của `7`) |
| `14..15` | 2 B | `payload_bytes` | `ceil(payload_bits / 8)` (`uint16_t` BE) |

**Phía Máy thu RX** [decoder_fixed_uart.c]:
1. Sau khi `hamming74_decode()` sửa lỗi đơn và trích lại chuỗi bit Huffman nén, RX đọc `codebook_bytes` để tái tạo đúng bảng mã Canonical và dựng cây nhị phân `build_huffman_tree()`.
2. Hàm `huffman_decode()` duyệt cây theo từng bit MSB-first cho tới khi thu đủ `sample_count` ($128$) ký hiệu, đồng thời kiểm tra `code_bits <= 32` và các bit đệm cuối (`padding_bits`) đều là `0`.

---

## 5. Cấu trúc Dữ liệu Thực tế trong Mã nguồn

### 5.1. Module `huffman_encoder` tại TX [`huffman_encoder.h`]
```c
#ifndef HUFFMAN_ENCODER_H
#define HUFFMAN_ENCODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HUFFMAN_MAX_SYMBOLS 256U
#define HUFFMAN_MAX_CODE_LEN 32U

typedef enum {
  HUFFMAN_OK = 0,
  HUFFMAN_ERR_PARAM = -1,
  HUFFMAN_ERR_EMPTY = -2,
  HUFFMAN_ERR_BUF_OVERFLOW = -3
} huffman_status_t;

/* Cặp (symbol, code_length) dùng để tái tạo cây Canonical Huffman tại RX */
typedef struct {
  uint8_t symbol; /* Giá trị byte ký hiệu (0..255) */
  uint8_t len;    /* Độ dài từ mã Huffman nhị phân (bit) */
} huffman_book_entry_t;

typedef struct {
  uint16_t used_symbols_count;
  huffman_book_entry_t entries[HUFFMAN_MAX_SYMBOLS];
} huffman_codebook_t;

typedef struct {
  size_t raw_bytes_count;
  size_t coded_valid_bits;
  size_t coded_bytes_count;
  size_t codebook_bytes_size;
  float entropy;
  float avg_code_len;
  float coding_efficiency;
  float payload_comp_ratio;
  float net_comp_ratio;
} huffman_metrics_t;

huffman_status_t huffman_encode(const uint8_t *in_data, size_t in_len, uint8_t *out_bitstream, size_t max_out_len, huffman_codebook_t *out_book, huffman_metrics_t *metrics);
int huffman_serialize_codebook(const huffman_codebook_t *book, uint8_t *out_buf, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif
```

### 5.2. Cấu trúc giải mã Huffman tại RX ([`decoder_fixed_uart.c`])
- `huffman_node_t`: nút cây giải mã (`int16_t child[2]`, `int16_t symbol` với `-1` là nút trong), cấp phát tĩnh trong `huffman_tree[511]`.
- `decode_status_t`: các trạng thái trả về gồm `DECODE_OK`, `DECODE_BAD_ARGUMENT`, `DECODE_BAD_BIT_LENGTH`, `DECODE_BAD_CODEBOOK`, `DECODE_INVALID_PREFIX`, `DECODE_TRUNCATED_CODE`, `DECODE_WRONG_OUTPUT_SIZE`.
- `huffman_result_t`: báo cáo trạng thái giải mã cùng `decoded_bytes`, `bits_consumed`, và `padding_bits`.

---

## 6. Phân tích Hiện tượng Thực nghiệm

### 6.1. Hiện tượng "Nén âm" (Negative Compression) trên Bản tin ngắn
- Mỗi frame chỉ chứa $N = 128$ mẫu/luồng (`raw_bytes_count = 128` byte). Nếu nhiệt độ/độ ẩm biến thiên đều làm số ký hiệu phân biệt $M$ tăng cao, phần Codebook đi kèm (`codebook_bytes_size = 2 + 2M`) có thể chiếm tới vài chục byte.
- Cần phân biệt rõ hai chỉ số được tính sẵn trong `huffman_metrics_t`:
  - **Tỷ lệ nén thuần trên payload (`payload_comp_ratio`):**
    $$\text{PayR} = \frac{\text{raw\_bytes\_count} \times 8}{\text{coded\_valid\_bits}}$$
  - **Tỷ lệ nén thực tế có tính Codebook (`net_comp_ratio`):**
    $$\text{NetR} = \frac{\text{raw\_bytes\_count}}{\text{coded\_bytes\_count} + \text{codebook\_bytes\_size}}$$
- Tổng dung lượng toàn frame truyền trên UART sau mã hóa kênh:
  $$\text{Dung lượng toàn frame} = \text{Header}\,(16\text{ B}) + \text{Codebook}\,(2 + 2M\text{ B}) + \text{Payload Hamming(7,4)}$$
  có thể **lớn hơn $128$ byte gốc** ($\text{NetR} < 1$) khi $M$ lớn hoặc kể cả khi $\text{PayR} > 1$.
- **Ý nghĩa học thuật:** Đây là minh chứng thực nghiệm rõ nét để phân biệt giữa **nén payload thuần túy** với **chi phí siêu dữ liệu (Codebook + Header) và dự phòng kênh** trên bản tin kích thước ngắn.

### 6.2. Tính nhạy cảm của Huffman với Nhiễu Kênh (Lý do cần Hamming(7,4) đứng sau)
- Mã Huffman có độ dài biến thiên (Variable-length). Kênh **BPSK + AWGN** tại `ESP-Channel` chỉ gây lật bit trong `payload_bits` (giữ nguyên `Header 16B`, `Codebook` và bit đệm). Nếu một bit trong chuỗi Huffman sau kênh vẫn bị sai ($0 \rightarrow 1$ hoặc $1 \rightarrow 0$), máy thu RX sẽ:
  1. Nhận diện sai ký hiệu hiện tại.
  2. Bị lệch ranh giới từ mã (mất đồng bộ pha bit).
  3. Lan truyền lỗi sang hàng loạt ký hiệu kế tiếp (**Error Propagation**), dẫn đến các lỗi `DECODE_INVALID_PREFIX`, `DECODE_TRUNCATED_CODE` hoặc `DECODE_WRONG_OUTPUT_SIZE`.
- **Kết luận:** Hệ thống đặt bộ mã hóa kênh **Hamming(7,4)** dạng hệ thống $c = [a_1 a_2 a_3 a_4 \mid p_1 p_2 p_3]$ ngay sau Huffman để tự động sửa tối đa **1 bit lỗi trên mỗi từ mã 7 bit** trước khi đưa vào `huffman_decode()`. Chỉ khi nhiễu AWGN mạnh gây ra $\ge 2$ bit lỗi trong cùng một khối 7 bit (vượt khả năng sửa của Hamming(7,4)), lỗi mới lọt vào tầng Huffman và làm xuất hiện hiện tượng trượt đồng bộ.
