// Boots the game this engine was built with on a PC and saves what it draws. For private use with your own
// disc; tests/run.py does not need it.
//
//   port_play extract disc.iso FOLDER
//   port_play run FOLDER disc.iso OUTPUT SECONDS [TIME:BUTTONS[:HOLD] ...]
//
// PORT_THREADS=5 in the environment also logs every game thread each 5 seconds; PORT_RAM=FILE
// adds a copy of the game's memory (which holds game data: keep it private).
// Saves OUTPUT/NNN.ppm once a second. "12:start" presses Start for 0.15 s at 12 seconds. Seconds are the
// game's own, counted in vertical blanks, so a slow or busy PC gives the same run.
#include "port_engine.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

struct Press
{
    double from, until;
    uint32_t buttons;
};

static uint32_t parseButtons(const std::string &names)
{
    static const std::map<std::string, uint32_t> known{
        {"up", PORT_BTN_UP}, {"down", PORT_BTN_DOWN}, {"left", PORT_BTN_LEFT}, {"right", PORT_BTN_RIGHT},
        {"cross", PORT_BTN_CROSS}, {"circle", PORT_BTN_CIRCLE}, {"square", PORT_BTN_SQUARE}, {"triangle", PORT_BTN_TRIANGLE},
        {"l1", PORT_BTN_L1}, {"r1", PORT_BTN_R1}, {"l2", PORT_BTN_L2}, {"r2", PORT_BTN_R2},
        {"start", PORT_BTN_START}, {"select", PORT_BTN_SELECT}};
    uint32_t result = 0;
    for (size_t at = 0; at <= names.size();)
    {
        const size_t end = std::min(names.find('+', at), names.size());
        const auto it = known.find(names.substr(at, end - at));
        if (it == known.end())
        {
            std::fprintf(stderr, "Tombol tidak dikenal: %s\n", names.c_str());
            std::exit(2);
        }
        result |= it->second;
        at = end + 1;
    }
    return result;
}

int main(int argc, char **argv)
{
    char error[256] = "";
    if (argc == 4 && !std::strcmp(argv[1], "extract"))
    {
        if (port_disc_extract(argv[2], argv[3], nullptr, nullptr, error, sizeof error))
            return 0;
        std::fprintf(stderr, "%s\n", error);
        return 1;
    }
    if (argc < 6 || std::strcmp(argv[1], "run"))
    {
        std::fprintf(stderr, "port_play extract ISO FOLDER | run FOLDER ISO OUTPUT SECONDS [TIME:BUTTONS[:HOLD] ...]\n");
        return 2;
    }

    const fs::path root = argv[2], out = argv[4];
    const double limit = std::atof(argv[5]);
    std::vector<Press> presses;
    for (int i = 6; i < argc; ++i)
    {
        const std::string text = argv[i];
        const size_t first = text.find(':'), second = text.find(':', first + 1);
        if (first == std::string::npos)
            return 2;
        const double at = std::atof(text.c_str());
        const double hold = second == std::string::npos ? 0.15 : std::atof(text.c_str() + second + 1);
        presses.push_back({at, at + hold, parseButtons(text.substr(first + 1, second == std::string::npos ? second : second - first - 1))});
    }

    fs::create_directories(out / "mc0");
    const std::string elf = (root / port_engine_identity()->elf_name).string(), card = (out / "mc0").string();
    const port_boot_paths paths{elf.c_str(), root.c_str(), card.c_str(), argv[3]};
    std::thread runner([&] { port_engine_run(&paths); });

    std::vector<uint8_t> frame(1024 * 1024 * 4);
    std::vector<float> sound(480 * 2);
    uint32_t width = 0, height = 0;
    uint64_t serial = 0, frames = 0, loud = 0;
    int saved = -1;
    const auto start = std::chrono::steady_clock::now();
    for (int tick = 0;; ++tick)
    {
        std::this_thread::sleep_until(start + std::chrono::milliseconds(10) * tick);
        const double now = port_engine_vblank_count() * (port_engine_vblank_period_us() / 1e6);
        const port_state state = port_engine_state();
        if (now >= limit || tick / 100.0 >= limit * 4 + 20 || state == PORT_STATE_FAILED || state == PORT_STATE_FINISHED)
            break;
        uint32_t buttons = 0;
        for (const Press &press : presses)
            if (now >= press.from && now < press.until)
                buttons |= press.buttons;
        port_pad_set(buttons, 0, 0, 0, 0);
        port_audio_render(sound.data(), 480);
        loud += std::any_of(sound.begin(), sound.end(), [](float s) { return s > 0.001f || s < -0.001f; });
        frames += port_video_copy(frame.data(), frame.size(), &width, &height, &serial);
        if (int(now) == saved || !width)
            continue;
        saved = int(now);
        char name[32];
        std::snprintf(name, sizeof name, "%03d.ppm", saved);
        if (FILE *file = std::fopen((out / name).c_str(), "wb"))
        {
            std::fprintf(file, "P6 %u %u 255\n", width, height);
            for (size_t i = 0; i < size_t(width) * height; ++i)
                std::fwrite(&frame[i * 4], 1, 3, file);
            std::fclose(file);
        }
        if (std::getenv("PORT_THREADS") && saved % std::max(1, std::atoi(std::getenv("PORT_THREADS"))) == 0)
            port_engine_log_threads();
        std::printf("[play] %3d s: after %.1f s, frame %llu, audio %.1f s\n", saved, tick / 100.0, (unsigned long long)frames, loud / 100.0);
        std::fflush(stdout);
    }
    std::printf("[play] state %d %s\n", int(port_engine_state()), port_engine_last_error());
    std::fflush(stdout);
    port_engine_request_stop();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::_Exit(0); // a hung game thread must not keep the tool alive
}
