# Decoder run results

Each `loN/` folder preserves the files for one input run:

```text
loN/
  input/       Input log(s) used for that run
  output/      Decoder terminal log and result files
  README.md    Run-specific note
```

The new ESP-Channel inputs are archived as `lo2` through `lo5`; the earlier `lo1` is preserved. `summary.csv` gives a compact status overview. Use `../sourcepy/organize_run.py` to archive the next input and matching decoder output; it selects the next unused number and does not overwrite an existing run.

The decoder processes the `TX_UART` frames in each non-empty input log. Output status is retained as produced by the algorithm, including incomplete Huffman results after channel errors.

The archived outputs were produced by running the same C decoder source with a host `printk` adapter; they are software replay logs, not a new capture from the ESP32-S3 UART.
