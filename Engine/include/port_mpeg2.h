#pragma once

// A small MPEG-2 video decoder (ISO/IEC 13818-2, main profile 4:2:0) for the films on a PS2 disc, so the engine
// needs no FFmpeg on iOS. Feed it elementary stream bytes in pieces of any size; pictures come out in display order.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <utility>
#include <vector>

namespace port_mpeg2
{
struct Picture
{
    int width = 0;
    int height = 0;
    int repeatFields = 0; // extra field periods this picture stays up
    int64_t pts90k = -1;
    std::vector<uint8_t> rgba;
};

using Sink = std::function<void(Picture &&)>;

namespace detail
{
struct Code
{
    int16_t value = 0; // -1 marks a code that does not exist
    uint8_t run = 0;
    uint8_t length = 0;
};

struct Row
{
    const char *bits;
    int value;
    int run = 0;
};

template <int Bits>
struct Table
{
    std::vector<Code> codes = std::vector<Code>(size_t{1} << Bits);

    template <size_t N>
    explicit Table(const Row (&rows)[N])
    {
        for (const Row &row : rows)
            add(row);
    }
    void add(const Row &row)
    {
        const int length = static_cast<int>(std::strlen(row.bits));
        uint32_t code = 0;
        for (int i = 0; i < length; ++i)
            code = code << 1 | static_cast<uint32_t>(row.bits[i] == '1');
        const uint32_t first = code << (Bits - length);
        for (uint32_t i = 0; i < (1u << (Bits - length)); ++i)
            codes[first + i] = {static_cast<int16_t>(row.value), static_cast<uint8_t>(row.run), static_cast<uint8_t>(length)};
    }
};

constexpr int kEndOfBlock = 0;
constexpr int kEscape = 100;

// Table B.1
inline const Table<11> &addressIncrement()
{
    static const Row rows[] = {
        {"1", 1}, {"011", 2}, {"010", 3}, {"0011", 4}, {"0010", 5}, {"00011", 6}, {"00010", 7}, {"0000111", 8}, {"0000110", 9},
        {"00001011", 10}, {"00001010", 11}, {"00001001", 12}, {"00001000", 13}, {"00000111", 14}, {"00000110", 15},
        {"0000010111", 16}, {"0000010110", 17}, {"0000010101", 18}, {"0000010100", 19}, {"0000010011", 20}, {"0000010010", 21},
        {"00000100011", 22}, {"00000100010", 23}, {"00000100001", 24}, {"00000100000", 25}, {"00000011111", 26},
        {"00000011110", 27}, {"00000011101", 28}, {"00000011100", 29}, {"00000011011", 30}, {"00000011010", 31},
        {"00000011001", 32}, {"00000011000", 33}, {"00000001000", kEscape}};
    static const Table<11> table(rows);
    return table;
}

enum MacroblockFlag
{
    Intra = 1,
    Pattern = 2,
    Backward = 4,
    Forward = 8,
    Quant = 16
};

// Tables B.2, B.3 and B.4
inline const Table<6> &macroblockType(int pictureType)
{
    static const Row iRows[] = {{"1", Intra}, {"01", Intra | Quant}};
    static const Row pRows[] = {{"1", Forward | Pattern}, {"01", Pattern}, {"001", Forward}, {"00011", Intra},
                                {"00010", Quant | Forward | Pattern}, {"00001", Quant | Pattern}, {"000001", Quant | Intra}};
    static const Row bRows[] = {{"10", Forward | Backward}, {"11", Forward | Backward | Pattern}, {"010", Backward},
                                {"011", Backward | Pattern}, {"0010", Forward}, {"0011", Forward | Pattern}, {"00011", Intra},
                                {"00010", Quant | Forward | Backward | Pattern}, {"000011", Quant | Forward | Pattern},
                                {"000010", Quant | Backward | Pattern}, {"000001", Quant | Intra}};
    static const Table<6> i(iRows), p(pRows), b(bRows);
    return pictureType == 1 ? i : pictureType == 2 ? p : b;
}

// Table B.9
inline const Table<9> &codedBlockPattern()
{
    static const Row rows[] = {
        {"111", 60}, {"1101", 4}, {"1100", 8}, {"1011", 16}, {"1010", 32}, {"10011", 12}, {"10010", 48}, {"10001", 20},
        {"10000", 40}, {"01111", 28}, {"01110", 44}, {"01101", 52}, {"01100", 56}, {"01011", 1}, {"01010", 61}, {"01001", 2},
        {"01000", 62}, {"001111", 24}, {"001110", 36}, {"001101", 3}, {"001100", 63}, {"0010111", 5}, {"0010110", 9},
        {"0010101", 17}, {"0010100", 33}, {"0010011", 6}, {"0010010", 10}, {"0010001", 18}, {"0010000", 34},
        {"00011111", 7}, {"00011110", 11}, {"00011101", 19}, {"00011100", 35}, {"00011011", 13}, {"00011010", 49},
        {"00011001", 21}, {"00011000", 41}, {"00010111", 14}, {"00010110", 50}, {"00010101", 22}, {"00010100", 42},
        {"00010011", 15}, {"00010010", 51}, {"00010001", 23}, {"00010000", 43}, {"00001111", 25}, {"00001110", 37},
        {"00001101", 26}, {"00001100", 38}, {"00001011", 29}, {"00001010", 45}, {"00001001", 53}, {"00001000", 57},
        {"00000111", 30}, {"00000110", 46}, {"00000101", 54}, {"00000100", 58}, {"000000111", 31}, {"000000110", 47},
        {"000000101", 55}, {"000000100", 59}, {"000000011", 27}, {"000000010", 39}, {"000000001", 0}};
    static const Table<9> table(rows);
    return table;
}

// Table B.10 without the sign bit
inline const Table<10> &motionCode()
{
    static const Row rows[] = {
        {"1", 0}, {"01", 1}, {"001", 2}, {"0001", 3}, {"000011", 4}, {"0000101", 5}, {"0000100", 6}, {"0000011", 7},
        {"000001011", 8}, {"000001010", 9}, {"000001001", 10}, {"0000010001", 11}, {"0000010000", 12}, {"0000001111", 13},
        {"0000001110", 14}, {"0000001101", 15}, {"0000001100", 16}};
    static const Table<10> table(rows);
    return table;
}

// Tables B.12 and B.13
inline const Table<10> &dcSize(bool chroma)
{
    static const Row lumaRows[] = {{"100", 0}, {"00", 1}, {"01", 2}, {"101", 3}, {"110", 4}, {"1110", 5}, {"11110", 6},
                                   {"111110", 7}, {"1111110", 8}, {"11111110", 9}, {"111111110", 10}, {"111111111", 11}};
    static const Row chromaRows[] = {{"00", 0}, {"01", 1}, {"10", 2}, {"110", 3}, {"1110", 4}, {"11110", 5}, {"111110", 6},
                                     {"1111110", 7}, {"11111110", 8}, {"111111110", 9}, {"1111111110", 10}, {"1111111111", 11}};
    static const Table<10> l(lumaRows), c(chromaRows);
    return chroma ? c : l;
}

// Tables B.14 (zero) and B.15 (one), without the sign bit; value is the level.
inline const Table<16> &coefficients(int format)
{
    static const Row shared[] = {
        {"000001", kEscape},
        {"000000011100", 3, 3}, {"000000010010", 3, 4}, {"000000011110", 2, 6}, {"000000010101", 2, 7}, {"000000010001", 2, 8},
        {"000000011111", 1, 17}, {"000000011010", 1, 18}, {"000000011001", 1, 19}, {"000000010111", 1, 20}, {"000000010110", 1, 21},
        {"0000000010110", 6, 1}, {"0000000010101", 7, 1}, {"0000000010100", 5, 2}, {"0000000010011", 4, 3}, {"0000000010010", 3, 5},
        {"0000000010001", 2, 9}, {"0000000010000", 2, 10}, {"0000000011111", 1, 22}, {"0000000011110", 1, 23},
        {"0000000011101", 1, 24}, {"0000000011100", 1, 25}, {"0000000011011", 1, 26},
        {"00000000011111", 16}, {"00000000011110", 17}, {"00000000011101", 18}, {"00000000011100", 19}, {"00000000011011", 20},
        {"00000000011010", 21}, {"00000000011001", 22}, {"00000000011000", 23}, {"00000000010111", 24}, {"00000000010110", 25},
        {"00000000010101", 26}, {"00000000010100", 27}, {"00000000010011", 28}, {"00000000010010", 29}, {"00000000010001", 30},
        {"00000000010000", 31},
        {"000000000011000", 32}, {"000000000010111", 33}, {"000000000010110", 34}, {"000000000010101", 35}, {"000000000010100", 36},
        {"000000000010011", 37}, {"000000000010010", 38}, {"000000000010001", 39}, {"000000000010000", 40},
        {"000000000011111", 8, 1}, {"000000000011110", 9, 1}, {"000000000011101", 10, 1}, {"000000000011100", 11, 1},
        {"000000000011011", 12, 1}, {"000000000011010", 13, 1}, {"000000000011001", 14, 1},
        {"0000000000010011", 15, 1}, {"0000000000010010", 16, 1}, {"0000000000010001", 17, 1}, {"0000000000010000", 18, 1},
        {"0000000000010100", 3, 6}, {"0000000000011010", 2, 11}, {"0000000000011001", 2, 12}, {"0000000000011000", 2, 13},
        {"0000000000010111", 2, 14}, {"0000000000010110", 2, 15}, {"0000000000010101", 2, 16}, {"0000000000011111", 1, 27},
        {"0000000000011110", 1, 28}, {"0000000000011101", 1, 29}, {"0000000000011100", 1, 30}, {"0000000000011011", 1, 31}};
    static const Row zero[] = {
        {"10", kEndOfBlock}, {"11", 1}, {"011", 1, 1}, {"0100", 2}, {"0101", 1, 2}, {"00101", 3}, {"00111", 1, 3}, {"00110", 1, 4},
        {"000110", 2, 1}, {"000111", 1, 5}, {"000101", 1, 6}, {"000100", 1, 7}, {"0000110", 4}, {"0000100", 2, 2}, {"0000111", 1, 8},
        {"0000101", 1, 9}, {"00100110", 5}, {"00100001", 6}, {"00100101", 3, 1}, {"00100100", 2, 3}, {"00100111", 1, 10},
        {"00100011", 1, 11}, {"00100010", 1, 12}, {"00100000", 1, 13}, {"0000001010", 7}, {"0000001100", 4, 1}, {"0000001011", 3, 2},
        {"0000001111", 2, 4}, {"0000001001", 2, 5}, {"0000001110", 1, 14}, {"0000001101", 1, 15}, {"0000001000", 1, 16},
        {"000000011101", 8}, {"000000011000", 9}, {"000000010011", 10}, {"000000010000", 11}, {"000000011011", 5, 1},
        {"000000010100", 4, 2}, {"0000000011010", 12}, {"0000000011001", 13}, {"0000000011000", 14}, {"0000000010111", 15}};
    static const Row one[] = {
        {"0110", kEndOfBlock}, {"10", 1}, {"010", 1, 1}, {"110", 2}, {"00101", 1, 2}, {"0111", 3}, {"00111", 1, 3}, {"000110", 1, 4},
        {"00110", 2, 1}, {"000111", 1, 5}, {"0000110", 1, 6}, {"0000100", 1, 7}, {"11100", 4}, {"0000111", 2, 2}, {"0000101", 1, 8},
        {"1111000", 1, 9}, {"11101", 5}, {"000101", 6}, {"1111001", 3, 1}, {"00100110", 2, 3}, {"1111010", 1, 10}, {"00100001", 1, 11},
        {"00100101", 1, 12}, {"00100100", 1, 13}, {"000100", 7}, {"00100111", 4, 1}, {"11111100", 3, 2}, {"11111101", 2, 4},
        {"000000100", 2, 5}, {"000000101", 1, 14}, {"000000111", 1, 15}, {"0000001101", 1, 16}, {"1111011", 8}, {"1111100", 9},
        {"00100011", 10}, {"00100010", 11}, {"00100000", 5, 1}, {"0000001100", 4, 2}, {"11111010", 12}, {"11111011", 13},
        {"11111110", 14}, {"11111111", 15}};
    static const auto build = [](const auto &rows) {
        Table<16> table(rows);
        for (const Row &row : shared)
            table.add(row);
        return table;
    };
    static const Table<16> b14 = build(zero), b15 = build(one);
    return format ? b15 : b14;
}

inline constexpr uint8_t kZigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
inline constexpr uint8_t kAlternate[64] = {
    0, 8, 16, 24, 1, 9, 2, 10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3, 11, 4, 12, 19, 27, 34, 42, 50, 58, 35, 43,
    51, 59, 20, 28, 5, 13, 6, 14, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61, 22, 30, 7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63};
inline constexpr uint8_t kIntraMatrix[64] = {
    8, 16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
inline constexpr uint8_t kNonlinearScale[32] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112};

// Reads past the end give zeros, which no valid code starts with for long: a damaged slice ends by itself.
class Bits
{
public:
    Bits(const uint8_t *data, size_t size) : m_data(data), m_size(size) {}

    uint32_t peek(int count) const
    {
        const size_t byte = m_position >> 3;
        uint64_t window = 0;
        for (size_t i = 0; i < 5; ++i)
            window = window << 8 | (byte + i < m_size ? m_data[byte + i] : 0u);
        return static_cast<uint32_t>((window >> (40 - static_cast<int>(m_position & 7) - count)) & ((uint64_t{1} << count) - 1));
    }
    void skip(int count) { m_position += static_cast<size_t>(count); }
    uint32_t get(int count)
    {
        const uint32_t value = peek(count);
        skip(count);
        return value;
    }
    bool ended() const { return m_position >= m_size * 8; }

    template <int N>
    Code code(const Table<N> &table)
    {
        Code found = table.codes[peek(N)];
        if (found.length == 0)
            found.value = -1;
        skip(found.length);
        return found;
    }

private:
    const uint8_t *m_data;
    size_t m_size;
    size_t m_position = 0;
};

inline uint8_t clamp255(int value) { return static_cast<uint8_t>(value < 0 ? 0 : value > 255 ? 255 : value); }

inline void inverseDct(int16_t *block)
{
    constexpr int W1 = 2841, W2 = 2676, W3 = 2408, W5 = 1609, W6 = 1108, W7 = 565;
    const auto pass = [](int16_t *b, int step, bool columns) {
        const int up = columns ? 8 : 11;
        int x0 = b[0] * (1 << up) + (columns ? 8192 : 128), x1 = b[4 * step] * (1 << up);
        int x2 = b[6 * step], x3 = b[2 * step], x4 = b[1 * step], x5 = b[7 * step], x6 = b[5 * step], x7 = b[3 * step];
        const int round = columns ? 4 : 0, down = columns ? 3 : 0;
        int x8 = W7 * (x4 + x5) + round;
        x4 = (x8 + (W1 - W7) * x4) >> down;
        x5 = (x8 - (W1 + W7) * x5) >> down;
        x8 = W3 * (x6 + x7) + round;
        x6 = (x8 - (W3 - W5) * x6) >> down;
        x7 = (x8 - (W3 + W5) * x7) >> down;
        x8 = x0 + x1;
        x0 -= x1;
        x1 = W6 * (x3 + x2) + round;
        x2 = (x1 - (W2 + W6) * x2) >> down;
        x3 = (x1 + (W2 - W6) * x3) >> down;
        x1 = x4 + x6;
        x4 -= x6;
        x6 = x5 + x7;
        x5 -= x7;
        x7 = x8 + x3;
        x8 -= x3;
        x3 = x0 + x2;
        x0 -= x2;
        x2 = (181 * (x4 + x5) + 128) >> 8;
        x4 = (181 * (x4 - x5) + 128) >> 8;
        const int shift = columns ? 14 : 8;
        b[0] = static_cast<int16_t>((x7 + x1) >> shift);
        b[1 * step] = static_cast<int16_t>((x3 + x2) >> shift);
        b[2 * step] = static_cast<int16_t>((x0 + x4) >> shift);
        b[3 * step] = static_cast<int16_t>((x8 + x6) >> shift);
        b[4 * step] = static_cast<int16_t>((x8 - x6) >> shift);
        b[5 * step] = static_cast<int16_t>((x0 - x4) >> shift);
        b[6 * step] = static_cast<int16_t>((x3 - x2) >> shift);
        b[7 * step] = static_cast<int16_t>((x7 - x1) >> shift);
    };
    for (int i = 0; i < 8; ++i)
        pass(block + 8 * i, 1, false);
    for (int i = 0; i < 8; ++i)
        pass(block + i, 8, true);
}
} // namespace detail

class Decoder
{
public:
    void feed(const uint8_t *data, size_t size, int64_t pts90k, const Sink &sink)
    {
        if (pts90k >= 0)
            m_timestamps.emplace_back(m_consumed + m_buffer.size(), pts90k);
        m_buffer.insert(m_buffer.end(), data, data + size);
        parse(false, sink);
    }

    void flush(const Sink &sink)
    {
        parse(true, sink);
        finishPicture(sink);
        if (m_haveHeld)
            sink(std::move(m_held));
        m_haveHeld = false;
    }

private:
    struct Frame
    {
        std::array<std::vector<uint8_t>, 3> planes;
    };
    struct Plane
    {
        uint8_t *data;
        int stride;
        int width;
        int height;
    };
    enum Structure
    {
        TopField = 1,
        BottomField = 2,
        FramePicture = 3
    };

    // ---- Units: from one start code to the next --------------------------------------------------

    void parse(bool last, const Sink &sink)
    {
        size_t start = findStart(0);
        while (start < m_buffer.size())
        {
            size_t end = findStart(std::max(start + 4, m_scanned));
            if (end >= m_buffer.size())
            {
                m_scanned = m_buffer.size() > 3 ? m_buffer.size() - 3 : 0;
                if (!last)
                    break;
                end = m_buffer.size();
            }
            m_scanned = 0;
            if (end >= start + 4)
                unit(m_buffer[start + 3], m_buffer.data() + start + 4, end - start - 4, m_consumed + start, sink);
            start = end;
        }
        const size_t drop = std::min(start, last || start < m_buffer.size() ? m_buffer.size() : m_buffer.size() - std::min<size_t>(3, m_buffer.size()));
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + static_cast<std::ptrdiff_t>(drop));
        m_consumed += drop;
        m_scanned -= std::min(m_scanned, drop);
    }

    size_t findStart(size_t from) const
    {
        for (size_t i = from; i + 4 <= m_buffer.size(); ++i)
            if (m_buffer[i] == 0 && m_buffer[i + 1] == 0 && m_buffer[i + 2] == 1)
                return i;
        return m_buffer.size();
    }

    void unit(uint8_t code, const uint8_t *data, size_t size, uint64_t position, const Sink &sink)
    {
        detail::Bits bits(data, size);
        if (code == 0x00)
        {
            finishField(sink);
            pictureHeader(bits, position);
        }
        else if (code >= 0x01 && code <= 0xAF)
        {
            if (m_headerSeen && beginPicture(sink))
                slice(bits, code - 1);
        }
        else if (code == 0xB3)
        {
            finishPicture(sink);
            sequenceHeader(bits);
        }
        else if (code == 0xB5)
            extension(bits);
        else if (code == 0xB7)
        {
            finishPicture(sink);
            if (m_haveHeld)
                sink(std::move(m_held));
            m_haveHeld = false;
        }
    }

    // ---- Headers ---------------------------------------------------------------------------------

    void sequenceHeader(detail::Bits &bits)
    {
        const int width = static_cast<int>(bits.get(12)), height = static_cast<int>(bits.get(12));
        bits.skip(4 + 4 + 18 + 1 + 10 + 1);
        std::copy(std::begin(detail::kIntraMatrix), std::end(detail::kIntraMatrix), m_intraMatrix);
        std::fill(std::begin(m_interMatrix), std::end(m_interMatrix), uint8_t{16});
        if (bits.get(1))
            readMatrix(bits, m_intraMatrix);
        if (bits.get(1))
            readMatrix(bits, m_interMatrix);
        m_progressiveSequence = true;
        if (width == 0 || height == 0 || (width == m_width && height == m_height))
            return;
        m_width = width;
        m_height = height;
        m_columns = (width + 15) / 16;
        m_rows = (height + 31) / 32 * 2; // whole pairs, for field pictures
        for (Frame &frame : m_frames)
        {
            frame.planes[0].assign(static_cast<size_t>(m_columns) * 16 * static_cast<size_t>(m_rows) * 16, 0);
            frame.planes[1].assign(frame.planes[0].size() / 4, 128);
            frame.planes[2].assign(frame.planes[0].size() / 4, 128);
        }
        m_references = 0;
    }

    static void readMatrix(detail::Bits &bits, uint8_t *matrix)
    {
        for (int i = 0; i < 64; ++i)
            matrix[detail::kZigzag[i]] = static_cast<uint8_t>(bits.get(8));
    }

    void pictureHeader(detail::Bits &bits, uint64_t position)
    {
        bits.skip(10);
        m_type = static_cast<int>(bits.get(3));
        m_headerSeen = m_width != 0 && m_type >= 1 && m_type <= 3;
        m_started = false;
        m_structure = FramePicture;
        m_topFirst = m_progressiveFrame = m_framePredFrameDct = true;
        m_repeatFirst = m_concealment = m_scaleType = m_alternateScan = false;
        m_vlcFormat = m_dcPrecision = 0;
        for (auto &direction : m_fCode)
            direction[0] = direction[1] = 1;
        m_pts = -1;
        while (!m_timestamps.empty() && m_timestamps.front().first <= position)
        {
            m_pts = m_timestamps.front().second;
            m_timestamps.pop_front();
        }
    }

    void extension(detail::Bits &bits)
    {
        switch (bits.get(4))
        {
        case 1:
            bits.skip(8);
            m_progressiveSequence = bits.get(1) != 0;
            break;
        case 3:
            if (bits.get(1))
                readMatrix(bits, m_intraMatrix);
            if (bits.get(1))
                readMatrix(bits, m_interMatrix);
            break;
        case 8:
            for (auto &direction : m_fCode)
                for (int &code : direction)
                    code = static_cast<int>(bits.get(4));
            m_dcPrecision = static_cast<int>(bits.get(2));
            m_structure = static_cast<int>(bits.get(2));
            if (m_structure == 0)
                m_structure = FramePicture;
            m_topFirst = bits.get(1) != 0;
            m_framePredFrameDct = bits.get(1) != 0;
            m_concealment = bits.get(1) != 0;
            m_scaleType = bits.get(1) != 0;
            m_vlcFormat = static_cast<int>(bits.get(1));
            m_alternateScan = bits.get(1) != 0;
            m_repeatFirst = bits.get(1) != 0;
            bits.skip(1);
            m_progressiveFrame = bits.get(1) != 0;
            break;
        default:
            break;
        }
    }

    // ---- Pictures --------------------------------------------------------------------------------

    // Called for each slice; does its work once per picture. False means the picture cannot be decoded.
    bool beginPicture(const Sink &sink)
    {
        if (m_started)
            return m_usable;
        m_secondField = m_fieldsDone != 0 && m_structure != FramePicture && m_fieldsDone == (m_structure ^ 3);
        if (!m_secondField)
        {
            finishPicture(sink);
            if (m_type == 3)
                m_current = 2;
            else
            {
                if (m_haveHeld)
                    sink(std::move(m_held));
                m_haveHeld = false;
                m_newest ^= 1;
                m_current = m_newest;
                m_references = std::min(m_references + 1, 2);
            }
            m_open = true;
            m_openType = m_type;
            m_openPts = m_pts;
            m_openRepeat = !m_repeatFirst ? 0 : m_progressiveSequence ? (m_topFirst ? 4 : 2) : m_progressiveFrame ? 1 : 0;
        }
        m_started = true;
        m_usable = m_type != 3 || m_references == 2; // B pictures before the second reference belong to a cut-off group
        m_openUsable = m_secondField ? m_openUsable && m_usable : m_usable;
        return m_usable;
    }

    void finishField(const Sink &sink)
    {
        if (!m_started)
            return;
        m_started = false;
        m_fieldsDone = m_secondField ? int{FramePicture} : m_structure;
        if (m_fieldsDone == FramePicture)
            finishPicture(sink);
    }

    void finishPicture(const Sink &sink)
    {
        m_started = false;
        m_fieldsDone = 0;
        if (!m_open)
            return;
        m_open = false;
        if (!m_openUsable)
            return;
        Picture picture = convert(m_frames[static_cast<size_t>(m_current)]);
        picture.pts90k = m_openPts;
        picture.repeatFields = m_openRepeat;
        if (m_openType == 3)
            sink(std::move(picture));
        else
        {
            m_held = std::move(picture);
            m_haveHeld = true;
        }
    }

    Picture convert(const Frame &frame) const
    {
        Picture picture;
        picture.width = m_width;
        picture.height = m_height;
        picture.rgba.resize(static_cast<size_t>(m_width) * static_cast<size_t>(m_height) * 4);
        const int stride = m_columns * 16;
        uint8_t *out = picture.rgba.data();
        for (int y = 0; y < m_height; ++y)
        {
            const uint8_t *luma = frame.planes[0].data() + y * stride;
            const uint8_t *cb = frame.planes[1].data() + y / 2 * (stride / 2), *cr = frame.planes[2].data() + y / 2 * (stride / 2);
            for (int x = 0; x < m_width; ++x, out += 4)
            {
                const int l = (luma[x] - 16) * 19077, b = cb[x / 2] - 128, r = cr[x / 2] - 128; // BT.601, 14 fraction bits
                out[0] = detail::clamp255((l + 26149 * r + 8192) >> 14);
                out[1] = detail::clamp255((l - 6419 * b - 13320 * r + 8192) >> 14);
                out[2] = detail::clamp255((l + 33050 * b + 8192) >> 14);
                out[3] = 255;
            }
        }
        return picture;
    }

    // ---- Slices ----------------------------------------------------------------------------------

    void resetDc() { m_dc[0] = m_dc[1] = m_dc[2] = 1 << (7 + m_dcPrecision); }
    void resetMotion() { std::memset(m_predictor, 0, sizeof(m_predictor)); }
    int scale(uint32_t code) const { return m_scaleType ? detail::kNonlinearScale[code] : static_cast<int>(code) * 2; }

    void slice(detail::Bits &bits, int row)
    {
        const int rows = m_structure == FramePicture ? m_rows : m_rows / 2;
        if (row >= rows)
            return;
        int quantiser = scale(bits.get(5));
        if (bits.peek(1))
        {
            bits.skip(9);
            while (bits.peek(1))
                bits.skip(9);
        }
        bits.skip(1);
        resetDc();
        resetMotion();
        int address = row * m_columns - 1;
        bool first = true;
        int lastFlags = 0;
        while (!bits.ended() && bits.peek(23) != 0)
        {
            int increment = 0;
            detail::Code code = bits.code(detail::addressIncrement());
            for (; code.value == detail::kEscape; code = bits.code(detail::addressIncrement()))
                increment += 33;
            if (code.value < 0)
                return;
            increment += code.value;
            if (address + increment >= rows * m_columns)
                return;
            if (!first && increment > 1)
            {
                resetDc();
                if (m_type == 2)
                    resetMotion();
                m_motionType = m_structure == FramePicture ? 2 : 1;
                for (int i = 1; i < increment; ++i)
                    predictSkipped(address + i, m_type == 2 ? int{detail::Forward} : lastFlags);
            }
            address += increment;
            first = false;
            if (!macroblock(bits, address, quantiser, lastFlags))
                return;
        }
    }

    void predictSkipped(int address, int flags)
    {
        for (int s = 0; s < 2; ++s)
        {
            m_select[0][s] = m_structure == BottomField;
            m_vector[0][s][0] = m_predictor[0][s][0];
            m_vector[0][s][1] = m_predictor[0][s][1];
        }
        predict(address, flags);
    }

    bool macroblock(detail::Bits &bits, int address, int &quantiser, int &flags)
    {
        const detail::Code type = bits.code(detail::macroblockType(m_type));
        if (type.value < 0)
            return false;
        flags = type.value;
        const bool framePicture = m_structure == FramePicture;
        m_motionType = framePicture ? 2 : 1;
        if (flags & (detail::Forward | detail::Backward))
        {
            if (!framePicture || !m_framePredFrameDct)
                m_motionType = static_cast<int>(bits.get(2));
            if (m_motionType == 0)
                return false;
        }
        const bool fieldDct = framePicture && !m_framePredFrameDct && (flags & (detail::Intra | detail::Pattern)) && bits.get(1);
        if (flags & detail::Quant)
            quantiser = scale(bits.get(5));
        const bool concealed = (flags & detail::Intra) && m_concealment;
        if (((flags & detail::Forward) || concealed) && !motionVectors(bits, 0))
            return false;
        if ((flags & detail::Backward) && !motionVectors(bits, 1))
            return false;
        if (concealed)
            bits.skip(1);
        int pattern = flags & detail::Intra ? 63 : 0;
        if (flags & detail::Pattern)
        {
            const detail::Code coded = bits.code(detail::codedBlockPattern());
            if (coded.value < 0)
                return false;
            pattern = coded.value;
        }

        if (flags & detail::Intra)
        {
            if (!m_concealment)
                resetMotion();
        }
        else
        {
            resetDc();
            if (m_type == 2 && !(flags & detail::Forward))
            {
                resetMotion();
                predictSkipped(address, detail::Forward);
            }
            else
                predict(address, flags);
        }

        const int x = address % m_columns * 16, y = address / m_columns * 16;
        for (int i = 0; i < 6; ++i)
        {
            if (!(pattern & (32 >> i)))
                continue;
            alignas(16) int16_t block[64] = {};
            if (!coefficients(bits, block, i, (flags & detail::Intra) != 0, quantiser))
                return false;
            detail::inverseDct(block);
            const Plane plane = target(m_frames[static_cast<size_t>(m_current)], i < 4 ? 0 : i - 3, m_structure);
            uint8_t *out = nullptr;
            int stride = plane.stride;
            if (i >= 4)
                out = plane.data + y / 2 * stride + x / 2;
            else if (fieldDct)
            {
                out = plane.data + (y + (i >> 1)) * stride + x + (i & 1) * 8;
                stride *= 2;
            }
            else
                out = plane.data + (y + (i >> 1) * 8) * stride + x + (i & 1) * 8;
            for (int line = 0; line < 8; ++line, out += stride)
                for (int column = 0; column < 8; ++column)
                    out[column] = detail::clamp255(block[line * 8 + column] + (flags & detail::Intra ? 0 : out[column]));
        }
        return true;
    }

    bool coefficients(detail::Bits &bits, int16_t *block, int index, bool intra, int quantiser)
    {
        const uint8_t *scan = m_alternateScan ? detail::kAlternate : detail::kZigzag;
        const uint8_t *matrix = intra ? m_intraMatrix : m_interMatrix;
        const detail::Table<16> &table = detail::coefficients(intra ? m_vlcFormat : 0);
        int at = 0, sum = 0;
        if (intra)
        {
            const int component = index < 4 ? 0 : index - 3;
            const detail::Code size = bits.code(detail::dcSize(component != 0));
            if (size.value < 0)
                return false;
            if (size.value)
            {
                const int raw = static_cast<int>(bits.get(size.value));
                m_dc[component] += raw >> (size.value - 1) ? raw : raw - (1 << size.value) + 1;
            }
            const int value = std::clamp(m_dc[component] * (1 << (3 - m_dcPrecision)), -2048, 2047);
            block[0] = static_cast<int16_t>(value);
            sum = value;
            at = 1;
        }
        else if (bits.peek(1)) // the first coefficient cannot be an end of block, so "1" is short for level 1
        {
            bits.skip(1);
            const int value = std::min(3 * matrix[0] * quantiser / 32, 2047);
            sum = bits.get(1) ? -value : value;
            block[0] = static_cast<int16_t>(sum);
            at = 1;
        }
        while (true)
        {
            const detail::Code code = bits.code(table);
            if (code.value < 0)
                return false;
            if (code.value == detail::kEndOfBlock)
                break;
            int level = code.value, run = code.run;
            bool negative = false;
            if (level == detail::kEscape)
            {
                run = static_cast<int>(bits.get(6));
                level = static_cast<int>(bits.get(12));
                negative = level >= 2048;
                if (negative)
                    level = 4096 - level;
            }
            else
                negative = bits.get(1) != 0;
            at += run;
            if (at > 63)
                return false;
            const int position = scan[at++];
            int value = (2 * level + (intra ? 0 : 1)) * matrix[position] * quantiser / 32;
            value = negative ? std::max(-value, -2048) : std::min(value, 2047);
            block[position] = static_cast<int16_t>(value);
            sum += value;
        }
        if (!(sum & 1))
            block[63] = static_cast<int16_t>(block[63] ^ 1); // mismatch control
        return true;
    }

    // ---- Motion ----------------------------------------------------------------------------------

    bool motionVectors(detail::Bits &bits, int s)
    {
        const bool framePicture = m_structure == FramePicture;
        const bool dual = m_motionType == 3;
        const bool halved = framePicture && m_motionType != 2; // field vectors inside a frame picture
        const bool two = framePicture ? m_motionType == 1 : m_motionType == 2;
        const bool selects = !dual && !(framePicture && m_motionType == 2);
        for (int r = 0; r < (two ? 2 : 1); ++r)
        {
            if (selects)
                m_select[r][s] = bits.get(1) != 0;
            for (int t = 0; t < 2; ++t)
            {
                const detail::Code code = bits.code(detail::motionCode());
                if (code.value < 0)
                    return false;
                const int size = std::clamp(m_fCode[s][t] - 1, 0, 8);
                int delta = code.value;
                if (delta)
                {
                    const bool negative = bits.get(1) != 0;
                    if (size)
                        delta = ((delta - 1) << size) + static_cast<int>(bits.get(size)) + 1;
                    delta = negative ? -delta : delta;
                }
                if (dual)
                    m_dual[t] = bits.get(1) ? (bits.get(1) ? -1 : 1) : 0;
                const int limit = 16 << size;
                int value = (halved && t == 1 ? m_predictor[r][s][t] >> 1 : m_predictor[r][s][t]) + delta;
                if (value >= limit)
                    value -= 2 * limit;
                else if (value < -limit)
                    value += 2 * limit;
                m_vector[r][s][t] = value;
                m_predictor[r][s][t] = halved && t == 1 ? value * 2 : value;
            }
        }
        if (!two)
            for (int t = 0; t < 2; ++t)
                m_predictor[1][s][t] = m_predictor[0][s][t];
        return true;
    }

    // One plane of a frame, or of one of its fields.
    Plane target(Frame &frame, int plane, int structure) const
    {
        const int shift = plane ? 1 : 0;
        const int stride = m_columns * 16 >> shift, height = m_rows * 16 >> shift;
        uint8_t *data = frame.planes[static_cast<size_t>(plane)].data();
        if (structure == FramePicture)
            return {data, stride, stride, height};
        return {data + (structure == BottomField ? stride : 0), stride * 2, stride, height / 2};
    }

    void predict(int address, int flags)
    {
        const int x = address % m_columns * 16, y = address / m_columns * 16;
        const bool framePicture = m_structure == FramePicture;
        bool average = false;
        for (int s = 0; s < 2; ++s)
        {
            if (!(flags & (s ? detail::Backward : detail::Forward)))
                continue;
            Frame &reference = m_frames[static_cast<size_t>(s ? m_newest : m_newest ^ 1)];
            Frame &current = m_frames[static_cast<size_t>(m_current)];
            // The second field of a P frame predicts from the first one, which is in the frame being decoded.
            const auto field = [&](int parity) -> Frame & {
                return !framePicture && m_secondField && m_type == 2 && parity != m_structure ? current : reference;
            };
            const int(&vectors)[2][2][2] = m_vector;
            if (m_motionType == 3)
            {
                for (int r = 0; r < (framePicture ? 2 : 1); ++r)
                {
                    const int own = framePicture ? (r ? BottomField : TopField) : m_structure;
                    const int *v = vectors[0][s];
                    const int line = framePicture ? y / 2 : y, height = framePicture ? 8 : 16;
                    copy(field(own), own, own, x, line, height, v[0], v[1], false);
                    const int distance = !framePicture ? 1 : (own == TopField) == m_topFirst ? 1 : 3;
                    const int across = ((v[0] * distance + (v[0] > 0)) >> 1) + m_dual[0];
                    const int down = ((v[1] * distance + (v[1] > 0)) >> 1) + m_dual[1] + (own == TopField ? -1 : 1);
                    copy(field(own ^ 3), own ^ 3, own, x, line, height, across, down, true);
                }
            }
            else if (framePicture && m_motionType == 2)
                copy(reference, FramePicture, FramePicture, x, y, 16, vectors[0][s][0], vectors[0][s][1], average);
            else if (framePicture)
                for (int r = 0; r < 2; ++r)
                    copy(reference, m_select[r][s] ? BottomField : TopField, r ? BottomField : TopField, x, y / 2, 8,
                         vectors[r][s][0], vectors[r][s][1], average);
            else
                for (int r = 0; r < (m_motionType == 2 ? 2 : 1); ++r)
                {
                    const int parity = m_select[r][s] ? BottomField : TopField;
                    copy(field(parity), parity, m_structure, x, y + r * 8, m_motionType == 2 ? 8 : 16, vectors[r][s][0],
                         vectors[r][s][1], average);
                }
            average = true;
        }
    }

    void copy(Frame &from, int fromStructure, int toStructure, int x, int y, int height, int across, int down, bool average)
    {
        for (int plane = 0; plane < 3; ++plane)
        {
            const Plane source = target(from, plane, fromStructure);
            const Plane out = target(m_frames[static_cast<size_t>(m_current)], plane, toStructure);
            const int shift = plane ? 1 : 0;
            const int dx = plane ? across / 2 : across, dy = plane ? down / 2 : down;
            block(source, (x >> shift) + (dx >> 1), (y >> shift) + (dy >> 1), dx & 1, dy & 1,
                  out.data + (y >> shift) * out.stride + (x >> shift), out.stride, 16 >> shift, height >> shift, average);
        }
    }

    static void block(const Plane &source, int x, int y, int halfX, int halfY, uint8_t *out, int stride, int width, int height, bool average)
    {
        uint8_t edge[17 * 17];
        const uint8_t *in = nullptr;
        int inStride = source.stride;
        if (x >= 0 && y >= 0 && x + width + halfX <= source.width && y + height + halfY <= source.height)
            in = source.data + y * source.stride + x;
        else // only a damaged stream points outside the picture
        {
            for (int j = 0; j < height + halfY; ++j)
                for (int i = 0; i < width + halfX; ++i)
                    edge[j * 17 + i] = source.data[std::clamp(y + j, 0, source.height - 1) * source.stride + std::clamp(x + i, 0, source.width - 1)];
            in = edge;
            inStride = 17;
        }
        const int right = halfX, below = halfY ? inStride : 0;
        for (int j = 0; j < height; ++j, in += inStride, out += stride)
            for (int i = 0; i < width; ++i)
            {
                const int value = halfX && halfY ? (in[i] + in[i + 1] + in[i + below] + in[i + below + 1] + 2) >> 2
                                                 : (in[i] + in[i + right + below] + 1) >> 1;
                out[i] = static_cast<uint8_t>(average ? (out[i] + value + 1) >> 1 : value);
            }
    }

    // Stream
    std::vector<uint8_t> m_buffer;
    size_t m_scanned = 0;
    uint64_t m_consumed = 0;
    std::deque<std::pair<uint64_t, int64_t>> m_timestamps;

    // Sequence
    int m_width = 0, m_height = 0, m_columns = 0, m_rows = 0;
    bool m_progressiveSequence = true;
    uint8_t m_intraMatrix[64] = {}, m_interMatrix[64] = {};

    // Picture being read
    bool m_headerSeen = false, m_started = false, m_usable = false, m_secondField = false;
    int m_type = 0, m_structure = FramePicture, m_fieldsDone = 0;
    int m_fCode[2][2] = {{1, 1}, {1, 1}};
    int m_dcPrecision = 0, m_vlcFormat = 0;
    bool m_topFirst = true, m_framePredFrameDct = true, m_concealment = false, m_scaleType = false;
    bool m_alternateScan = false, m_repeatFirst = false, m_progressiveFrame = true;
    int64_t m_pts = -1;

    // Frame being assembled, and the reference waiting for its turn on screen
    std::array<Frame, 3> m_frames; // two references and one B picture
    int m_newest = 0, m_current = 0, m_references = 0;
    bool m_open = false, m_openUsable = false, m_haveHeld = false;
    int m_openType = 0, m_openRepeat = 0;
    int64_t m_openPts = -1;
    Picture m_held;

    // Slice and macroblock
    int m_dc[3] = {};
    int m_predictor[2][2][2] = {}, m_vector[2][2][2] = {}, m_dual[2] = {};
    bool m_select[2][2] = {};
    int m_motionType = 0;
};
} // namespace port_mpeg2
