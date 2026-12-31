// Host-side engine tests. Usage: port_tests <session|audio|overlay|gif|film|vu1|unpack|raster|raster-threads|disc|card|sha> [work dir] [fixture ELF]
#include "port_disc_layout.h"
#include "port_engine.h"
#include "port_mpeg2.h"
#include "port_overlays.h"
#include "raylib.h"
#include "runtime/gs/gs_cpu_backend.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/gs/ps2_gif_arbiter.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_vu1.h"
#include "../Engine/src/sha256.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

#define CHECK(condition, ...)                                         \
    do                                                                \
    {                                                                 \
        if (!(condition))                                             \
        {                                                             \
            std::fprintf(stderr, "FAIL %s:%d %s ", __FILE__, __LINE__, #condition); \
            std::fprintf(stderr, "" __VA_ARGS__);                     \
            std::fprintf(stderr, "\n");                               \
            std::_Exit(1);                                            \
        }                                                             \
    } while (0)

static std::string slurp(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void spit(const fs::path &path, const std::string &data)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << data;
}
static bool waitFor(const std::function<bool()> &ready, std::chrono::milliseconds limit)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!ready())
    {
        if (std::chrono::steady_clock::now() > end)
            return false;
        std::this_thread::sleep_for(5ms);
    }
    return true;
}

// Boots the recompiled fixture twice in one process.
static void session(const fs::path &work, const fs::path &elf)
{
    CHECK(port_engine_identity()->has_game);
    CHECK(port::sha256Hex(reinterpret_cast<const uint8_t *>(slurp(elf).data()), slurp(elf).size()) ==
          port_engine_identity()->elf_sha256);
    const std::string elfPath = elf.string(), disc = elf.parent_path().string(), card = (work / "mc0").string();
    fs::create_directories(card);
    const port_boot_paths paths{elfPath.c_str(), disc.c_str(), card.c_str(), nullptr};

    uint64_t serial = 0;
    std::vector<uint8_t> frame(640 * 512 * 4);
    for (int round = 0; round < 2; ++round)
    {
        std::thread runner([&] { port_engine_run(&paths); });
        CHECK(waitFor([] { return port_engine_vblank_count() > 5; }, 5000ms), "round %d", round);
        CHECK(port_engine_vblank_period_us() == 20000u, "PAL mode was not picked up");

        uint32_t width = 0, height = 0;
        const bool drawn = waitFor([&]
                                   {
            port_video_copy(frame.data(), frame.size(), &width, &height, &serial);
            const uint8_t *p = &frame[(size_t(height / 2) * width + width / 2) * 4];
            return width && p[0] == 120 && p[1] == 60 && p[2] == 200; }, 5000ms);
        const uint8_t *p = &frame[(size_t(height / 2) * width + width / 2) * 4];
        CHECK(drawn, "%ux%u centre pixel %u,%u,%u", width, height, p[0], p[1], p[2]);
        CHECK(width == 640 && height == 448, "%ux%u", width, height);

        const auto start = std::chrono::steady_clock::now();
        const uint64_t before = port_engine_vblank_count();
        std::this_thread::sleep_for(2s);
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const double rate = double(port_engine_vblank_count() - before) / seconds;
        CHECK(std::fabs(rate - 50.0) < 1.5, "vblank rate %.2f Hz", rate);

        port_engine_set_paused(true);
        std::this_thread::sleep_for(100ms);
        const uint64_t held = port_engine_vblank_count();
        std::this_thread::sleep_for(300ms);
        CHECK(port_engine_vblank_count() == held, "the game kept running while paused");
        port_engine_set_paused(false);
        CHECK(waitFor([&] { return port_engine_vblank_count() > held + 5; }, 2000ms), "the game did not resume");

        port_engine_set_paused(round == 1); // stopping must also work from the paused state
        port_engine_request_stop();
        runner.join();
        CHECK(port_engine_state() == PORT_STATE_FINISHED, "%s", port_engine_last_error());
        std::printf("round %d: %.2f Hz, %ux%u\n", round, rate, width, height);
    }

    const port_boot_paths missing{"/nonexistent/TEST", disc.c_str(), card.c_str(), nullptr};
    CHECK(port_engine_run(&missing) == PORT_STATE_FAILED);
    CHECK(std::strlen(port_engine_last_error()) > 0);
}

// Two overlays at one address: the header in guest memory picks the table.
static void overlay()
{
    using namespace port_overlays;
    static Function first[4], second[2];
    const Function a = [](uint8_t *, R5900Context *, PS2Runtime *) {};
    const Function b = [](uint8_t *, R5900Context *, PS2Runtime *) { std::abort(); };
    const Entry one[] = {{1, a}, {3, b}}, two[] = {{1, b}};
    const size_t before = g_count;
    CHECK(add({0x100, 1, 0x140, 4, first}, one, 2) && add({0x100, 2, 0x140, 2, second}, two, 1));

    std::vector<uint8_t> ram(0x200);
    const auto load = [&](uint32_t magic, uint32_t id)
    {
        std::memcpy(&ram[0x100], &magic, 4);
        std::memcpy(&ram[0x104], &id, 4);
    };
    CHECK(slot(ram.data(), 0x144) == nullptr, "nothing is loaded yet");
    load(0x336F574D, 1);
    CHECK(slot(ram.data(), 0x144) == &first[1] && *slot(ram.data(), 0x14C) == b && *slot(ram.data(), 0x140) == nullptr);
    CHECK(!slot(ram.data(), 0x13C) && !slot(ram.data(), 0x150) && !slot(ram.data(), 0x145) && !slot(nullptr, 0x144));
    load(0x336F574D, 2);
    CHECK(*slot(ram.data(), 0x144) == b && !slot(ram.data(), 0x14C));
    load(0x336F574D, 3);
    CHECK(!slot(ram.data(), 0x144));
    g_count = before;
}

// One IMAGE tag sent as several DIRECTs, and one DIRECT cut in two by the end of a transfer. The VIF counts
// the DIRECT and the GIF counts the tag: mixing them up turns every later pixel into drawing commands.
static void gif()
{
    PS2Memory memory;
    CHECK(memory.initialize());
    std::string pixels, seen;
    int others = 0;
    memory.setGifPacketCallback([&](const uint8_t *data, uint32_t size) {
        for (uint32_t at = 0; at + 16 <= size;)
        {
            uint64_t tag = 0;
            std::memcpy(&tag, data + at, 8);
            at += 16;
            const uint32_t bytes = uint32_t(tag & 0x7FFF) * 16;
            if (((tag >> 58) & 3) == 2)
                seen.append(reinterpret_cast<const char *>(data) + at, std::min(bytes, size - at)), at += std::min(bytes, size - at);
            else
                ++others;
        }
    });
    const auto code = [](uint32_t value) { return std::string(12, '\0') + std::string(reinterpret_cast<const char *>(&value), 4); };
    const auto tag = [](uint64_t low) { return std::string(reinterpret_cast<const char *>(&low), 8) + std::string(8, '\0'); };
    for (int i = 0; i < 9 * 16; ++i)
        pixels += char(0x50 + i / 16); // 0x50 is also the DIRECT command
    const std::string image = tag(9ull | 2ull << 58), end = tag(1ull << 15);
    const std::string stream = code(0x50000004u) + image + pixels.substr(0, 48) +   // 3 of 9
                               code(0x50000002u) + pixels.substr(48, 32) +          // 5 of 9
                               code(0x50000005u) + pixels.substr(80, 64) + end;     // 9 of 9, then an empty tag
    for (size_t cut = 16; cut <= stream.size(); cut += 16)
    {
        seen.clear();
        others = 0;
        memory.processVIF1Data(reinterpret_cast<const uint8_t *>(stream.data()), uint32_t(cut));
        if (cut < stream.size())
            memory.processVIF1Data(reinterpret_cast<const uint8_t *>(stream.data()) + cut, uint32_t(stream.size() - cut));
        CHECK(seen == pixels, "cut at %zu: %zu bytes", cut, seen.size());
        CHECK(others == 1, "cut at %zu: %d other tags", cut, others);
    }
}

// Encodes a 48x32 film of flat 8x8 blocks: a key picture, one moved from it, and one between the two.
static void film()
{
    std::string stream, pending;
    const auto put = [&](const std::string &bits) { pending += bits; };
    const auto number = [&](int count, uint32_t value) {
        for (int i = count; i-- > 0;)
            pending += value >> i & 1 ? '1' : '0';
    };
    const auto start = [&](int code) {
        for (; pending.size() % 8; pending += '0') {}
        for (size_t i = 0; i < pending.size(); i += 8)
            stream += char(std::stoi(pending.substr(i, 8), nullptr, 2));
        pending.clear();
        stream += std::string("\0\0\1", 3) + char(code);
    };
    std::vector<size_t> pictures;
    const auto picture = [&](int type) {
        start(0x00);
        pictures.push_back(stream.size() - 4);
        number(10, 0), number(3, uint32_t(type)), number(16, 0xFFFF);
        put(type == 1 ? "0" : type == 2 ? "01110" : "011101110");
        start(0xB5);
        number(4, 8), number(16, 0x3333), number(2, 0), number(2, 3); // f_code 3, 8-bit DC, frame picture
        put("11000001" "10");
    };
    const auto slice = [&](int row) { start(row + 1), number(5, 1), put("0"); };
    const auto luma = [](int column, int row) { return 40 + 17 * column + 60 * row; };
    static const char *const sizes[] = {"100", "00", "01", "101", "110", "1110", "11110", "111110"};

    start(0xB3);
    number(12, 48), number(12, 32), number(8, 0x13), number(18, 0x3FFFF), number(1, 1), number(10, 20), put("000");
    start(0xB5);
    number(4, 1), number(8, 0x48), put("1" "01" "0000"), number(12, 0), put("1"), number(8, 0), put("0"), number(7, 0);
    picture(1);
    for (int row = 0; row < 2; ++row)
    {
        slice(row);
        for (int x = 0, before = 128; x < 3; ++x)
        {
            put("11"); // next macroblock, intra
            for (int i = 0; i < 4; ++i)
            {
                const int now = luma(x * 2 + i % 2, row * 2 + i / 2), delta = now - before, size = int(std::bit_width(unsigned(std::abs(delta))));
                before = now;
                put(sizes[size]);
                number(size, uint32_t(delta > 0 ? delta : delta + (1 << size) - 1));
                put("10");
            }
            put("0010" "0010"); // grey
        }
    }
    picture(2);
    slice(0);
    put("1" "001" "000001011" "0" "11" "1"); // 16 pixels from the right
    put("011" "001" "1" "1");                // skip one, then the same place
    slice(1);
    for (int x = 0; x < 3; ++x)
        put(x == 0 ? "1" "001" "01" "0" "00" "1" : x == 1 ? "1" "001" "1" "1" : "1" "001" "01" "1" "00" "1"); // half a pixel, then back
    picture(3);
    for (int row = 0; row < 2; ++row)
        slice(row), put("1" "10" "1111"), put("011" "10" "1111"); // the mean of both, the middle one skipped
    start(0xB7);

    const auto grey = [](int y) { return std::min(255, ((y - 16) * 19077 + 8192) >> 14); };
    const auto key = [&](int x, int y) { return luma(x / 8, y / 8); };
    const auto moved = [&](int x, int y) {
        if (y < 16)
            return key(x < 16 ? x + 16 : x, y);
        return x < 32 ? (key(x, y) + key(x + 1, y) + 1) >> 1 : key(x, y);
    };
    for (size_t step : {size_t(1), size_t(7), stream.size()})
    {
        port_mpeg2::Decoder decoder;
        std::vector<port_mpeg2::Picture> out;
        const auto sink = [&](port_mpeg2::Picture &&next) { out.push_back(std::move(next)); };
        for (size_t at = 0; at < stream.size(); at += step)
        {
            int64_t pts = -1;
            for (size_t i = 0; i < pictures.size(); ++i)
                if (at == pictures[i])
                    pts = int64_t(i) * 100;
            decoder.feed(reinterpret_cast<const uint8_t *>(stream.data()) + at, std::min(step, stream.size() - at), pts, sink);
        }
        decoder.flush(sink);
        CHECK(out.size() == 3, "%zu pictures in steps of %zu", out.size(), step);
        CHECK(step != 1 || (out[0].pts90k == 0 && out[1].pts90k == 200 && out[2].pts90k == 100));
        for (int i = 0; i < 3; ++i)
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 48; ++x)
                {
                    const int want = i == 0 ? key(x, y) : i == 2 ? moved(x, y) : (key(x, y) + moved(x, y) + 1) >> 1;
                    const uint8_t *p = &out[size_t(i)].rgba[size_t(y * 48 + x) * 4];
                    CHECK(p[0] == grey(want) && p[1] == p[0] && p[2] == p[0] && p[3] == 255, "picture %d at %d,%d: %d, not %d", i, x, y, p[0], grey(want));
                }
    }
    // Damage must end a slice, not the program.
    for (size_t at = 40; at < stream.size(); ++at)
    {
        std::string broken = stream;
        broken[at] = char(broken[at] ^ 0x5A);
        port_mpeg2::Decoder decoder;
        const auto sink = [](port_mpeg2::Picture &&) {};
        decoder.feed(reinterpret_cast<const uint8_t *>(broken.data()), broken.size(), -1, sink);
        decoder.flush(sink);
    }
}

// Random programs through both VU1 interpreters: registers, flags, cycles, memory and packets must be the same.
static void vu1()
{
    PS2Memory memory;
    CHECK(memory.initialize());
    GS gs;
    std::string packets;
    GifArbiter arbiter([&](const uint8_t *data, uint32_t size) { packets.append(reinterpret_cast<const char *>(data), size); });
    memory.setGifArbiter(&arbiter);

    std::mt19937 random(1);
    const auto pick = [&](uint32_t count) { return uint32_t(random() % count); };
    const auto number = [&]() -> uint32_t {
        switch (pick(12))
        {
        case 0: return pick(2) << 31;                                 // zero
        case 1: return (pick(2) << 31) | pick(1u << 23);              // denormal
        case 2: return (pick(2) << 31) | 0x7F800000u | pick(1u << 23); // exponent 255
        case 3: return uint32_t(random());
        default: return (pick(2) << 31) | ((117u + pick(20)) << 23) | pick(1u << 23);
        }
    };
    const auto upper = [&]() -> uint32_t {
        const uint32_t fields = (pick(16) << 21) | (pick(32) << 16) | (pick(32) << 11);
        if (pick(4) == 0)
        {
            uint32_t index;
            do
                index = pick(0x30);
            while (index == 0x2B || index == 0x2E);
            return fields | (index >> 2 << 6) | 0x3Cu | (index & 3u);
        }
        uint32_t operation;
        do
            operation = pick(0x30);
        while (operation == 0x2E);
        return fields | (pick(32) << 6) | operation;
    };
    const auto lower = [&](bool branches, uint32_t left) -> uint32_t {
        const uint32_t dest = pick(16) << 21, it = pick(16) << 16, is = pick(16) << 11, ft = pick(32) << 16, fs = pick(32) << 11;
        const uint32_t offset = pick(8) ? pick(64) : 0x7C0u + pick(64);
        switch (pick(branches ? 14 : 13))
        {
        case 0: return dest | ft | is | offset;                       // LQ
        case 1: return 0x01u << 25 | dest | it | fs | offset;         // SQ
        case 2: return 0x04u << 25 | (8u >> pick(4)) << 21 | it | is | offset; // ILW
        case 3: return 0x05u << 25 | dest | it | is | offset;         // ISW
        case 4: return (0x08u + pick(2)) << 25 | it | is | pick(256); // IADDIU, ISUBIU
        case 5:
        {
            static constexpr uint32_t kFlags[] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x1A, 0x1B, 0x1C};
            const uint32_t operation = kFlags[pick(12)];
            if (operation < 0x14)
                return operation << 25 | pick(1u << 24);
            return operation << 25 | (operation < 0x18 ? pick(2) << 21 | it | pick(2048) : it | is);
        }
        case 6:
        case 7:
        {
            static constexpr uint32_t kInteger[] = {0x30, 0x31, 0x32, 0x34, 0x35};
            return 0x40u << 25 | it | is | pick(16) << 6 | kInteger[pick(5)];
        }
        case 13:
        {
            static constexpr uint32_t kBranch[] = {0x20, 0x21, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F};
            return kBranch[pick(8)] << 25 | it | is | (1u + pick(left));
        }
        default:
        {
            static constexpr uint32_t kOther[] = {0x30, 0x31, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F,
                                                  0x40, 0x41, 0x42, 0x43, 0x64, 0x68, 0x69, 0x6C, 0x70, 0x71, 0x72, 0x73, 0x7B};
            const uint32_t index = kOther[pick(27)];
            const bool one = index == 0x3E || index == 0x3F; // ILWR, ISWR
            return 0x40u << 25 | (one ? (8u >> pick(4)) << 21 : pick(16) << 21) | ft | fs | (index >> 2 << 6) | 0x3Cu | (index & 3u);
        }
        }
    };

    VU1Interpreter exact, fast;
    exact.setCycleExact(true);
    int compared = 0;
    for (int round = 0; round < 6000; ++round)
    {
        const uint32_t length = 8u + pick(56);
        bool delaySlot = false;
        for (uint32_t i = 0; i < length + 2u; ++i)
        {
            uint32_t high = upper(), low = 0;
            const bool last = i == length;
            if (!last && !delaySlot && pick(12) == 0)
                high |= 1u << 31, low = number(); // LOI
            else
                low = lower(i + 4 < length && !delaySlot, length - i - 2u);
            if (last)
                high |= 1u << 30;
            const uint32_t major = low >> 25;
            delaySlot = !(high >> 31) && major >= 0x20u && major < 0x30u;
            if (last)
                delaySlot = false;
            memory.write64(0x11008000u + i * 8u, uint64_t(high) << 32 | low);
        }
        std::vector<uint32_t> data(PS2_VU1_DATA_SIZE / 4);
        for (uint32_t &word : data)
            word = number();
        for (uint32_t at = 0; at < data.size(); at += 4)
            if (pick(16))
                data[at] = (data[at] & 0xFFFF0003u) | 1u << 15; // a short packet, should XGKICK start here
        VU1State start{};
        for (auto &vector : start.vf)
            for (float &lane : vector)
                lane = std::bit_cast<float>(number());
        start.vf[0][0] = start.vf[0][1] = start.vf[0][2] = 0.0f;
        start.vf[0][3] = 1.0f;
        for (int i = 1; i < 16; ++i)
            start.vi[i] = int32_t(pick(8) ? pick(1024) : pick(65536));
        for (float &lane : start.acc)
            lane = std::bit_cast<float>(number());
        start.q = std::bit_cast<float>(number());
        start.p = std::bit_cast<float>(number());
        start.i = std::bit_cast<float>(number());
        start.r = 0x3F800000u | pick(1u << 23);

        VU1State state[2];
        std::string sent[2], memories[2];
        for (int k = 0; k < 2; ++k)
        {
            VU1Interpreter &vu = k == 0 ? exact : fast;
            vu.reset();
            vu.state() = start;
            packets.clear();
            std::memcpy(memory.getVU1Data(), data.data(), PS2_VU1_DATA_SIZE);
            vu.execute(memory.getVU1Code(), PS2_VU1_CODE_SIZE, memory.getVU1Data(), PS2_VU1_DATA_SIZE, gs, &memory, 0, 5, 9, 65536);
            state[k] = vu.state();
            sent[k] = packets;
            memories[k].assign(reinterpret_cast<const char *>(memory.getVU1Data()), PS2_VU1_DATA_SIZE);
        }
        // XGKICK of something that is no packet stops the program, on a cycle that means nothing.
        if (state[0].pc != (length + 2u) * 8u)
            continue;
        ++compared;
        CHECK(sent[0] == sent[1], "round %d: %zu and %zu bytes sent", round, sent[0].size(), sent[1].size());
        CHECK(memories[0] == memories[1], "round %d: memory", round);
        const auto same = [&](const auto &a, const auto &b) { return std::memcmp(&a, &b, sizeof(a)) == 0; };
        CHECK(same(state[0].vf, state[1].vf) && same(state[0].acc, state[1].acc), "round %d: vectors", round);
        CHECK(same(state[0].vi, state[1].vi), "round %d: integers", round);
        CHECK(same(state[0].q, state[1].q) && same(state[0].p, state[1].p) && same(state[0].i, state[1].i) && state[0].r == state[1].r, "round %d: Q, P, I or R", round);
        CHECK(state[0].mac == state[1].mac && state[0].clip == state[1].clip && state[0].status == state[1].status, "round %d: flags", round);
        CHECK(state[0].cycles == state[1].cycles && state[0].pc == state[1].pc, "round %d: %llu and %llu cycles", round,
              (unsigned long long)state[0].cycles, (unsigned long long)state[1].cycles);
    }
    CHECK(compared > 3000, "only %d programs ran to their end", compared);
}

// UNPACK has a fast path for commands without a mask. A mask that hides nothing means the same and takes the general one.
static void unpack()
{
    PS2Memory memory;
    CHECK(memory.initialize());
    std::mt19937 random(1);
    const auto pick = [&](uint32_t count) { return uint32_t(random() % count); };
    for (int round = 0; round < 20000; ++round)
    {
        const uint32_t vn = pick(4), vl = pick(4), count = pick(8) ? 1u + pick(40) : pick(256);
        const uint32_t wl = 1u + pick(6), cl = pick(4) ? wl + pick(4) : 1u + pick(6);
        if (vl == 3u && vn != 3u)
            continue; // no such format
        const uint32_t bits = vl == 3u ? 16u : (vn + 1u) * (32u >> vl);
        const uint32_t vectors = count ? count : 256u;
        const uint32_t read = cl >= wl ? vectors : vectors / wl * cl + std::min(vectors % wl, cl);
        std::vector<uint32_t> before(PS2_VU1_DATA_SIZE / 4), source((read * bits / 8u + 3u) / 4u);
        for (uint32_t &word : before)
            word = uint32_t(random());
        for (uint32_t &word : source)
            word = uint32_t(random());
        const uint32_t target = pick(1024) | pick(2) << 14;
        std::string after[2];
        for (uint32_t mask = 0; mask < 2; ++mask)
        {
            std::memcpy(memory.getVU1Data(), before.data(), PS2_VU1_DATA_SIZE);
            // STCYCL, STMOD, STMASK, UNPACK
            std::vector<uint32_t> packet{0x01000000u | wl << 8 | cl, 0x05000000u, 0x20000000u, 0u,
                                         (0x60u | mask << 4 | vn << 2 | vl) << 24 | count << 16 | target};
            packet.insert(packet.end(), source.begin(), source.end());
            memory.processVIF1Data(reinterpret_cast<const uint8_t *>(packet.data()), uint32_t(packet.size() * 4));
            after[mask].assign(reinterpret_cast<const char *>(memory.getVU1Data()), PS2_VU1_DATA_SIZE);
        }
        CHECK(after[0] == after[1], "round %d: vn %u vl %u cl %u wl %u count %u", round, vn, vl, cl, wl, count);
        CHECK(std::memcmp(after[0].data(), before.data(), PS2_VU1_DATA_SIZE) != 0, "round %d: nothing written", round);
    }
}

// Random drawing over a few buffers that are also textures and palettes. The picture must not depend on
// PS2X_GS_THREADS: one thread draws every primitive at once with the plain code, more take every short cut there is.
// Nor may it depend on VIF1, packets and drawing having threads of their own. tests/run.py compares the hashes printed here.
static void raster(bool threaded)
{
    PS2Memory memory;
    CHECK(memory.initialize());
    std::mt19937 random(7);
    for (uint32_t i = 0; i < PS2_GS_VRAM_SIZE; i += 4)
    {
        const uint32_t word = uint32_t(random());
        std::memcpy(memory.getGSVRAM() + i, &word, 4);
    }
    GS gs;
    gs.init(memory.getGSVRAM(), PS2_GS_VRAM_SIZE, &memory.gs());
    GifArbiter arbiter([&](const uint8_t *data, uint32_t size) { gs.processGIFPacket(data, size); });
    memory.setGifArbiter(&arbiter);
    if (threaded)
    {
        auto backend = std::make_unique<GSCpuBackend>();
        backend->SetAsync(true);
        gs.setRasterBackend(std::move(backend));
        gs.setPacketThread(true);
        memory.startVif1Thread({[]() { return true; }, [&]() { return gs.statusWritten(); },
                                [&](const GSPresentationRequest &display) { gs.captureDisplay(display); },
                                [&](uint8_t address, uint64_t value) { gs.writeRegister(address, value); }, [&]() { gs.kick(); }});
        gs.setPacketSource({[&]() { memory.waitForVif1(); }, [&]() { return memory.vif1Behind(); },
                            [&](uint8_t address, uint64_t value) { return memory.deferGsRegister(address, value); }});
    }
    const auto pick = [&](uint32_t count) { return uint32_t(random() % count); };
    std::vector<uint64_t> packet;
    const auto put = [&](uint8_t address, uint64_t value) { packet.push_back(value), packet.push_back(address); };
    const auto direct = [&](std::vector<uint64_t> data) {
        data.insert(data.begin(), {0ull, (0x50000000ull | data.size() / 2) << 32}); // DIRECT
        memory.processVIF1Data(reinterpret_cast<const uint8_t *>(data.data()), uint32_t(data.size() * 8));
    };
    const auto send = [&]() {
        if (pick(4) == 0) // the last few by the EE itself, as sceGsSwapDBuff clears the screen
            for (size_t at = packet.size() - std::min<size_t>(packet.size(), 2u * (1u + pick(6))), end = packet.size(); at < end; at += 2)
                gs.writeRegister(uint8_t(packet[at + 1]), packet[at]);
        std::vector<uint64_t> whole{(packet.size() / 2) | 1ull << 15 | 1ull << 60, 0xEull};
        whole.insert(whole.end(), packet.begin(), packet.end());
        direct(std::move(whole));
        packet.clear();
    };
    static constexpr uint32_t kFrames[] = {0x00, 0x00, 0x00, 0x01, 0x02, 0x0A, 0x30, 0x31, 0x32, 0x3A};
    static constexpr uint32_t kDepths[] = {0x0, 0x1, 0x2, 0xA};
    static constexpr uint32_t kTextures[] = {0x00, 0x01, 0x02, 0x0A, 0x13, 0x13, 0x14, 0x14, 0x1B, 0x24, 0x2C, 0x30, 0x31, 0x32, 0x3A};
    for (int round = 0; round < 1500; ++round)
    {
        const uint32_t context = pick(2);
        if (pick(3) == 0) // a texture upload
        {
            static constexpr uint32_t kUploads[] = {0x00, 0x02, 0x13, 0x14, 0x1B, 0x24, 0x2C};
            const uint32_t format = kUploads[pick(7)], width = 16u << pick(3), height = 8u << pick(3);
            const uint32_t bits = format == 0x00 ? 32 : format == 0x02 ? 16 : format == 0x13 || format == 0x1B ? 8 : 4;
            put(0x50, uint64_t(pick(8) * 0x400 + pick(4) * 32) << 32 | uint64_t(1u + pick(8)) << 48 | uint64_t(format) << 56);
            put(0x51, uint64_t(pick(8) * 16) << 32 | uint64_t(pick(8) * 8) << 48);
            put(0x52, width | uint64_t(height) << 32);
            put(0x53, 0);
            send();
            const uint32_t words = (width * height * bits / 8 + 15) / 16;
            std::vector<uint64_t> image{words | 1ull << 15 | 2ull << 58, 0};
            for (uint32_t i = 0; i < words * 2; ++i)
                image.push_back(uint64_t(random()) << 32 | random());
            direct(std::move(image));
        }
        if (pick(4) == 0)
            put(0x3F, 0); // TEXFLUSH
        static constexpr uint32_t kMasks[] = {0, 0, 0, 0xFF000000u, 0x00FFFFFFu, 0x12345678u};
        put(0x4C + context, pick(6) * 0x20 | uint64_t(4u + pick(7)) << 16 | uint64_t(kFrames[pick(10)]) << 24 | uint64_t(kMasks[pick(6)]) << 32);
        put(0x4E + context, pick(6) * 0x20 | uint64_t(kDepths[pick(4)]) << 24 | uint64_t(pick(4) == 0) << 32);
        const uint32_t x0 = pick(64), y0 = pick(64);
        put(0x40 + context, x0 | uint64_t(x0 + 64 + pick(400)) << 16 | uint64_t(y0) << 32 | uint64_t(y0 + 64 + pick(300)) << 48);
        put(0x18 + context, uint64_t(pick(512)) | uint64_t(pick(512)) << 32);
        put(0x42 + context, pick(256) | uint64_t(pick(256)) << 32);
        put(0x47 + context, pick(3) ? 0x50000u & (pick(8) << 16) | 0x10000u | pick(4) << 17 : pick(1u << 19));
        put(0x14 + context, uint64_t(pick(2)) << 5 | uint64_t(pick(2)) << 6);
        put(0x08 + context, pick(16) | uint64_t(pick(256)) << 4 | uint64_t(pick(256)) << 14 | uint64_t(pick(256)) << 24 | uint64_t(pick(256)) << 34);
        put(0x4A + context, pick(4) == 0);
        put(0x3B, pick(256) | uint64_t(pick(2)) << 15 | uint64_t(pick(256)) << 32);
        put(0x49, pick(8) == 0);
        put(0x46, pick(4) != 0);
        put(0x45, pick(8) == 0);
        put(0x3D, pick(1u << 24));
        static constexpr uint32_t kPalettes[] = {0x0, 0x2, 0xA};
        put(0x06 + context, uint64_t(pick(8) * 0x400 + pick(4) * 32) | uint64_t(1u + pick(10)) << 14 | uint64_t(kTextures[pick(15)]) << 20 |
                                uint64_t(3u + pick(7)) << 26 | uint64_t(3u + pick(7)) << 30 | uint64_t(pick(2)) << 34 | uint64_t(pick(4)) << 35 |
                                uint64_t(pick(8) * 0x400 + pick(64)) << 37 | uint64_t(kPalettes[pick(3)]) << 51 | uint64_t(pick(8) == 0) << 55 |
                                uint64_t(pick(4) ? 0 : pick(16)) << 56 | uint64_t(pick(6)) << 61);
        const uint32_t type = pick(8) ? 3u + pick(4) : pick(3);
        const bool fixed = pick(2);
        put(0x00, type | uint64_t(pick(2)) << 3 | uint64_t(pick(4) != 0) << 4 | uint64_t(pick(4) == 0) << 5 | uint64_t(pick(2)) << 6 |
                      uint64_t(fixed) << 8 | uint64_t(context) << 9);
        const uint32_t extent = 16u << pick(6), baseX = pick(500), baseY = pick(400);
        const int vertices = 2 + int(pick(40));
        for (int i = 0; i < vertices; ++i)
        {
            put(0x01, uint64_t(random()) | uint64_t(std::bit_cast<uint32_t>(0.25f + float(pick(1000)) / 500.0f)) << 32);
            if (fixed)
                put(0x03, pick(1u << 13) | uint64_t(pick(1u << 13)) << 16);
            else
                put(0x02, std::bit_cast<uint32_t>(float(int(pick(4000)) - 1000) / 1000.0f) | uint64_t(std::bit_cast<uint32_t>(float(int(pick(4000)) - 1000) / 1000.0f)) << 32);
            const uint64_t x = (baseX + pick(extent)) * 16u + pick(16), y = (baseY + pick(extent)) * 16u + (pick(2) ? pick(16) : 0u);
            put(pick(12) ? 0x05 : 0x04, std::min<uint64_t>(x, 65535) | std::min<uint64_t>(y, 65535) << 16 | uint64_t(random() >> pick(17)) << 32);
        }
        send();
    }
    // The GS samples a copy of one memory page until TEXFLUSH or another page replaces it. Draw over pages just
    // sampled, with and without texture, and over RGB24 frames whose top byte is a texture; then sample them again.
    const auto sprite = [&](uint32_t frame, uint32_t format, int32_t texture, uint32_t textureFormat, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t u, uint32_t v) {
        put(0x4C, frame | 10ull << 16 | uint64_t(format) << 24);
        if (texture >= 0)
            put(0x06, uint64_t(texture) | 10ull << 14 | uint64_t(textureFormat) << 20 | 10ull << 26 | 9ull << 30 | 1ull << 34 | uint64_t(pick(2)) << 35 |
                          uint64_t(0x3400 + pick(4) * 64) << 37 | uint64_t(pick(3) == 0) << 61);
        put(0x00, 6u | uint64_t(texture >= 0) << 4 | uint64_t(pick(2)) << 6 | 1u << 8);
        put(0x01, uint64_t(random()) | 0x3F800000ull << 32);
        put(0x03, u * 16u | uint64_t(v * 16u) << 16);
        put(0x05, x * 16u | uint64_t(y * 16u) << 16 | uint64_t(random() >> 8) << 32);
        put(0x03, (u + w) * 16u | uint64_t((v + h) * 16u) << 16);
        put(0x05, (x + w) * 16u | uint64_t((y + h) * 16u) << 16 | uint64_t(random() >> 8) << 32);
    };
    for (int round = 0; round < 400; ++round)
    {
        put(0x1A, 1);
        put(0x18, 0);
        put(0x40, 639ull << 16 | 447ull << 48);
        put(0x42, 0x44);
        put(0x14, uint64_t(pick(3) == 0) << 5);
        put(0x08, 0);
        put(0x47, 0x30000);
        const bool depth = pick(2);
        put(0x4E, 160ull | 1ull << 24 | uint64_t(!depth) << 32);
        const uint32_t format = pick(2), run = 1u + pick(6);
        uint32_t u = 0, v = 0;
        for (uint32_t i = 0; i < run; ++i)
        {
            static constexpr uint32_t kTop[] = {0x1B, 0x24, 0x2C};
            const uint32_t w = 32u + pick(120), h = 32u + pick(60), x = pick(480), y = pick(340);
            u = pick(2) ? x : pick(480), v = pick(2) ? y : pick(340);
            if (format == 1)
                sprite(0, 1, int32_t(pick(3) * 320), kTop[pick(3)], x, y, w, h, u, v);
            else
                sprite(320, 0, 0, 0, x, y, w, h, u, v);
            u += w - 1, v += h - 1;
        }
        const uint32_t pageX = u & ~63u, pageY = v & ~31u; // where the last sprite stopped sampling
        if (pick(2))
            sprite(0, format, -1, 0, pageX + pick(32), pageY + pick(16), 1u + pick(40), 1u + pick(20), 0, 0);
        if (pick(5) == 0)
            put(0x3F, 0);
        for (uint32_t i = 0; i < 2; ++i)
            sprite(320, 0, 0, format, pick(9) * 64u, pick(13) * 32u, 64, 32, pageX, pageY);
        send();
    }
    uint32_t hash[4] = {1, 2, 3, 4};
    for (uint32_t block = 0; block < 0x4000; ++block) // whole local memory, by way of the public reader
        for (uint32_t y = 0; y < 8; ++y)
            for (uint32_t x = 0; x < 8; ++x)
                hash[x & 3] = (hash[x & 3] ^ gs.ReadVram(0, block, 1, x, y)) * 16777619u + (hash[(x + 1) & 3] >> 13);
    std::printf("vram %08x%08x%08x%08x\n", hash[0], hash[1], hash[2], hash[3]);
    memory.stopVif1Thread();
    gs.setPacketSource({});
    gs.setPacketThread(false);
}

static void audio()
{
    InitAudioDevice();
    std::string wav("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\xC0\x5D\0\0\x80\xBB\0\0\x02\0\x10\0data", 40);
    const uint32_t bytes = 2400 * 2; // 100 ms at 24 kHz
    wav.append(reinterpret_cast<const char *>(&bytes), 4);
    for (int i = 0; i < 2400; ++i)
        wav.append("\x00\x40", 2); // 0.5
    Wave wave = LoadWaveFromMemory(".wav", reinterpret_cast<const unsigned char *>(wav.data()), int(wav.size()));
    CHECK(wave.frameCount == 2400 && wave.sampleRate == 24000 && wave.channels == 1);
    Sound sound = LoadSoundFromWave(wave);
    UnloadWave(wave);
    SetSoundVolume(sound, 0.5f);
    PlaySound(sound);
    std::vector<float> out(1000 * 2);
    uint32_t audible = 0;
    for (int i = 0; i < 8; ++i)
    {
        port_audio_render(out.data(), 1000);
        for (int f = 0; f < 1000; ++f)
            audible += std::fabs(out[f * 2] - 0.25f) < 0.001f && out[f * 2] == out[f * 2 + 1];
    }
    CHECK(audible == 4800, "resampled length %u", audible);
    CHECK(!IsSoundPlaying(sound));
    UnloadSound(sound);

    AudioStream stream = LoadAudioStream(48000, 16, 2);
    CHECK(IsAudioStreamValid(stream) && !IsAudioStreamValid(LoadAudioStream(44100, 16, 2)));
    SetAudioStreamCallback(stream, [](void *buffer, unsigned frames)
                           { for (unsigned i = 0; i < frames * 2; ++i) static_cast<int16_t *>(buffer)[i] = -16384; });
    port_audio_render(out.data(), 1000);
    CHECK(out[0] == 0.0f);
    PlayAudioStream(stream);
    port_audio_render(out.data(), 1000);
    CHECK(out[0] == -0.5f && out[1999] == -0.5f);
    CloseAudioDevice();

    port_pad_set(PORT_BTN_CROSS | PORT_BTN_START, 2.0f, NAN, -0.5f, 0.0f);
    CHECK(IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN) && IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_RIGHT));
    CHECK(!IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_UP) && !IsGamepadAvailable(1));
    CHECK(GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X) == 1.0f && GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y) == 0.0f);
}

// `work` holds disc.iso and tree/, written by tests/run.py with an independent ISO writer.
static void disc(const fs::path &work)
{
    char error[256] = "";
    port_disc_info info{};
    CHECK(port_disc_inspect((work / "disc.iso").c_str(), &info, error, sizeof error), "%s", error);
    CHECK(std::string(info.elf_name) == "TEST_000.01" && std::string(info.serial) == "TEST-00001", "%s %s", info.elf_name, info.serial);
    CHECK(std::string(info.video_mode) == "PAL");
    const std::string elf = slurp(work / "tree/TEST_000.01");
    CHECK(info.elf_sha256 == port::sha256Hex(reinterpret_cast<const uint8_t *>(elf.data()), elf.size()));

    const fs::path out = work / "out";
    fs::remove_all(out);
    uint64_t last = 0;
    CHECK(port_disc_extract((work / "disc.iso").c_str(), out.c_str(), [](void *user, uint64_t done, uint64_t)
                            { *static_cast<uint64_t *>(user) = done; return true; }, &last, error, sizeof error), "%s", error);
    CHECK(last == info.total_bytes);
    uint32_t files = 0;
    for (const auto &item : fs::recursive_directory_iterator(work / "tree"))
        if (item.is_regular_file())
        {
            ++files;
            CHECK(slurp(item.path()) == slurp(out / fs::relative(item.path(), work / "tree")), "%s", item.path().c_str());
        }
    CHECK(files == info.file_count);
    port_disc_layout::File place;
    CHECK(port_disc_layout::find(out, out / "data/big.bin", place) && place.size == fs::file_size(out / "DATA/BIG.BIN"));
    CHECK(slurp(work / "disc.iso").compare(size_t(place.lba) * 2048, place.size, slurp(out / "DATA/BIG.BIN")) == 0);
    const uint32_t last_sector = place.lba + place.sectors() - 1;
    CHECK(port_disc_layout::at(out, last_sector, place) && place.path == "DATA/BIG.BIN" && !port_disc_layout::at(out, 1, place));
    CHECK(!port_disc_extract((work / "disc.iso").c_str(), out.c_str(), nullptr, nullptr, error, sizeof error));
    CHECK(fs::exists(out / "SYSTEM.CNF"), "an existing folder must survive a refused import");

    const fs::path cancelled = work / "cancelled";
    CHECK(!port_disc_extract((work / "disc.iso").c_str(), cancelled.c_str(), [](void *, uint64_t, uint64_t)
                             { return false; }, nullptr, error, sizeof error));
    CHECK(!fs::exists(cancelled));

    for (const char *bad : {"truncated.iso", "evil.iso", "noboot.iso", "garbage.iso"})
        CHECK(!port_disc_extract((work / bad).c_str(), cancelled.c_str(), nullptr, nullptr, error, sizeof error) && !fs::exists(cancelled), "%s", bad);

    // Damage every byte of the directory area in turn: errors are fine, crashes are not.
    const std::string image = slurp(work / "disc.iso");
    for (size_t i = 16 * 2048; i < std::min<size_t>(image.size(), 24 * 2048); i += 7)
    {
        std::string broken = image;
        broken[i] = char(~broken[i]);
        spit(work / "fuzz.iso", broken);
        port_disc_inspect((work / "fuzz.iso").c_str(), &info, error, sizeof error);
    }
}

static void card(const fs::path &work)
{
    fs::remove_all(work / "a");
    fs::remove_all(work / "b");
    std::string big;
    for (int i = 0; i < 300000; ++i) // longer than one FAT cluster covers
        big.push_back(char((i * 31) ^ (i >> 8)));
    spit(work / "a/BETEST-00001A/DATA", big);
    spit(work / "a/BETEST-00001A/icon.sys", std::string(964, 'i'));
    spit(work / "a/BETEST-00001A/EMPTY", "");
    spit(work / "a/BETEST-00001B/DATA", "second");
    spit(work / "a/.hidden/x", "ignored");

    char error[256] = "";
    uint32_t count = 0, skipped = 0;
    const fs::path image = work / "card.ps2";
    CHECK(port_card_export((work / "a").c_str(), image.c_str(), &count, error, sizeof error), "%s", error);
    CHECK(count == 2 && fs::file_size(image) == 8650752u);
    CHECK(port_card_import(image.c_str(), (work / "b").c_str(), false, &count, &skipped, error, sizeof error), "%s", error);
    CHECK(count == 2 && skipped == 0);
    CHECK(slurp(work / "b/BETEST-00001A/DATA") == big && slurp(work / "b/BETEST-00001B/DATA") == "second");
    CHECK(fs::exists(work / "b/BETEST-00001A/EMPTY") && !fs::exists(work / "b/.hidden"));

    spit(work / "b/BETEST-00001B/DATA", "newer");
    CHECK(port_card_import(image.c_str(), (work / "b").c_str(), false, &count, &skipped, error, sizeof error));
    CHECK(count == 0 && skipped == 2 && slurp(work / "b/BETEST-00001B/DATA") == "newer");
    CHECK(port_card_import(image.c_str(), (work / "b").c_str(), true, &count, &skipped, error, sizeof error));
    CHECK(slurp(work / "b/BETEST-00001B/DATA") == "second");

    spit(work / "short.ps2", slurp(image).substr(0, 100000));
    CHECK(!port_card_import((work / "short.ps2").c_str(), (work / "b").c_str(), true, &count, &skipped, error, sizeof error));
    CHECK(slurp(work / "b/BETEST-00001A/DATA") == big, "a refused import must not touch existing saves");

    spit(work / "huge/BETEST-00001A/DATA", std::string(8u * 1024u * 1024u, 'x'));
    CHECK(!port_card_export((work / "huge").c_str(), (work / "huge.ps2").c_str(), &count, error, sizeof error));
    CHECK(!fs::exists(work / "huge.ps2"));
}

static void sha()
{
    auto hash = [](const std::string &s) { return port::sha256Hex(reinterpret_cast<const uint8_t *>(s.data()), s.size()); };
    CHECK(hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

int main(int argc, char **argv)
{
    const std::string name = argc > 1 ? argv[1] : "";
    const fs::path work = argc > 2 ? argv[2] : ".";
    if (name == "session" && argc > 3)
        session(work, argv[3]);
    else if (name == "audio")
        audio();
    else if (name == "overlay")
        overlay();
    else if (name == "gif")
        gif();
    else if (name == "film")
        film();
    else if (name == "vu1")
        vu1();
    else if (name == "unpack")
        unpack();
    else if (name == "raster" || name == "raster-threads")
        raster(name != "raster");
    else if (name == "disc")
        disc(work);
    else if (name == "card")
        card(work);
    else if (name == "sha")
        sha();
    else
        return 2;
    std::printf("ok %s\n", name.c_str());
    std::fflush(stdout);
    std::_Exit(0);
}
