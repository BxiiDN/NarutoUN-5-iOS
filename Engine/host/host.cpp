#include "raylib.h"
#include "host_control.h"
#include "port_engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
    constexpr unsigned kOutputRate = 48000u;

    struct Frame
    {
        std::vector<uint8_t> rgba;
        uint32_t width = 0, height = 0;
        uint64_t serial = 0;
    };

    struct TextureStore { int width = 0, height = 0; std::vector<uint8_t> rgba; };

    struct Voice
    {
        std::vector<float> stereo;
        unsigned rate = kOutputRate;
        double position = 0.0;
        float pitch = 1.0f, volume = 1.0f;
        bool playing = false;
    };

    struct Stream { AudioCallback callback = nullptr; bool playing = false; };

    std::atomic<bool> g_windowReady{false}, g_closeRequested{false}, g_audioReady{false}, g_muted{false};
    std::atomic<uint32_t> g_presentRate{60};
    std::chrono::steady_clock::time_point g_nextPresent{};

    std::mutex g_frameMutex;
    Frame g_frame;
    // Textures are only touched by the thread that runs the runtime's main loop.
    std::map<unsigned, TextureStore> g_textures;
    unsigned g_nextTexture = 1;

    std::mutex g_audioMutex;
    std::map<unsigned, Voice> g_voices;
    std::map<unsigned, Stream> g_streams;
    unsigned g_nextAudioId = 1;

    std::atomic<uint32_t> g_buttons{0};
    std::atomic<float> g_axes[4]{};

    uint32_t buttonMask(int button)
    {
        switch (button)
        {
        case GAMEPAD_BUTTON_LEFT_FACE_UP: return PORT_BTN_UP;
        case GAMEPAD_BUTTON_LEFT_FACE_DOWN: return PORT_BTN_DOWN;
        case GAMEPAD_BUTTON_LEFT_FACE_LEFT: return PORT_BTN_LEFT;
        case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return PORT_BTN_RIGHT;
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: return PORT_BTN_CROSS;
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return PORT_BTN_CIRCLE;
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: return PORT_BTN_SQUARE;
        case GAMEPAD_BUTTON_RIGHT_FACE_UP: return PORT_BTN_TRIANGLE;
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1: return PORT_BTN_L1;
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return PORT_BTN_R1;
        case GAMEPAD_BUTTON_LEFT_TRIGGER_2: return PORT_BTN_L2;
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: return PORT_BTN_R2;
        case GAMEPAD_BUTTON_LEFT_THUMB: return PORT_BTN_L3;
        case GAMEPAD_BUTTON_RIGHT_THUMB: return PORT_BTN_R3;
        case GAMEPAD_BUTTON_MIDDLE_RIGHT: return PORT_BTN_START;
        case GAMEPAD_BUTTON_MIDDLE_LEFT: return PORT_BTN_SELECT;
        default: return 0u;
        }
    }

    uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
    uint16_t le16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

    AudioStream makeStream(unsigned id, unsigned rate, unsigned size, unsigned channels)
    {
        return AudioStream{id, rate, size, channels};
    }
}

// ---- Session control ---------------------------------------------------------------------

void port_host_begin_session()
{
    g_closeRequested = false;
    g_muted = false;
    std::lock_guard lock(g_frameMutex);
    g_frame.width = g_frame.height = 0; // the serial keeps counting so readers notice the new session
}
void port_host_request_close() { g_closeRequested = true; }
void port_host_set_muted(bool muted) { g_muted = muted; }

// ---- Window ------------------------------------------------------------------------------

void SetConfigFlags(unsigned int) {}
void InitWindow(int, int, const char *) { g_windowReady = true; g_nextPresent = {}; }
void CloseWindow() { g_windowReady = false; g_textures.clear(); }
bool IsWindowReady() { return g_windowReady; }
bool WindowShouldClose() { return g_closeRequested; }
void SetTargetFPS(int) {} // the app chooses the rate through port_video_set_present_rate
int GetScreenWidth() { return 640; }
int GetScreenHeight() { return 448; }
void BeginDrawing() {}
void ClearBackground(Color) {}

void EndDrawing()
{
    const auto period = std::chrono::nanoseconds(1000000000ll / std::max(1u, g_presentRate.load()));
    const auto now = std::chrono::steady_clock::now();
    if (g_nextPresent < now - period)
        g_nextPresent = now;
    g_nextPresent += period;
    std::this_thread::sleep_until(g_nextPresent);
}

// ---- Images and textures -----------------------------------------------------------------

Image GenImageColor(int width, int height, Color c)
{
    const size_t pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    auto *data = new uint8_t[pixels * 4u];
    for (size_t i = 0; i < pixels; ++i)
        std::memcpy(data + i * 4u, &c, 4u);
    return Image{data, width, height, 1, 7};
}
void UnloadImage(Image image) { delete[] static_cast<uint8_t *>(image.data); }

Texture2D LoadTextureFromImage(Image image)
{
    const unsigned id = g_nextTexture++;
    g_textures[id] = TextureStore{image.width, image.height, {}};
    const Texture2D texture{id, image.width, image.height, 1, 7};
    UpdateTexture(texture, image.data);
    return texture;
}
void UnloadTexture(Texture2D texture) { g_textures.erase(texture.id); }

void UpdateTexture(Texture2D texture, const void *pixels)
{
    auto it = g_textures.find(texture.id);
    if (it == g_textures.end() || !pixels)
        return;
    const auto *bytes = static_cast<const uint8_t *>(pixels);
    it->second.rgba.assign(bytes, bytes + static_cast<size_t>(texture.width) * static_cast<size_t>(texture.height) * 4u);
}

void DrawTexturePro(Texture2D texture, Rectangle source, Rectangle, Vector2, float, Color)
{
    auto it = g_textures.find(texture.id);
    if (it == g_textures.end())
        return;
    const TextureStore &store = it->second;
    const auto width = static_cast<uint32_t>(std::clamp(static_cast<int>(source.width), 1, store.width));
    const auto height = static_cast<uint32_t>(std::clamp(static_cast<int>(source.height), 1, store.height));

    std::lock_guard lock(g_frameMutex);
    g_frame.rgba.resize(static_cast<size_t>(width) * height * 4u);
    for (uint32_t y = 0; y < height; ++y)
    {
        uint8_t *row = g_frame.rgba.data() + static_cast<size_t>(y) * width * 4u;
        std::memcpy(row, store.rgba.data() + static_cast<size_t>(y) * static_cast<size_t>(store.width) * 4u, width * 4u);
        for (uint32_t x = 0; x < width; ++x)
            row[x * 4u + 3u] = 255u;
    }
    g_frame.width = width;
    g_frame.height = height;
    ++g_frame.serial;
}

bool port_video_copy(uint8_t *dst, size_t capacity, uint32_t *width, uint32_t *height, uint64_t *serial)
{
    if (!dst || !width || !height || !serial)
        return false;
    std::lock_guard lock(g_frameMutex);
    if (g_frame.width == 0u || g_frame.serial == *serial || g_frame.rgba.size() > capacity)
        return false;
    std::memcpy(dst, g_frame.rgba.data(), g_frame.rgba.size());
    *width = g_frame.width;
    *height = g_frame.height;
    *serial = g_frame.serial;
    return true;
}
void port_video_set_present_rate(uint32_t fps) { g_presentRate = std::clamp(fps, 15u, 120u); }

// ---- Input -------------------------------------------------------------------------------

// Touch, tilt and physical controllers are merged by the app into one virtual gamepad.
bool IsKeyDown(int) { return false; }
bool IsGamepadAvailable(int gamepad) { return gamepad == 0; }
bool IsGamepadButtonDown(int gamepad, int button) { return gamepad == 0 && (g_buttons.load() & buttonMask(button)) != 0u; }
float GetGamepadAxisMovement(int gamepad, int axis) { return gamepad == 0 && axis >= 0 && axis < 4 ? g_axes[axis].load() : 0.0f; }

void port_pad_set(uint32_t buttons, float lx, float ly, float rx, float ry)
{
    const float values[4] = {lx, ly, rx, ry};
    for (int i = 0; i < 4; ++i)
        g_axes[i] = values[i] == values[i] ? std::clamp(values[i], -1.0f, 1.0f) : 0.0f;
    g_buttons = buttons;
}

// ---- Audio -------------------------------------------------------------------------------

void InitAudioDevice() { g_audioReady = true; }
void CloseAudioDevice()
{
    g_audioReady = false;
    std::lock_guard lock(g_audioMutex);
    g_voices.clear();
    g_streams.clear();
}
bool IsAudioDeviceReady() { return g_audioReady; }

Wave LoadWaveFromMemory(const char *, const unsigned char *data, int size)
{
    Wave wave{};
    if (!data || size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0)
        return wave;
    const size_t total = static_cast<size_t>(size);
    size_t offset = 12;
    while (offset + 8 <= total)
    {
        const size_t length = std::min<size_t>(le32(data + offset + 4), total - offset - 8);
        const uint8_t *body = data + offset + 8;
        if (std::memcmp(data + offset, "fmt ", 4) == 0 && length >= 16)
        {
            wave.channels = le16(body + 2);
            wave.sampleRate = le32(body + 4);
            wave.sampleSize = le16(body + 14);
        }
        else if (std::memcmp(data + offset, "data", 4) == 0 && wave.sampleSize == 16 && (wave.channels == 1 || wave.channels == 2))
        {
            wave.frameCount = static_cast<unsigned>(length / (2u * wave.channels));
            const size_t bytes = static_cast<size_t>(wave.frameCount) * 2u * wave.channels;
            auto *copy = new uint8_t[bytes];
            std::memcpy(copy, body, bytes);
            wave.data = copy;
            return wave;
        }
        offset += 8 + length + (length & 1u);
    }
    return wave;
}
void UnloadWave(Wave wave) { delete[] static_cast<uint8_t *>(wave.data); }

Sound LoadSoundFromWave(Wave wave)
{
    Voice voice;
    voice.rate = std::max(1u, wave.sampleRate);
    voice.stereo.resize(static_cast<size_t>(wave.frameCount) * 2u);
    const auto *bytes = static_cast<const uint8_t *>(wave.data);
    for (size_t frame = 0; frame < wave.frameCount; ++frame)
        for (size_t channel = 0; channel < 2; ++channel)
        {
            const size_t index = frame * wave.channels + (wave.channels == 2 ? channel : 0u);
            voice.stereo[frame * 2u + channel] = static_cast<float>(static_cast<int16_t>(le16(bytes + index * 2u))) / 32768.0f;
        }
    std::lock_guard lock(g_audioMutex);
    const unsigned id = g_nextAudioId++;
    g_voices.emplace(id, std::move(voice));
    return Sound{makeStream(id, wave.sampleRate, 16, 2), wave.frameCount};
}

namespace
{
    template <typename Map, typename Fn>
    void withAudio(Map &map, unsigned id, Fn fn)
    {
        std::lock_guard lock(g_audioMutex);
        if (auto it = map.find(id); it != map.end())
            fn(it->second);
    }
}

void UnloadSound(Sound sound)
{
    std::lock_guard lock(g_audioMutex);
    g_voices.erase(sound.stream.id);
}
void PlaySound(Sound sound) { withAudio(g_voices, sound.stream.id, [](Voice &v) { v.position = 0.0; v.playing = true; }); }
void StopSound(Sound sound) { withAudio(g_voices, sound.stream.id, [](Voice &v) { v.playing = false; }); }
void SetSoundPitch(Sound sound, float pitch) { withAudio(g_voices, sound.stream.id, [=](Voice &v) { v.pitch = std::max(0.01f, pitch); }); }
void SetSoundVolume(Sound sound, float volume) { withAudio(g_voices, sound.stream.id, [=](Voice &v) { v.volume = std::clamp(volume, 0.0f, 1.0f); }); }
bool IsSoundPlaying(Sound sound)
{
    bool playing = false;
    withAudio(g_voices, sound.stream.id, [&](Voice &v) { playing = v.playing; });
    return playing;
}

AudioStream LoadAudioStream(unsigned int rate, unsigned int size, unsigned int channels)
{
    // The runtime only opens 48 kHz 16-bit stereo; anything else is reported as invalid.
    if (rate != kOutputRate || size != 16u || channels != 2u)
        return AudioStream{};
    std::lock_guard lock(g_audioMutex);
    const unsigned id = g_nextAudioId++;
    g_streams.emplace(id, Stream{});
    return makeStream(id, rate, size, channels);
}
bool IsAudioStreamValid(AudioStream stream) { return stream.id != 0u; }
void UnloadAudioStream(AudioStream stream)
{
    std::lock_guard lock(g_audioMutex);
    g_streams.erase(stream.id);
}
void PlayAudioStream(AudioStream stream) { withAudio(g_streams, stream.id, [](Stream &s) { s.playing = true; }); }
void StopAudioStream(AudioStream stream) { withAudio(g_streams, stream.id, [](Stream &s) { s.playing = false; }); }
void SetAudioStreamCallback(AudioStream stream, AudioCallback callback) { withAudio(g_streams, stream.id, [=](Stream &s) { s.callback = callback; }); }

void port_audio_render(float *out, uint32_t frames)
{
    std::fill(out, out + static_cast<size_t>(frames) * 2u, 0.0f);
    if (g_muted)
        return;
    std::unique_lock lock(g_audioMutex, std::try_to_lock);
    if (!lock.owns_lock())
        return; // a sound is being loaded; one silent buffer beats blocking the audio thread

    int16_t scratch[512 * 2];
    for (auto &[id, stream] : g_streams)
    {
        if (!stream.playing || !stream.callback)
            continue;
        for (uint32_t done = 0; done < frames;)
        {
            const uint32_t count = std::min<uint32_t>(512u, frames - done);
            stream.callback(scratch, count);
            for (uint32_t i = 0; i < count * 2u; ++i)
                out[done * 2u + i] += static_cast<float>(scratch[i]) / 32768.0f;
            done += count;
        }
    }
    for (auto &[id, voice] : g_voices)
    {
        if (!voice.playing)
            continue;
        const size_t length = voice.stereo.size() / 2u;
        const double step = static_cast<double>(voice.rate) / kOutputRate * voice.pitch;
        for (uint32_t i = 0; i < frames; ++i)
        {
            const auto base = static_cast<size_t>(voice.position);
            if (base >= length)
            {
                voice.playing = false;
                break;
            }
            const size_t next = std::min(base + 1u, length - 1u);
            const auto frac = static_cast<float>(voice.position - static_cast<double>(base));
            for (size_t c = 0; c < 2; ++c)
                out[i * 2u + c] += (voice.stereo[base * 2u + c] * (1.0f - frac) + voice.stereo[next * 2u + c] * frac) * voice.volume;
            voice.position += step;
        }
    }
    for (size_t i = 0; i < static_cast<size_t>(frames) * 2u; ++i)
        out[i] = std::clamp(out[i], -1.0f, 1.0f);
}
