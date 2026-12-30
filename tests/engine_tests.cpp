// Host-side engine tests. Usage: port_tests <session|audio|disc|card|sha> [work dir] [fixture ELF]
#include "port_engine.h"
#include "raylib.h"
#include "../Engine/src/sha256.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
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
