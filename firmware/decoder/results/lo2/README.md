# lo2

- Input: `input/log1.txt`.
- Frames decoded: 2 (`Seq=1,2`).
- Decoder output: `output/decoder.log`.
- Result marker: `ERROR` (2 `[ERROR]` lines).
- Per-stream counts reported: [('TEMP', '128', '128')].

TEMP giải mã đủ 128/128 mẫu. HUMD dừng ở 126/128; giữ nguyên chi tiết lỗi Huffman trong `output/decoder.log`.
