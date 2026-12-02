# ESP kênh: mô phỏng nhiễu Gauss (AWGN) qua UART

Firmware dành cho **ESP32-S3 ở giữa máy phát và ESP máy thu**. Code nhận gói nhị phân, mô phỏng BPSK + nhiễu Gauss trên payload, quyết định lại các bit rồi chuyển tiếp sang máy thu. Không cần giải mã Huffman hay Hamming ở ESP kênh.

## Căn cứ từ log

Đã đối chiếu ba file trong `result of encoder/`. Máy phát thu 128 mẫu, lượng tử hóa mỗi giá trị TEMP/HUMD thành 1 byte, sau đó mã hóa Canonical Huffman + Hamming(7,4). Mỗi lô gửi hai gói riêng:

| Gói | Mode trong log | Stream | Header | Codebook | Payload có nghĩa | Tổng gói |
|---|---:|---:|---:|---:|---:|---:|
| Seq 1, TEMP | 0 | 0 | 16 B | 4 B | 224 bit / 28 B | 48 B |
| Seq 2, HUMD | 0 | 1 | 16 B | 10 B | 399 bit / 50 B | 76 B |

Định dạng dưới đây được **suy ra từ chuỗi bit trong `transmit_uart.log`** và đối chiếu với `encoder.log`. Chưa có mã nguồn máy phát để kiểm chứng ngoài hai gói này. Không dùng giao thức cũ `A5 5A`, header 20 byte hoặc CRC tự thêm.

Firmware giả định UART1 máy phát gửi **byte nhị phân** như chuỗi bit được biểu diễn trong log. Các ký tự ASCII `0`/`1` và dòng `[TX_UART]` trên console không phải dữ liệu đầu vào của kênh.

## Nhiễu Gauss được tạo thế nào?

Mô hình mới là **AWGN — Additive White Gaussian Noise**, mô phỏng trong phần mềm:

```text
Bit payload -> BPSK (0 = -1, 1 = +1) -> cộng nhiễu Gauss -> so với 0 -> bit đầu ra
```

Mỗi bit được ánh xạ thành mức `x = -1` hoặc `x = +1`. Kênh sinh một mẫu độc lập theo mô hình `n ~ N(0, sigma²)` bằng phép biến đổi Box–Muller, rồi tính `y = x + n`. Nếu `y >= 0`, quyết định bit 1; nếu `y < 0`, quyết định bit 0. Nếu nhiễu làm tín hiệu vượt ngưỡng quyết định, bit đầu ra sẽ khác bit gốc.

Ví dụ bit 1 tương ứng `+1`: nếu nhiễu là `-1.3`, tín hiệu sau cộng nhiễu là `-0.3`, bị quyết định thành bit 0. Ngược lại, nhiễu `+0.2` cho tín hiệu `+1.2`, bit vẫn là 1.

`sigma` là **độ lệch chuẩn của nhiễu so với biên độ BPSK chuẩn hóa bằng 1**, không phải xác suất lỗi hay phần trăm. Với bộ quyết định này, BER lý thuyết trước giải mã Hamming là:

```text
BER = Q(1 / sigma) = 0.5 * erfc(1 / (sqrt(2) * sigma)), với sigma > 0.
```

| Sigma | BER lý thuyết xấp xỉ |
|---:|---:|
| 0 | 0% — tắt nhiễu |
| 0.3 | 0.043% |
| 0.5 (mặc định) | 2.275% |
| 1 | 15.866% |

BER trên từng gói ngắn có thể khác đáng kể các giá trị trung bình này. `sigma=1` không có nghĩa là lỗi 100%: với nhiễu Gauss trung bình 0 và ngưỡng trên, BER tiến tới 50% khi sigma rất lớn.

Đây là mô phỏng ở mức mẫu tín hiệu BPSK, không phát sóng BPSK hoặc tạo nhiễu điện áp trên dây UART. ESP thu nhận các **bit đã quyết định cứng**, đóng lại thành byte theo giao thức cũ. Nhiễu chỉ tác động payload; header, codebook và bit đệm được giữ nguyên. Sau quyết định cứng, lỗi đầu ra có đặc tính BSC tương đương, nhưng chương trình thực sự sinh mẫu Gauss và cộng vào tín hiệu trước khi quyết định bit.

Tham khảo công thức: [biến đổi Box–Muller](https://mathworld.wolfram.com/Box-MullerTransformation.html), [BER BPSK trong AWGN](https://www.mathworks.com/help/comm/ug/analytical-expressions-used-in-berawgn-function-and-bit-error-rate-analysis-app.html).

## Nối dây

```text
ESP PHÁT                 ESP KÊNH                     ESP THU
GPIO17 (UART1 TX) ------> GPIO16 (Serial1 RX)
                         GPIO17 (Serial1 TX) -------> GPIO16 (UART RX)
GND -------------------- GND ----------------------- GND
```

Cả hai đường dữ liệu dùng **115200 baud, 8N1, logic 3,3 V**. GPIO17 của máy phát lấy từ log. GPIO16 phía máy thu là chân đề xuất: cấu hình firmware thu cho đúng chân đã nối. GPIO16/17 của kênh được khai báo đầu `src/main.cpp`.

Một UART của kênh có thể nhận từ máy phát bằng chân RX và gửi sang máy thu bằng chân TX vì hai đường cùng baud. `Serial` dành riêng cho log và lệnh từ máy tính; `Serial1` dành cho dữ liệu giữa các ESP.

## Cách chạy

Giữ board hiện có `esp32-s3-devkitm-1` trong `platformio.ini`:

```powershell
pio run
pio run --target upload
pio device monitor
```

Nếu dùng Docker từ thư mục gốc dự án (`Decoder_and_Encoder`, môi trường `arduino-builder` tích hợp sẵn Arduino Core ESP32-S3 và PlatformIO):

```powershell
# Build firmware Arduino Core (tạo .pio/build/esp32-s3-devkitm-1/firmware.bin)
docker compose --profile channel run --rm channel-build

# Chạy unit test C++ với dữ liệu log thực tế
docker compose --profile channel run --rm channel-test

# Nạp firmware và mở Serial Monitor qua thiết bị USB đã attach vào WSL2/Linux
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-flash run --rm channel-upload
SERIAL_PORT=/dev/ttyACM0 docker compose --profile channel-monitor run --rm channel-monitor

# Mở shell tương tác trong container Arduino Core
docker compose --profile channel-dev run --rm channel-shell
```

Nếu dùng cổng USB native của ESP32-S3 để xem console, thêm `build_flags = -DARDUINO_USB_CDC_ON_BOOT=1` vào environment và chọn đúng cổng. Cấu hình mặc định dùng UART0 cho console qua bộ chuyển USB–UART.

Nhập lệnh rồi Enter trong Serial Monitor:

| Lệnh | Tác dụng |
|---|---|
| `sigma=0` | Tắt nhiễu, chuyển nguyên gói để thử kết nối |
| `sigma=0.3` | Nhiễu yếu, độ lệch chuẩn 0.3 |
| `sigma=0.5` | Độ lệch chuẩn 0.5, cũng là mặc định |
| `sigma=1` | Nhiễu mạnh hơn, độ lệch chuẩn 1 |
| `stats` | Tổng số gói đã gửi, số bit, số bit sai và BER |

Có thể đổi mặc định bằng `DEFAULT_SIGMA` trong `src/main.cpp`. Lệnh nhận sigma hữu hạn trong khoảng 0–10. `sigma` càng lớn thì nhiễu càng mạnh, số lỗi thực tế thay đổi mỗi lần. Lệnh `p=...` của bản BSC cũ chỉ hiện hướng dẫn dùng sigma, không thay đổi cấu hình.

Console in **cả gói nhận trước nhiễu và gói chuyển tiếp sau nhiễu**, theo mẫu trong `transmit_uart.log`:

1. Dòng `[STATE: RECEIVE_UART]` thông báo gói nhận qua UART1, `RX=GPIO16`.
2. Dòng `[RX_UART]` có Seq, Mode, Stream, kích thước Header, Codebook, Payload và tổng kích thước gói nhận.
3. Một dòng chứa toàn bộ bit của **header + codebook + payload vừa nhận**, mỗi byte đủ 8 ký tự, gồm cả bit đệm cuối. TEMP có 384 ký tự, HUMD có 608 ký tự.
4. Sau khi mô phỏng AWGN, quyết định lại bit và gửi gói sang ESP thu, dòng `[STATE: TRANSMIT_UART]` ghi `TX=GPIO17`, tiếp theo là `[TX_UART]` và toàn bộ chuỗi bit của gói đã xử lý.
5. Dòng `[CHANNEL]` ghi `model=AWGN`, `sigma`, số bit sai `errors` và `BER = errors / payloadBits` để đối chiếu hai chuỗi bit.

Khi gửi gói mẫu, dòng bit dưới `[RX_UART]` phải trùng dòng tương ứng trong `transmit_uart.log`. Với `sigma=0`, hai chuỗi dưới `[RX_UART]` và `[TX_UART]` giống nhau. Với sigma khác 0, payload có thể có lỗi, còn header, codebook và bit đệm giống `[RX_UART]`. Hàm `printFrameData()` dùng chung định dạng in; `printReceivedFrame()` được gọi trước nhiễu, `printForwardedFrame()` được gọi sau nhiễu và chuyển tiếp.

Thống kê cộng dồn đến khi reset ESP. Log hiển thị trên Serial Monitor qua `Serial`; dữ liệu gửi sang ESP thu qua `Serial1` vẫn là các byte của gói. In cả gói làm thời gian xử lý dài hơn, nên thử bằng từng gói mẫu trước khi gửi liên tục.

## Gói nhị phân và vùng chịu nhiễu

```text
[ header 16 byte ][ codebook ][ payload đã mã hóa Hamming ]
```

Các số nhiều byte dùng **big endian**, byte cao trước:

| Offset | Số byte | Nội dung suy ra từ log |
|---|---:|---|
| 0 | 2 | Magic `AA 55` |
| 2 | 1 | Mode; hai gói ENCODER trong log đều là `0` |
| 3 | 1 | Stream: `0` TEMP, `1` HUMD |
| 4 | 2 | Sequence |
| 6 | 2 | Số mẫu, hiện tại `00 80` = 128 |
| 8 | 2 | Độ dài codebook theo byte |
| 10 | 4 | Số bit payload có nghĩa |
| 14 | 2 | Số byte payload = `(payloadBits + 7) / 8` |
| 16 | biến đổi | Codebook, tiếp theo là payload |

Codebook trong hai gói có dạng số ký hiệu 2 byte, tiếp theo là các cặp `(ký hiệu 1 byte, độ dài mã 1 byte)`. Ví dụ TEMP: `00 01 19 01`. Kênh chỉ giữ nguyên các byte này; không cần xây bảng mã.

- TEMP: mô phỏng AWGN trên 224 bit thuộc byte **20–47** của gói (offset bắt đầu từ 0).
- HUMD: mô phỏng AWGN trên 399 bit bắt đầu ở byte **26**; **bit thấp nhất của byte cuối (75) là bit đệm**, luôn giữ nguyên.
- Thứ tự bit trong payload là **MSB trước**, đã đối chiếu với chuỗi Hamming trong `encoder.log`.
- Header và codebook được giữ nguyên để máy thu đọc gói và dựng lại bảng Huffman. Đây là mô hình chỉ gây lỗi trên payload.
- Không bổ sung CRC hay metadata mới vào gói. Hai gói trong log không có trường CRC.

## Code được chia thế nào?

- `src/main.cpp`: cấu hình UART, đọc lệnh sigma, nhận gói, gọi mô phỏng AWGN và gửi lại.
- `include/channel_protocol.h`: khai báo `Header`, `Frame` và các hàm dùng chung.
- `src/channel_protocol.cpp`: đọc header, nhận gói, reset bộ đếm, sinh mẫu Gauss và mô phỏng AWGN.
- `test/channel_core_test.cpp`: kiểm tra bằng chính dữ liệu trong các file log.

Thư viện dùng `struct Frame` để chứa dữ liệu và các hàm riêng, không dùng class. Chỉ cần khai báo `channel::Frame frame;`; các bộ đếm tự bắt đầu từ 0.

Ba mảng `frame.header`, `frame.codebook`, `frame.payload` tương ứng với ba phần của gói. Ba biến `headerReceived`, `codebookReceived`, `payloadReceived` đếm số byte đã nhận của từng phần. Hàm `receiveByte()` nhận lần lượt header → codebook → payload. `main.cpp` cũng gửi lần lượt ba mảng này sang ESP thu.

`standardNormal()` sinh mẫu Gauss chuẩn N(0,1) từ hai số ngẫu nhiên bằng Box–Muller. `applyAwgn()` lấy từng bit, ánh xạ BPSK, cộng mẫu Gauss nhân sigma, quyết định lại bit rồi đếm số lỗi. `RandomNumberFunction` là tên kiểu hàm sinh số ngẫu nhiên; ESP dùng `esp_random`, còn test dùng hàm có kết quả kiểm soát được để kiểm tra chính xác.

Firmware nhận theo từng byte nên xử lý được gói đến thành nhiều phần và hai gói liên tiếp. Header không hợp lệ được bỏ bằng cửa sổ trượt để tìm lại gói. Giới hạn mỗi gói là codebook 514 byte và payload 4096 byte; gói thiếu byte quá 2 giây bị bỏ.

Giao thức trong log không có CRC header, ACK hoặc điều khiển luồng. Nếu mất byte giữa payload, việc đồng bộ lại không được bảo đảm cho gói kế tiếp. Hai gói ngắn trong log phù hợp với buffer nhận 8192 byte; chưa kiểm chứng truyền liên tục ở tải tối đa trên phần cứng.

## Phía ESP thu

ESP thu cần đọc đúng định dạng trên. Có thể sao chép `include/channel_protocol.h` và `src/channel_protocol.cpp` sang dự án thu: khai báo `channel::Frame frame;`, đưa từng byte UART vào `channel::receiveByte(frame, byte)`, khi trả về `true` thì xử lý gói rồi gọi `channel::resetFrame(frame)`. Thêm timeout cho gói dở như ở kênh.

Máy thu lấy codebook từ `frame.codebook`, payload từ `frame.payload`, và dùng `frame.info.payloadBits` để bỏ bit đệm. Với dữ liệu ENCODER trong log, giải mã Hamming trước rồi giải mã Canonical Huffman để lấy lại 128 mẫu của từng luồng. Hamming phải dùng đúng ma trận trong `encoder.log` với thứ tự từ mã `c = [a0 a1 a2 a3 p0 p1 p2]`.

Nên thử `sigma=0` trước, kiểm tra thu được đúng hai gói; sau đó thử `sigma=0.5` và `sigma=1` để quan sát lỗi do AWGN. BER ở console kênh đo lỗi sau quyết định BPSK và trước giải mã, không phải BER còn lại sau sửa lỗi Hamming.

## Kiểm tra trên máy tính

Chạy từ thư mục gốc dự án, với trình biên dịch C++ có sẵn:

```powershell
g++ -std=c++11 -Wall -Wextra -pedantic -static -Iinclude test/channel_core_test.cpp src/channel_protocol.cpp -o .pio/channel_core_test.exe
& .pio/channel_core_test.exe
```

Test đọc trực tiếp `transmit_uart.log` và `encoder.log`: kiểm tra header big endian, hai payload Hamming, chuyển nguyên gói ở `sigma=0`, giữ header/codebook/bit đệm khi có nhiễu, gói nối tiếp, đồng bộ sau header sai, reset gói dở và giới hạn buffer. Phần AWGN kiểm tra mẫu Gauss hữu hạn ở biên RNG, trung bình gần 0, phương sai gần 1, quyết định bit với mẫu nhiễu dương/âm đã biết và BER thực nghiệm so với lý thuyết ở sigma 0.5 và 1 cho cả luồng bit 0 và bit 1.

Tham khảo API: [UART Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/serial.html), [nguồn số ngẫu nhiên ESP32-S3](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/random.html). `esp_random()` được dùng cho mô phỏng; khi không bật nguồn entropy liên tục, không giả định đây là nguồn ngẫu nhiên thực độc lập.

## Giả lập máy phát bằng Hercules và USB–TTL

Các gói mẫu trong `test/uart_samples/` được chuyển trực tiếp từ log TX:

| File | Cách dùng | Số byte truyền |
|---|---|---:|
| `temp.hex.txt` | Copy nội dung vào ô Send của Hercules, tick HEX | 48 |
| `humd.hex.txt` | Copy nội dung vào ô Send của Hercules, tick HEX | 76 |
| `temp.bin` | Gói TEMP nhị phân, dùng khi gửi file nguyên byte | 48 |
| `humd.bin` | Gói HUMD nhị phân, dùng khi gửi file nguyên byte | 76 |
| `batch.bin` | TEMP nối tiếp HUMD ở dạng nhị phân | 124 |

Dùng USB–TTL có tín hiệu TXD mức **3,3 V**. Nối TXD → GPIO16 của kênh, GND → GND. Có thể nối thêm RXD ← GPIO17 của kênh để Hercules nhận và hiển thị gói sau khi lật bit. Cấp nguồn ESP bằng cổng USB của board, để chân VCC của USB–TTL không nối. Không đưa tín hiệu 5 V hoặc RS-232 vào GPIO.

Mở Serial Monitor trên COM của board ESP để xem log và nhập `sigma=0` rồi Enter. Trong Hercules mở **COM của USB–TTL** ở tab Serial: 115200 baud, Data size 8, Parity none, Handshake OFF, Mode Free, 1 stop bit (8N1). Hai COM này phục vụ hai việc khác nhau; mỗi COM chỉ mở bằng một chương trình tại một thời điểm.

Copy cả dòng trong `temp.hex.txt` vào ô Send, tick **HEX cạnh ô Send đó**, rồi nhấn Send một lần để gửi đủ gói. Không thêm CR/LF vào gói. Với `sigma=0`, console ESP báo `seq=1`, `stream=TEMP`, `bits=224`, `model=AWGN`, `errors=0`. Nếu nối RXD của adapter, Hercules nhận lại đúng 48 byte gốc. Bật **HEX Enable** trong menu chuột phải của khung dữ liệu để xem các byte nhận ở dạng hex; tùy chọn hiển thị này khác với checkbox HEX để gửi.

Thử tương tự với `humd.hex.txt`: `seq=2`, `stream=HUMD`, `bits=399`. Đổi sang `sigma=0.5` qua Serial Monitor rồi gửi lại: so sánh `[RX_UART]` và `[TX_UART]`, xem `errors` và BER. Thử `sigma=1` để tăng độ mạnh nhiễu; không kỳ vọng mọi bit đều bị đảo. Header, codebook và bit đệm luôn giữ nguyên.

Nếu dùng ESP thu thật, nối GPIO17 của kênh tới chân UART RX của ESP thu và nối chung GND. RXD của adapter chỉ cần khi muốn quan sát dữ liệu đầu ra.

Hướng dẫn thao tác ngắn có trong [test/uart_samples/README.txt](test/uart_samples/README.txt). Không gửi nguyên file log hoặc chuỗi ký tự `0`/`1`; firmware chờ các byte nhị phân của gói.
