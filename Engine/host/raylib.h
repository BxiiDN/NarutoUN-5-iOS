// The subset of the raylib 5.5 interface that PS2Recomp's runtime calls, implemented by host.cpp
// on top of plain buffers. Names and enum values follow raylib (zlib licence, Ramon Santamaria)
// so upstream sources compile unchanged; no raylib code is included.
#pragma once
#include <stdint.h>

typedef struct { float x, y; } Vector2;
typedef struct { float x, y, width, height; } Rectangle;
typedef struct { unsigned char r, g, b, a; } Color;
typedef struct { void *data; int width, height, mipmaps, format; } Image;
typedef struct { unsigned int id; int width, height, mipmaps, format; } Texture;
typedef Texture Texture2D;
typedef struct { unsigned int frameCount, sampleRate, sampleSize, channels; void *data; } Wave;
typedef struct { unsigned int id, sampleRate, sampleSize, channels; } AudioStream;
typedef struct { AudioStream stream; unsigned int frameCount; } Sound;
typedef void (*AudioCallback)(void *buffer, unsigned int frames);

#define PORT_COLOR(r, g, b, a) (Color{r, g, b, a})
#define WHITE PORT_COLOR(255, 255, 255, 255)
#define BLACK PORT_COLOR(0, 0, 0, 255)
#define BLANK PORT_COLOR(0, 0, 0, 0)
#define MAGENTA PORT_COLOR(255, 0, 255, 255)

enum { FLAG_WINDOW_RESIZABLE = 0x4 };

enum KeyboardKey {
    KEY_SPACE = 32, KEY_ONE = 49, KEY_THREE = 51,
    KEY_A = 65, KEY_C = 67, KEY_D = 68, KEY_E = 69, KEY_Q = 81, KEY_S = 83, KEY_V = 86, KEY_W = 87, KEY_X = 88, KEY_Z = 90,
    KEY_ESCAPE = 256, KEY_ENTER = 257, KEY_TAB = 258, KEY_RIGHT = 262, KEY_LEFT = 263, KEY_DOWN = 264, KEY_UP = 265,
    KEY_KP_0 = 320, KEY_KP_1 = 321, KEY_LEFT_SHIFT = 340, KEY_LEFT_CONTROL = 341, KEY_RIGHT_SHIFT = 344, KEY_RIGHT_CONTROL = 345,
};

enum GamepadButton {
    GAMEPAD_BUTTON_UNKNOWN = 0,
    GAMEPAD_BUTTON_LEFT_FACE_UP, GAMEPAD_BUTTON_LEFT_FACE_RIGHT, GAMEPAD_BUTTON_LEFT_FACE_DOWN, GAMEPAD_BUTTON_LEFT_FACE_LEFT,
    GAMEPAD_BUTTON_RIGHT_FACE_UP, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT, GAMEPAD_BUTTON_RIGHT_FACE_DOWN, GAMEPAD_BUTTON_RIGHT_FACE_LEFT,
    GAMEPAD_BUTTON_LEFT_TRIGGER_1, GAMEPAD_BUTTON_LEFT_TRIGGER_2, GAMEPAD_BUTTON_RIGHT_TRIGGER_1, GAMEPAD_BUTTON_RIGHT_TRIGGER_2,
    GAMEPAD_BUTTON_MIDDLE_LEFT, GAMEPAD_BUTTON_MIDDLE, GAMEPAD_BUTTON_MIDDLE_RIGHT,
    GAMEPAD_BUTTON_LEFT_THUMB, GAMEPAD_BUTTON_RIGHT_THUMB,
};

enum GamepadAxis { GAMEPAD_AXIS_LEFT_X = 0, GAMEPAD_AXIS_LEFT_Y, GAMEPAD_AXIS_RIGHT_X, GAMEPAD_AXIS_RIGHT_Y };

void SetConfigFlags(unsigned int flags);
void InitWindow(int width, int height, const char *title);
void CloseWindow(void);
bool IsWindowReady(void);
bool WindowShouldClose(void);
void SetTargetFPS(int fps);
int GetScreenWidth(void);
int GetScreenHeight(void);
void BeginDrawing(void);
void EndDrawing(void);
void ClearBackground(Color color);

Image GenImageColor(int width, int height, Color color);
void UnloadImage(Image image);
Texture2D LoadTextureFromImage(Image image);
void UnloadTexture(Texture2D texture);
void UpdateTexture(Texture2D texture, const void *pixels);
void DrawTexturePro(Texture2D texture, Rectangle source, Rectangle dest, Vector2 origin, float rotation, Color tint);

bool IsKeyDown(int key);
bool IsGamepadAvailable(int gamepad);
bool IsGamepadButtonDown(int gamepad, int button);
float GetGamepadAxisMovement(int gamepad, int axis);

void InitAudioDevice(void);
void CloseAudioDevice(void);
bool IsAudioDeviceReady(void);
Wave LoadWaveFromMemory(const char *fileType, const unsigned char *fileData, int dataSize);
void UnloadWave(Wave wave);
Sound LoadSoundFromWave(Wave wave);
void UnloadSound(Sound sound);
void PlaySound(Sound sound);
void StopSound(Sound sound);
bool IsSoundPlaying(Sound sound);
void SetSoundPitch(Sound sound, float pitch);
void SetSoundVolume(Sound sound, float volume);
AudioStream LoadAudioStream(unsigned int sampleRate, unsigned int sampleSize, unsigned int channels);
bool IsAudioStreamValid(AudioStream stream);
void UnloadAudioStream(AudioStream stream);
void PlayAudioStream(AudioStream stream);
void StopAudioStream(AudioStream stream);
void SetAudioStreamCallback(AudioStream stream, AudioCallback callback);
