/*
 * Zephyr decoder for the fixed post-channel UART frame in
 * results/lo2/input/log1.txt.
 *
 * UART frame layout (all multi-byte integers are big-endian):
 *   AA 55 | mode:u8 | stream:u8 | sequence:u16 | sample_count:u16 |
 *   codebook_bytes:u16 | payload_valid_bits:u32 | payload_bytes:u16 |
 *   Huffman codebook | Hamming(7,4) payload
 * Each frame carries one 128-byte stream: stream 0 is temperature and
 * stream 1 is humidity. The two streams are paired by sample index.
 *
 * Huffman codebook layout:
 *   symbol_count:u16 | repeated [symbol:u8, code_length:u8]
 * Canonical codes are assigned in ascending (code_length, symbol) order.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <zephyr/sys/printk.h>

enum {
    UART_HEADER_BYTES = 16,
    MAX_HAMMING_BITS = 8192,
    MAX_HUFFMAN_BYTES = 1024,
    MAX_SAMPLE_COUNT = 128,
    ALPHABET_SIZE = 256,
    MAX_CODE_BITS = 32,
    MAX_HUFFMAN_NODES = 511
};

typedef struct {
    const char *name;
    const uint8_t *bytes;
    size_t length;
} fixed_frame_t;

#include "fixed_uart_frames.h"

typedef struct {
    int16_t child[2];
    int16_t symbol; /* -1 means that this is an internal node. */
} huffman_node_t;

typedef enum {
    DECODE_OK,
    DECODE_BAD_ARGUMENT,
    DECODE_BAD_BIT_LENGTH,
    DECODE_BAD_CODEBOOK,
    DECODE_INVALID_PREFIX,
    DECODE_TRUNCATED_CODE,
    DECODE_WRONG_OUTPUT_SIZE
} decode_status_t;

typedef struct {
    decode_status_t status;
    size_t decoded_bytes;
    size_t bits_consumed;
    size_t padding_bits;
} huffman_result_t;

typedef enum {
    HAMMING_OK,
    HAMMING_BAD_ARGUMENT,
    HAMMING_BAD_BIT_LENGTH,
    HAMMING_OUTPUT_TOO_SMALL
} hamming_status_t;

typedef struct {
    hamming_status_t status;
    size_t output_bits;
    size_t corrected_words;
} hamming_result_t;

/* Static buffers keep the large decoder state out of the Zephyr main stack. */
static uint8_t huffman_payload[MAX_HUFFMAN_BYTES];
static uint8_t decoded_values[MAX_SAMPLE_COUNT];
static huffman_node_t huffman_tree[MAX_HUFFMAN_NODES];
static uint64_t code_by_symbol[ALPHABET_SIZE];
static uint8_t length_by_symbol[ALPHABET_SIZE];
static uint8_t temp_rx[MAX_SAMPLE_COUNT];
static uint8_t humd_rx[MAX_SAMPLE_COUNT];
static size_t temp_sample_count;
static size_t humd_sample_count;

static const char *decode_status_name(decode_status_t status)
{
    switch (status) {
    case DECODE_OK: return "OK";
    case DECODE_BAD_ARGUMENT: return "BAD_ARGUMENT";
    case DECODE_BAD_BIT_LENGTH: return "BAD_BIT_LENGTH";
    case DECODE_BAD_CODEBOOK: return "BAD_CODEBOOK";
    case DECODE_INVALID_PREFIX: return "INVALID_PREFIX";
    case DECODE_TRUNCATED_CODE: return "TRUNCATED_CODE";
    case DECODE_WRONG_OUTPUT_SIZE: return "WRONG_OUTPUT_SIZE";
    }
    return "UNKNOWN";
}

static const char *hamming_status_name(hamming_status_t status)
{
    switch (status) {
    case HAMMING_OK: return "OK";
    case HAMMING_BAD_ARGUMENT: return "BAD_ARGUMENT";
    case HAMMING_BAD_BIT_LENGTH: return "BAD_BIT_LENGTH";
    case HAMMING_OUTPUT_TOO_SMALL: return "OUTPUT_TOO_SMALL";
    }
    return "UNKNOWN";
}

static unsigned read_u16_be(const uint8_t *data)
{
    return ((unsigned)data[0] << 8U) | (unsigned)data[1];
}

static uint32_t read_u32_be(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) | ((uint32_t)data[1] << 16U) |
           ((uint32_t)data[2] << 8U) | (uint32_t)data[3];
}

static unsigned read_bit(const uint8_t *data, size_t bit_index)
{
    return (unsigned)((data[bit_index / 8U] >> (7U - bit_index % 8U)) & 1U);
}

static void write_bit(uint8_t *data, size_t bit_index, unsigned value)
{
    if (value != 0U) {
        data[bit_index / 8U] |= (uint8_t)(1U << (7U - bit_index % 8U));
    }
}

static void print_bits(const uint8_t *data, size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i) {
        if (i != 0U) {
            printk(" ");
        }
        for (int bit = 7; bit >= 0; --bit) {
            printk("%u", (unsigned)((data[i] >> (unsigned)bit) & 1U));
        }
    }
}

static bool trailing_bits_are_zero(const uint8_t *data, size_t first_bit,
                                   size_t bit_count)
{
    for (size_t i = 0; i < bit_count; ++i) {
        if (read_bit(data, first_bit + i) != 0U) {
            return false;
        }
    }
    return true;
}

/* Decode systematic Hamming(7,4) words [d1 d2 d3 d4 p1 p2 p3]. */
static hamming_result_t hamming74_decode(const uint8_t *input,
                                         size_t input_bytes,
                                         size_t valid_bits,
                                         uint8_t *output,
                                         size_t output_capacity)
{
    hamming_result_t result = { HAMMING_BAD_ARGUMENT, 0U, 0U };
    if (input == NULL || output == NULL) {
        return result;
    }
    if (valid_bits == 0U || valid_bits % 7U != 0U ||
        input_bytes != valid_bits / 8U + (valid_bits % 8U != 0U)) {
        result.status = HAMMING_BAD_BIT_LENGTH;
        return result;
    }

    const size_t output_bits = (valid_bits / 7U) * 4U;
    const size_t output_bytes = output_bits / 8U + (output_bits % 8U != 0U);
    if (output_capacity < output_bytes) {
        result.status = HAMMING_OUTPUT_TOO_SMALL;
        return result;
    }
    for (size_t i = 0; i < output_bytes; ++i) {
        output[i] = 0U;
    }

    /* Syndrome columns for positions d1,d2,d3,d4,p1,p2,p3 are 5,7,6,3,4,2,1. */
    static const uint8_t syndrome_for_position[7] = { 5U, 7U, 6U, 3U, 4U, 2U, 1U };
    size_t output_bit = 0U;
    const size_t word_count = valid_bits / 7U;

    for (size_t word = 0; word < word_count; ++word) {
        unsigned r[7];
        for (size_t i = 0; i < 7U; ++i) {
            r[i] = read_bit(input, word * 7U + i);
        }

        const unsigned s1 = r[0] ^ r[1] ^ r[2] ^ r[4];
        const unsigned s2 = r[1] ^ r[2] ^ r[3] ^ r[5];
        const unsigned s3 = r[0] ^ r[1] ^ r[3] ^ r[6];
        const uint8_t syndrome = (uint8_t)((s1 << 2U) | (s2 << 1U) | s3);

        if (syndrome != 0U) {
            bool corrected = false;
            for (size_t i = 0; i < 7U; ++i) {
                if (syndrome_for_position[i] == syndrome) {
                    r[i] ^= 1U;
                    ++result.corrected_words;
                    corrected = true;
                    break;
                }
            }
            if (!corrected) {
                result.status = HAMMING_BAD_BIT_LENGTH;
                return result;
            }
        }

        for (size_t i = 0; i < 4U; ++i) {
            write_bit(output, output_bit++, r[i]);
        }
    }

    result.status = HAMMING_OK;
    result.output_bits = output_bits;
    return result;
}

static bool insert_canonical_code(huffman_node_t tree[MAX_HUFFMAN_NODES],
                                  size_t *used_nodes, uint64_t code,
                                  unsigned length, uint8_t symbol)
{
    int16_t node = 0;
    for (unsigned remaining = length; remaining > 0U; --remaining) {
        if (tree[node].symbol >= 0) {
            return false; /* An existing leaf cannot be a prefix. */
        }
        const unsigned bit = (unsigned)((code >> (remaining - 1U)) & 1U);
        if (tree[node].child[bit] < 0) {
            if (*used_nodes >= MAX_HUFFMAN_NODES) {
                return false;
            }
            tree[node].child[bit] = (int16_t)*used_nodes;
            tree[*used_nodes].child[0] = -1;
            tree[*used_nodes].child[1] = -1;
            tree[*used_nodes].symbol = -1;
            ++(*used_nodes);
        }
        node = tree[node].child[bit];
    }

    if (tree[node].symbol >= 0 || tree[node].child[0] >= 0 ||
        tree[node].child[1] >= 0) {
        return false; /* Duplicate leaf or a new code that prefixes another. */
    }
    tree[node].symbol = (int16_t)symbol;
    return true;
}

static bool build_huffman_tree(const uint8_t *book, size_t book_bytes,
                               huffman_node_t tree[MAX_HUFFMAN_NODES],
                               uint64_t code_by_symbol[ALPHABET_SIZE],
                               uint8_t length_by_symbol[ALPHABET_SIZE],
                               unsigned *symbol_count_out)
{
    if (book == NULL || book_bytes < 2U || symbol_count_out == NULL) {
        return false;
    }
    const unsigned symbol_count = read_u16_be(book);
    if (symbol_count == 0U || symbol_count > ALPHABET_SIZE ||
        book_bytes != 2U + 2U * (size_t)symbol_count) {
        return false;
    }

    for (size_t i = 0; i < MAX_HUFFMAN_NODES; ++i) {
        tree[i].child[0] = -1;
        tree[i].child[1] = -1;
        tree[i].symbol = -1;
    }
    for (size_t i = 0; i < ALPHABET_SIZE; ++i) {
        code_by_symbol[i] = 0U;
        length_by_symbol[i] = 0U;
    }

    size_t used_nodes = 1U;
    bool seen[ALPHABET_SIZE] = { false };
    uint64_t code = 0U;
    unsigned previous_length = 0U;
    unsigned previous_symbol = 0U;

    for (unsigned i = 0; i < symbol_count; ++i) {
        const uint8_t symbol = book[2U + 2U * i];
        const unsigned length = book[3U + 2U * i];
        if (seen[symbol] || length == 0U || length > MAX_CODE_BITS) {
            return false;
        }
        if (i != 0U) {
            if (length < previous_length ||
                (length == previous_length && symbol <= previous_symbol)) {
                return false; /* Serialized pairs must follow canonical order. */
            }
            code = (code + 1U) << (length - previous_length);
        }
        if (code >= (UINT64_C(1) << length) ||
            !insert_canonical_code(tree, &used_nodes, code, length, symbol)) {
            return false;
        }
        code_by_symbol[symbol] = code;
        length_by_symbol[symbol] = (uint8_t)length;
        seen[symbol] = true;
        previous_symbol = symbol;
        previous_length = length;
    }

    /* The encoder emits a one-bit code for one symbol, otherwise a full tree. */
    if (symbol_count == 1U) {
        if (previous_length != 1U) {
            return false;
        }
    } else if (code + 1U != (UINT64_C(1) << previous_length)) {
        return false;
    }

    *symbol_count_out = symbol_count;
    return true;
}

static void print_codebook(const uint8_t *book, unsigned symbol_count,
                           const uint64_t code_by_symbol[ALPHABET_SIZE],
                           const uint8_t length_by_symbol[ALPHABET_SIZE])
{
    printk("[CODEBOOK] symbol_count=%u | canonical order=(length asc, symbol asc)\n",
           symbol_count);
    for (unsigned i = 0; i < symbol_count; ++i) {
        const uint8_t symbol = book[2U + 2U * i];
        const unsigned length = length_by_symbol[symbol];
        printk("  symbol=0x%02X | length=%u | code=", (unsigned)symbol, length);
        for (unsigned bit = length; bit > 0U; --bit) {
            printk("%u", (unsigned)((code_by_symbol[symbol] >> (bit - 1U)) & 1U));
        }
        printk("\n");
    }
}

static huffman_result_t huffman_decode(const huffman_node_t tree[MAX_HUFFMAN_NODES],
                                       const uint8_t *stream,
                                       size_t stream_bytes,
                                       size_t valid_bits,
                                       uint8_t *output,
                                       size_t expected_samples)
{
    huffman_result_t result = { DECODE_BAD_ARGUMENT, 0U, 0U, 0U };
    if (tree == NULL || stream == NULL || output == NULL || expected_samples == 0U) {
        return result;
    }
    const size_t required_stream_bytes = valid_bits / 8U + (valid_bits % 8U != 0U);
    if (valid_bits == 0U || stream_bytes != required_stream_bytes) {
        result.status = DECODE_BAD_BIT_LENGTH;
        return result;
    }

    int16_t node = 0;
    size_t written = 0U;
    for (size_t position = 0; position < valid_bits; ++position) {
        const unsigned bit = read_bit(stream, position);
        node = tree[node].child[bit];
        if (node < 0) {
            result.status = DECODE_INVALID_PREFIX;
            result.decoded_bytes = written;
            result.bits_consumed = position + 1U;
            return result;
        }
        if (tree[node].symbol >= 0) {
            if (written == expected_samples) {
                result.status = DECODE_WRONG_OUTPUT_SIZE;
                result.decoded_bytes = written;
                result.bits_consumed = position + 1U;
                return result;
            }
            output[written++] = (uint8_t)tree[node].symbol;
            node = 0;
            if (written == expected_samples) {
                result.decoded_bytes = written;
                result.bits_consumed = position + 1U;
                result.padding_bits = valid_bits - result.bits_consumed;
                if (result.padding_bits > 3U ||
                    !trailing_bits_are_zero(stream, result.bits_consumed,
                                            result.padding_bits)) {
                    result.status = DECODE_WRONG_OUTPUT_SIZE;
                } else {
                    result.status = DECODE_OK;
                }
                return result;
            }
        }
    }
    result.decoded_bytes = written;
    result.bits_consumed = valid_bits;
    if (node != 0) {
        result.status = DECODE_TRUNCATED_CODE;
    } else if (written != expected_samples) {
        result.status = DECODE_WRONG_OUTPUT_SIZE;
    } else {
        result.status = DECODE_OK;
    }
    return result;
}

static bool decode_one_frame(const fixed_frame_t *fixed_frame)
{
    if (fixed_frame == NULL || fixed_frame->bytes == NULL ||
        fixed_frame->length < UART_HEADER_BYTES) {
        printk("[ERROR] Frame is missing its header.\n");
        return false;
    }

    const uint8_t *frame = fixed_frame->bytes;
    if (frame[0] != 0xAAU || frame[1] != 0x55U) {
        printk("[ERROR] Invalid UART magic; expected AA 55.\n");
        return false;
    }

    const unsigned mode = frame[2];
    const unsigned stream_id = frame[3];
    const unsigned sequence = read_u16_be(frame + 4U);
    const size_t sample_count = read_u16_be(frame + 6U);
    const size_t codebook_bytes = read_u16_be(frame + 8U);
    const size_t channel_valid_bits = read_u32_be(frame + 10U);
    const size_t payload_bytes = read_u16_be(frame + 14U);

    if (codebook_bytes > fixed_frame->length - UART_HEADER_BYTES ||
        payload_bytes != fixed_frame->length - UART_HEADER_BYTES - codebook_bytes ||
        mode != 0U || stream_id > 1U || sample_count == 0U ||
        sample_count > MAX_SAMPLE_COUNT ||
        channel_valid_bits == 0U || channel_valid_bits > MAX_HAMMING_BITS ||
        channel_valid_bits % 7U != 0U ||
        payload_bytes != channel_valid_bits / 8U + (channel_valid_bits % 8U != 0U)) {
        printk("[ERROR] Invalid UART header lengths or bit counts.\n");
        return false;
    }

    const size_t payload_bit_capacity = payload_bytes * 8U;
    if (channel_valid_bits < payload_bit_capacity &&
        !trailing_bits_are_zero(frame + UART_HEADER_BYTES + codebook_bytes,
                                channel_valid_bits,
                                payload_bit_capacity - channel_valid_bits)) {
        printk("[ERROR] Non-zero fill bits after channel_valid_bits.\n");
        return false;
    }

    const uint8_t *codebook = frame + UART_HEADER_BYTES;
    const uint8_t *received_payload = codebook + codebook_bytes;
    const size_t huffman_bits_after_hamming = (channel_valid_bits / 7U) * 4U;
    const size_t huffman_bytes = huffman_bits_after_hamming / 8U +
                                 (huffman_bits_after_hamming % 8U != 0U);
    if (huffman_bytes > sizeof(huffman_payload)) {
        printk("[ERROR] Hamming output is too large.\n");
        return false;
    }

    printk("\n[%s] Seq=%u | Mode=%u | Stream=%u | Header=%uB | Codebook=%uB | "
           "SampleCount=%u | Payload=%uB (%u bits) | Total=%uB (%u bits)\n",
           fixed_frame->name, sequence, mode, stream_id, UART_HEADER_BYTES,
           (unsigned)codebook_bytes, (unsigned)sample_count,
           (unsigned)payload_bytes, (unsigned)channel_valid_bits,
           (unsigned)fixed_frame->length,
           (unsigned)(fixed_frame->length * 8U));

    unsigned symbol_count = 0U;
    if (!build_huffman_tree(codebook, codebook_bytes, huffman_tree, code_by_symbol,
                            length_by_symbol, &symbol_count)) {
        printk("[ERROR] Huffman codebook is invalid (order, length, prefix, or Kraft check).\n");
        return false;
    }
    print_codebook(codebook, symbol_count, code_by_symbol, length_by_symbol);

    printk("a[] (Hamming payload from UART) = ");
    print_bits(received_payload, payload_bytes);
    printk("\n");

    const hamming_result_t hamming =
        hamming74_decode(received_payload, payload_bytes, channel_valid_bits,
                         huffman_payload, sizeof(huffman_payload));
    if (hamming.status != HAMMING_OK ||
        hamming.output_bits != huffman_bits_after_hamming) {
        printk("[ERROR] Hamming decode failed: %s\n",
               hamming_status_name(hamming.status));
        return false;
    }
    printk("[HAMMING] words=%u | corrected_words=%u | Huffman_bits=%u\n",
           (unsigned)(channel_valid_bits / 7U),
           (unsigned)hamming.corrected_words,
           (unsigned)hamming.output_bits);

    huffman_result_t decoded =
        huffman_decode(huffman_tree, huffman_payload, huffman_bytes,
                       huffman_bits_after_hamming, decoded_values, sample_count);
    size_t singleton_invalid_bits = 0U;
    bool used_singleton_recovery = false;

    /*
     * A one-symbol codebook has exactly one possible source value. Any 1 bit
     * in its length-1 code stream is a channel error, so preserve the known
     * sample count and recover that value while reporting every bad bit.
     */
    if (decoded.status == DECODE_INVALID_PREFIX && symbol_count == 1U) {
        const uint8_t only_symbol = codebook[2U];
        if (huffman_bits_after_hamming >= sample_count) {
            const size_t trailing_bits = huffman_bits_after_hamming - sample_count;
            if (length_by_symbol[only_symbol] == 1U &&
            code_by_symbol[only_symbol] == 0U &&
                trailing_bits <= 3U &&
                trailing_bits_are_zero(huffman_payload, sample_count, trailing_bits)) {
                for (size_t i = 0U; i < sample_count; ++i) {
                    if (read_bit(huffman_payload, i) != 0U) {
                        ++singleton_invalid_bits;
                    }
                    decoded_values[i] = only_symbol;
                }
                decoded.status = DECODE_OK;
                decoded.decoded_bytes = sample_count;
                decoded.bits_consumed = sample_count;
                decoded.padding_bits = trailing_bits;
                used_singleton_recovery = true;
                printk("[HUFFMAN_RECOVERY] singleton symbol=0x%02X | "
                       "invalid_sample_bits=%u | recovered=%u/%u from codebook\n",
                       (unsigned)only_symbol, (unsigned)singleton_invalid_bits,
                       (unsigned)sample_count, (unsigned)sample_count);
            }
        }
    }

    if (decoded.status != DECODE_OK) {
        printk("[ERROR] Huffman decode failed: %s (%u/%u samples).\n",
               decode_status_name(decoded.status),
               (unsigned)decoded.decoded_bytes, (unsigned)sample_count);
        return false;
    }
    if (decoded.padding_bits != 0U) {
        printk("[HUFFMAN] useful_bits=%u | discarded_zero_fill_bits=%u\n",
               (unsigned)decoded.bits_consumed, (unsigned)decoded.padding_bits);
    }
    if (used_singleton_recovery) {
        printk("[HUFFMAN] recovered values rely on the verified one-symbol codebook; "
               "the received bitstream still contains channel errors.\n");
    }

    printk("b[] (one-byte sensor sample values) = ");
    print_bits(decoded_values, decoded.decoded_bytes);
    printk("\n");

    uint8_t *stream_samples = stream_id == 0U ? temp_rx : humd_rx;
    for (size_t i = 0U; i < decoded.decoded_bytes; ++i) {
        if (stream_id == 1U && decoded_values[i] > 100U) {
            printk("[ERROR] Humidity sample %u is outside 0..100: %u\n",
                   (unsigned)i, (unsigned)decoded_values[i]);
            return false;
        }
        stream_samples[i] = decoded_values[i];
    }
    if (stream_id == 0U) {
        temp_sample_count = decoded.decoded_bytes;
        printk("[STREAM] TEMP decoded=%u/%u samples\n",
               (unsigned)temp_sample_count, (unsigned)sample_count);
    } else {
        humd_sample_count = decoded.decoded_bytes;
        printk("[STREAM] HUMD decoded=%u/%u samples\n",
               (unsigned)humd_sample_count, (unsigned)sample_count);
    }
    return true;
}

static void print_byte_matrix(const char *name, const uint8_t *values, size_t count)
{
    printk("[%s] %u samples, 16 values per row:\n", name, (unsigned)count);
    for (size_t i = 0U; i < count; ++i) {
        if (i % 16U == 0U) {
            printk("%03u: ", (unsigned)i);
        }
        printk("%u%s", (unsigned)values[i], (i % 16U == 15U || i + 1U == count) ? "\n" : " ");
    }
}

static bool print_paired_samples(void)
{
    if (temp_sample_count == 0U || temp_sample_count != humd_sample_count) {
        printk("[ERROR] TEMP/HUMD frames are missing or sample counts do not match.\n");
        return false;
    }

    uint8_t temp_min = UINT8_MAX;
    uint8_t temp_max = 0U;
    uint8_t humd_min = UINT8_MAX;
    uint8_t humd_max = 0U;
    uint32_t temp_sum = 0U;
    uint32_t humd_sum = 0U;

    print_byte_matrix("TEMP", temp_rx, temp_sample_count);
    print_byte_matrix("HUMD", humd_rx, humd_sample_count);
    printk("[PAIRED_SAMPLES] index | Temp (C) | Humidity (%%RH)\n");
    for (size_t i = 0U; i < temp_sample_count; ++i) {
        const uint8_t temperature = temp_rx[i];
        const uint8_t humidity = humd_rx[i];
        if (temperature < temp_min) temp_min = temperature;
        if (temperature > temp_max) temp_max = temperature;
        if (humidity < humd_min) humd_min = humidity;
        if (humidity > humd_max) humd_max = humidity;
        temp_sum += temperature;
        humd_sum += humidity;
        printk("%03u | %u | %u\n", (unsigned)(i + 1U),
               (unsigned)temperature, (unsigned)humidity);
    }

    const uint32_t temp_avg_hundredths =
        (temp_sum * 100U + (uint32_t)temp_sample_count / 2U) /
        (uint32_t)temp_sample_count;
    const uint32_t humd_avg_hundredths =
        (humd_sum * 100U + (uint32_t)humd_sample_count / 2U) /
        (uint32_t)humd_sample_count;
    printk("[BATCH] samples=%u | TEMP min/avg/max=%u/%u.%02u/%u C | "
           "HUMD min/avg/max=%u/%u.%02u/%u %%RH\n",
           (unsigned)temp_sample_count, (unsigned)temp_min,
           (unsigned)(temp_avg_hundredths / 100U),
           (unsigned)(temp_avg_hundredths % 100U), (unsigned)temp_max,
           (unsigned)humd_min, (unsigned)(humd_avg_hundredths / 100U),
           (unsigned)(humd_avg_hundredths % 100U), (unsigned)humd_max);
    return true;
}

static void print_single_stream(const char *name, const uint8_t *values,
                                size_t count, const char *unit)
{
    uint8_t minimum = UINT8_MAX;
    uint8_t maximum = 0U;
    uint32_t sum = 0U;

    print_byte_matrix(name, values, count);
    printk("[%s_SAMPLES] index | value (%s)\n", name, unit);
    for (size_t i = 0U; i < count; ++i) {
        if (values[i] < minimum) minimum = values[i];
        if (values[i] > maximum) maximum = values[i];
        sum += values[i];
        printk("%03u | %u\n", (unsigned)(i + 1U), (unsigned)values[i]);
    }

    const uint32_t average_hundredths =
        (sum * 100U + (uint32_t)count / 2U) / (uint32_t)count;
    printk("[STREAM_STATS] %s samples=%u | min/avg/max=%u/%u.%02u/%u %s\n",
           name, (unsigned)count, (unsigned)minimum,
           (unsigned)(average_hundredths / 100U),
           (unsigned)(average_hundredths % 100U), (unsigned)maximum, unit);
}

int main(void)
{
    bool all_frames_ok = true;
    for (size_t i = 0U; i < FIXED_FRAME_COUNT; ++i) {
        if (!decode_one_frame(&fixed_frames[i])) {
            all_frames_ok = false;
        }
    }
    if (all_frames_ok) {
        if (temp_sample_count != 0U && humd_sample_count != 0U) {
            if (!print_paired_samples()) {
                all_frames_ok = false;
            }
        } else if (temp_sample_count != 0U) {
            print_single_stream("TEMP", temp_rx, temp_sample_count, "C");
        } else if (humd_sample_count != 0U) {
            print_single_stream("HUMD", humd_rx, humd_sample_count, "%RH");
        }
    }
    if (!all_frames_ok) {
        printk("[ERROR] One or more frames failed to decode.\n");
    }
    return 0;
}
