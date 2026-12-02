# lo3

- Input: `input/log2.txt`.
- Frames decoded: 2 (`Seq=1,2`).
- Decoder output: `output/decoder.log`.
- Result marker: `OK` (0 `[ERROR]` lines).
- Per-stream counts reported: [('TEMP', '128', '128'), ('HUMD', '128', '128')].

Cả hai luồng giải mã đủ 128/128 mẫu và có thống kê cặp trong `output/decoder.log`.
