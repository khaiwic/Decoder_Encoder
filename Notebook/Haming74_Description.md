# THUẬT TOÁN MÃ HÓA KÊNH HAMMING(7,4) HỆ THỐNG (SYSTEMATIC HAMMING CODE)

> **Môn học:** Lý thuyết Thông tin  
> **Dự án:** Hệ thống truyền thông tin trên 3 ESP32-S3 sử dụng cảm biến SHT30  
> **Khối encoder:** Máy phát TX [`firmware/encoder`]
> **Khối decoder:** Máy thu RX [`firmware/decoder`]
---

## 1. Giới thiệu

### 1.1. Vị trí trong chuỗi truyền tin
Trong hệ thống truyền tin 3 khối (`TX -> CHANNEL -> RX`):
- **Canonical Huffman Encoder:** Đóng vai trò **Mã hóa nguồn** (Source Coding), nén độc lập từng luồng 8-bit `temp[128]` và `humd[128]` để giảm độ dài bitstream trung bình.
- **Hamming(7,4) Encoder:** Đóng vai trò **Mã hóa kênh** (Channel Coding). Dòng bit sau nén Huffman rất nhạy với nhiễu (chỉ 1 bit sai cũng có thể làm lệch ranh giới từ mã và gây lan truyền lỗi hàng loạt khi giải mã Huffman). Hamming(7,4) bổ sung các bit kiểm tra chẵn lẻ có cấu trúc để máy thu (RX) **tự phát hiện và tự sửa lỗi đơn** sau khi tín hiệu đi qua kênh **BPSK + AWGN** tại `ESP-Channel` (tương đương xác suất lật bit thô sau quyết định cứng $p_e = Q(1/\sigma)$).

```text
[SHT30 -> temp[128], humd[128]] ---> [Canonical Huffman Encoder] ---> [Hamming(7,4) Encoder] ---> [UART1 TX]
                                                    |
                                                    v
[Canonical Huffman Decoder] <--- [Hamming(7,4) Decoder] <--- [Kênh BPSK + AWGN (ESP-Channel)]
```

### 1.2. Các thông số kỹ thuật cốt lõi
- **Khối đầu vào ($k$):** $k = 4$ bit thông tin (`HAMMING74_K`, ký hiệu $a = [a_1, a_2, a_3, a_4]$).
- **Độ dài từ mã ($l$):** $l = 7$ bit sau mã hóa (`HAMMING74_L`, từ mã $c = [c_1, c_2, c_3, c_4, c_5, c_6, c_7]$).
- **Số bit kiểm tra ($r = l - k$):** $r = 3$ bit kiểm tra (`HAMMING74_R`, ký hiệu $p = [p_1, p_2, p_3]$).
- **Số từ mã hợp lệ ($M = 2^k$):** $M = 16$ từ mã (`HAMMING74_LUT_SIZE`).
- **Tốc độ mã (Code Rate $R$):**
  $$R = \frac{k}{l} = \frac{4}{7} \approx 0.5714 \quad (\texttt{HAMMING74\_CODE\_RATE} = 0.57142857\text{f})$$
  *Ý nghĩa:* Tăng dung lượng payload thêm $75\%$ ($\frac{7}{4} = 1.75\times$) để đổi lấy khả năng tự sửa lỗi trên đường truyền.
- **Khoảng cách Hamming tối thiểu ($d_{\min}$):** $d_{\min} = 3$.
- **Khả năng kiểm soát lỗi (`hamming74_params_t`):**
  - **Phát hiện lỗi (`detect_cap`):** $t_{\text{det}} = d_{\min} - 1 = 2$ bit lỗi trên một từ mã 7 bit.
  - **Sửa lỗi (`correct_cap`):** $t_{\text{cor}} = \left\lfloor \frac{d_{\min} - 1}{2} \right\rfloor = 1$ bit lỗi trên một từ mã 7 bit.

---

## 2. Cơ sở Toán học của Hamming(7,4) Hệ thống

Mã tuyến tính được gọi là **hệ thống (systematic)** khi các bit thông tin gốc giữ nguyên vị trí cố định trong từ mã. Dự án sử dụng quy ước chuẩn LTTT06: **4 bit thông tin đứng trước, 3 bit kiểm tra đứng sau** (`bit 6 = a1 .. bit 0 = p3`):

$$c = [a \mid p] = [a_1, a_2, a_3, a_4 \mid p_1, p_2, p_3]$$

### 2.1. Phương trình tính Parity Bits
Trên trường Galois $\mathrm{GF}(2)$ (phép cộng Modulo-2 / XOR $\oplus$), 3 bit kiểm tra được tính trong `hamming74_calc_parity()` như sau:

$$\begin{cases}
p_1 = a_1 \oplus a_2 \oplus a_3 \\
p_2 = a_2 \oplus a_3 \oplus a_4 \\
p_3 = a_1 \oplus a_2 \oplus a_4
\end{cases}$$

### 2.2. Ma trận sinh $G$ và Ma trận kiểm tra $H$
Mã hóa vector hàng thông tin $a = [a_1, a_2, a_3, a_4]$ ($1 \times 4$) thành từ mã $c = a \cdot G \pmod 2$ ($1 \times 7$) với ma trận sinh $G = [I_4 \mid P]$ (lưu dưới dạng 4 hàng 7-bit trong `s_gen_rows[4] = {0x45, 0x27, 0x16, 0x0B}`):

$$G = \begin{bmatrix} I_4 & \vert & P \end{bmatrix} = \begin{bmatrix}
1 & 0 & 0 & 0 & \vdots & 1 & 0 & 1 \\
0 & 1 & 0 & 0 & \vdots & 1 & 1 & 1 \\
0 & 0 & 1 & 0 & \vdots & 1 & 1 & 0 \\
0 & 0 & 0 & 1 & \vdots & 0 & 1 & 1
\end{bmatrix} \begin{matrix} \rightarrow \texttt{0x45} \\ \rightarrow \texttt{0x27} \\ \rightarrow \texttt{0x16} \\ \rightarrow \texttt{0x0B} \end{matrix}$$

Ma trận kiểm tra chẵn lẻ $H = [P^T \mid I_3]$ ($3 \times 7$, lưu trong `s_chk_rows[3] = {0x74, 0x3A, 0x69}`):

$$H = \begin{bmatrix} P^T & \vert & I_3 \end{bmatrix} = \begin{bmatrix}
1 & 1 & 1 & 0 & \vdots & 1 & 0 & 0 \\
0 & 1 & 1 & 1 & \vdots & 0 & 1 & 0 \\
1 & 1 & 0 & 1 & \vdots & 0 & 0 & 1
\end{bmatrix} \begin{matrix} \rightarrow \texttt{0x74} \\ \rightarrow \texttt{0x3A} \\ \rightarrow \texttt{0x69} \end{matrix}$$

Mọi từ mã hợp lệ $c = a \cdot G$ luôn thỏa mãn điều kiện trực giao (`g_ht_zero = true` trong `hamming74_compute_params()`):
$$G \cdot H^T = 0_{4 \times 3} \pmod 2 \implies c \cdot H^T = [0, 0, 0]$$

---

## 3. Bảng tra cứu toàn bộ 16 từ mã (`s_hamming74_lut`)

Do chỉ có $2^4 = 16$ tổ hợp đầu vào (từ `0x0` đến `0xF`), [hamming74_encoder.c](file:///c:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/encoder/include/hamming74_encoder/hamming74_encoder.c) lập sẵn bảng tra cứu `s_hamming74_lut[16]` để mã hóa mỗi nibble trong $O(1)$:

| Nibble gốc ($a_1 a_2 a_3 a_4$) | Hex gốc | Parity ($p_1 p_2 p_3$) | Từ mã 7 bit ($a_1 a_2 a_3 a_4 p_1 p_2 p_3$) | Hex 7 bit |
| :---: | :---: | :---: | :---: | :---: |
| `0 0 0 0` | `0x0` | `0 0 0` | `0000000` | `0x00` |
| `0 0 0 1` | `0x1` | `0 1 1` | `0001011` | `0x0B` |
| `0 0 1 0` | `0x2` | `1 1 0` | `0010110` | `0x16` |
| `0 0 1 1` | `0x3` | `1 0 1` | `0011101` | `0x1D` |
| `0 1 0 0` | `0x4` | `1 1 1` | `0100111` | `0x27` |
| `0 1 0 1` | `0x5` | `1 0 0` | `0101100` | `0x2C` |
| `0 1 1 0` | `0x6` | `0 0 1` | `0110001` | `0x31` |
| `0 1 1 1` | `0x7` | `0 1 0` | `0111010` | `0x3A` |
| `1 0 0 0` | `0x8` | `1 0 1` | `1000101` | `0x45` |
| `1 0 0 1` | `0x9` | `1 1 0` | `1001110` | `0x4E` |
| `1 0 1 0` | `0xA` | `0 1 1` | `1010011` | `0x53` |
| `1 0 1 1` | `0xB` | `0 0 0` | `1011000` | `0x58` |
| `1 1 0 0` | `0xC` | `0 1 0` | `1100010` | `0x62` |
| `1 1 0 1` | `0xD` | `0 0 1` | `1101001` | `0x69` |
| `1 1 1 0` | `0xE` | `1 0 0` | `1110100` | `0x74` |
| `1 1 1 1` | `0xF` | `1 1 1` | `1111111` | `0x7F` |

---

## 4. Giải mã Hội chứng (Syndrome Decoding) tại Máy thu RX

### 4.1. Tính Syndrome $S = r \cdot H^T = [s_1, s_2, s_3]$
$$\begin{cases}
s_1 = r_1 \oplus r_2 \oplus r_3 \oplus r_5 \\
s_2 = r_2 \oplus r_3 \oplus r_4 \oplus r_6 \\
s_3 = r_1 \oplus r_2 \oplus r_4 \oplus r_7
\end{cases}$$

Giá trị số nguyên 3-bit `syndrome = (s1 << 2) | (s2 << 1) | s3` tương ứng trực tiếp với các cột của ma trận $H$ (`syndrome_for_position[7] = { 5, 7, 6, 3, 4, 2, 1 }`):

| `syndrome` (nhị phân) | Giá trị thập phân | Cột khớp trong $H$ | Vị trí bit lỗi | Hành động tại RX |
| :---: | :---: | :---: | :---: | :--- |
| `000` | `0` | — | Không có lỗi | Giữ nguyên `[r[0], r[1], r[2], r[3]]` |
| `101` | `5` | Cột 1 | `r[0]` ($a_1$) | Lật bit `r[0] ^= 1`, tăng `corrected_words` |
| `111` | `7` | Cột 2 | `r[1]` ($a_2$) | Lật bit `r[1] ^= 1`, tăng `corrected_words` |
| `110` | `6` | Cột 3 | `r[2]` ($a_3$) | Lật bit `r[2] ^= 1`, tăng `corrected_words` |
| `011` | `3` | Cột 4 | `r[3]` ($a_4$) | Lật bit `r[3] ^= 1`, tăng `corrected_words` |
| `100` | `4` | Cột 5 | `r[4]` ($p_1$) | Lật bit `r[4] ^= 1`, tăng `corrected_words` |
| `010` | `2` | Cột 6 | `r[5]` ($p_2$) | Lật bit `r[5] ^= 1`, tăng `corrected_words` |
| `001` | `1` | Cột 7 | `r[6]` ($p_3$) | Lật bit `r[6] ^= 1`, tăng `corrected_words` |

### 4.2. Giới hạn khi có $\ge 2$ bit lỗi trong một từ mã 7 bit
Hamming(7,4) là **mã hoàn hảo (perfect code)** vì $1 + \binom{7}{1} = 8 = 2^3$: toàn bộ 7 giá trị syndrome khác `0` đều đã ánh xạ 1-1 tới 7 vị trí lỗi đơn. Do đó, nếu nhiễu AWGN mạnh làm lật $\ge 2$ bit trong cùng một khối 7 bit, vector syndrome vẫn rơi vào một trong các cột đơn và bộ giải mã sẽ **sửa nhầm sang vị trí khác (miscorrection)**. Lỗi còn sót này sau đó truyền sang bộ giải mã Huffman và dễ gây trượt đồng bộ tiền tố.

---

## 5. Đóng gói Bitstream (MSB-first) & Khung truyền UART

Vì mỗi từ mã Hamming(7,4) dài **7 bit** còn UART truyền theo đơn vị **byte (8 bit)**, hàm `hamming74_encode()` sử dụng **đóng gói bitstream liên tục MSB-first**:

1. **Chia nibble đầu vào:** Chuỗi bit Huffman đầu vào dài `in_bits_count` được tách thành `in_nibbles = (in_bits_count + 3U) / 4U` khối 4 bit. Nếu `in_bits_count` không chia hết cho `4`, các bit thiếu ở phía LSB của nibble cuối được đệm `0`.
2. **Xếp liên tiếp các từ mã 7 bit:**
   - Tổng số bit hợp lệ sau Hamming luôn là bội của `7`:
     $$\texttt{payload\_bits} = \texttt{in\_nibbles} \times 7$$
   - Tổng số byte đóng gói trên UART:
     $$\texttt{payload\_bytes} = \left\lceil \frac{\texttt{payload\_bits}}{8} \right\rceil = \frac{\texttt{payload\_bits} + 7}{8}$$
   - Mọi bit dư ở cuối byte sau cùng luôn là `0` (zero-padding).
   - Chu kỳ căn chỉnh tự nhiên: $8 \text{ từ mã } \times 7\text{ bit} = 56\text{ bit} = 7\text{ byte}$.
3. **Ví dụ kiểm chứng trong `hamming74_run_self_test()`:**
   - Đầu vào `4` byte (`32` bit = `8` nibble): `{0x12, 0x34, 0x56, 0x78}`
   - Đầu ra `56` bit = `7` byte: `{0x16, 0x58, 0xEA, 0x75, 0x8C, 0x5D, 0x45}`
4. **Liên kết với Header UART 16-byte Big-Endian (không CRC):**
   - Trong [tx.h](file:///c:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/encoder/include/tx/tx.h) và [channel_protocol.h](file:///c:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/ESP-Channel/include/channel_protocol.h), độ dài payload Hamming được ghi tại offset `10..13` (`payload_bits`, `uint32_t` BE) và offset `14..15` (`payload_bytes`, `uint16_t` BE).
   - Kênh `ESP-Channel` **chỉ áp nhiễu BPSK + AWGN lên đúng `payload_bits` bit đầu tiên của payload**, giữ nguyên `Header (16 B)`, `Codebook` và các bit đệm cuối cùng.

---

## 6. Cài đặt Thực tế trong Mã nguồn & Tự kiểm tra

### 6.1. Module `hamming74_encoder` tại TX ([`hamming74_encoder.h`](file:///c:/Users/ADMIN/Documents/Decoder_and_Encoder/firmware/encoder/include/hamming74_encoder/hamming74_encoder.h))
```c
#ifndef HAMMING74_ENCODER_H
#define HAMMING74_ENCODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HAMMING74_L 7U
#define HAMMING74_K 4U
#define HAMMING74_R 3U
#define HAMMING74_CODE_RATE 0.57142857f
#define HAMMING74_LUT_SIZE 16U

typedef enum {
  HAMMING74_OK = 0,
  HAMMING74_ERR_PARAM = -1,
  HAMMING74_ERR_EMPTY = -2,
  HAMMING74_ERR_BUF_OVERFLOW = -3
} hamming74_status_t;

typedef struct {
  size_t in_bits_count;
  size_t in_nibbles_count;
  size_t out_bits_count;
  size_t out_bytes_count;
  float code_rate;
} hamming74_metrics_t;

typedef struct {
  uint8_t l;
  uint8_t k;
  uint8_t r;
  uint8_t m_codewords;
  float code_rate;
  uint8_t d_min;
  uint8_t detect_cap;
  uint8_t correct_cap;
  bool g_ht_zero;
} hamming74_params_t;

static inline size_t hamming74_calc_encoded_bits(size_t in_bits_count) {
  if (in_bits_count == 0U) {
    return 0U;
  }
  return ((in_bits_count + 3U) / 4U) * HAMMING74_L;
}

static inline size_t hamming74_calc_encoded_bytes(size_t in_bits_count) {
  return (hamming74_calc_encoded_bits(in_bits_count) + 7U) / 8U;
}

uint8_t hamming74_encode_nibble(uint8_t nibble);
uint8_t hamming74_calc_parity(uint8_t nibble);
uint8_t hamming74_encode_by_matrix(uint8_t nibble);
uint8_t hamming74_calc_syndrome(uint8_t codeword7);
void hamming74_get_matrices(uint8_t out_g[4][7], uint8_t out_h[3][7]);
void hamming74_compute_params(hamming74_params_t *out_params);

hamming74_status_t hamming74_encode(const uint8_t *in_data, size_t in_bits_count, uint8_t *out_buf, size_t max_out_len, size_t *out_bits_count, hamming74_metrics_t *metrics);
size_t hamming74_encode_stream(const uint8_t *in_data, size_t in_bits_count, uint8_t *out_buf, size_t *out_bits_count);
hamming74_status_t hamming74_encode_bytes(const uint8_t *in_bytes, size_t in_bytes_len, uint8_t *out_buf, size_t max_out_len, size_t *out_bits_count, hamming74_metrics_t *metrics);
bool hamming74_run_self_test(void);

#ifdef __cplusplus
}
#endif

#endif
```

### 6.2. Giải mã Hamming(7,4) tại RX [`decoder_fixed_uart.c`]
- **`hamming_status_t`:** `HAMMING_OK`, `HAMMING_BAD_ARGUMENT`, `HAMMING_BAD_BIT_LENGTH`, `HAMMING_OUTPUT_TOO_SMALL`.
- **`hamming_result_t`:** trả về `status`, `output_bits` ($\frac{\texttt{payload\_bits}}{7} \times 4$), và `corrected_words` (số từ mã 7 bit đã tự sửa lỗi).
- **`hamming74_decode()`:** kiểm tra chặt điều kiện `valid_bits > 0`, `valid_bits % 7 == 0`, và `input_bytes == ceil(valid_bits / 8)`; sau khi giải mã và trích `r[0..3]`, khung nhận còn kiểm tra bit đệm cuối cùng bằng `trailing_bits_are_zero()`.

### 6.3. Kiểm chứng tích hợp (`hamming74_run_self_test()`)
TX tích hợp sẵn hàm tự kiểm tra tại khởi động gồm 3 phép đối chiếu:
1. Với cả 16 giá trị nibble `0x0..0xF`: bảng `s_hamming74_lut[nibble]`, công thức parity `(nibble << 3) | hamming74_calc_parity(nibble)` và phép nhân ma trận `hamming74_encode_by_matrix(nibble)` phải cho kết quả trùng khớp tuyệt đối.
2. Cả 16 từ mã đều cho `hamming74_calc_syndrome(expected) == 0`.
3. Vector kiểm thử bitstream `32` bit `{0x12, 0x34, 0x56, 0x78}` phải sinh ra đúng `7` byte (`56` bit) `{0x16, 0x58, 0xEA, 0x75, 0x8C, 0x5D, 0x45}`.

---

## 7. Phân tích Hiệu năng trên Kênh BPSK + AWGN

Trên kênh BPSK + AWGN với phương sai nhiễu $\sigma^2$, xác suất lật một bit thô trước giải mã là:
$$p_e = Q\left(\frac{1}{\sigma}\right) = \frac{1}{2}\,\mathrm{erfc}\left(\frac{1}{\sigma\sqrt{2}}\right)$$

Với mỗi từ mã Hamming(7,4) dài 7 bit chịu nhiễu độc lập theo từng bit:
- **Xác suất giải mã đúng trọn vẹn 1 khối 7 bit (0 lỗi hoặc 1 lỗi):**
  $$P_{\text{word\_ok}} = (1 - p_e)^7 + 7\,p_e\,(1 - p_e)^6$$
- **Xác suất còn lỗi sau giải mã ($\ge 2$ lỗi trong 7 bit):**
  $$P_{\text{word\_err}} = 1 - P_{\text{word\_ok}} = \sum_{j=2}^{7} \binom{7}{j} p_e^j (1 - p_e)^{7-j} \approx 21\,p_e^2 \quad (p_e \ll 1)$$

**Ý nghĩa thực nghiệm:** Khi $p_e$ nhỏ (ví dụ $p_e = 10^{-3}$), xác suất lỗi khối không bảo vệ trên 4 bit xấp xỉ $4 p_e = 4 \times 10^{-3}$, trong khi với Hamming(7,4) xác suất lỗi còn sót giảm xuống bậc $O(p_e^2) \approx 2.1 \times 10^{-5}$ — giúp bảo vệ luồng bit Canonical Huffman ổn định qua kênh vô tuyến/UART có nhiễu.
