// C API between the Swift app and the engine. Everything here is plain C so it can be
// imported through a bridging header and exercised by the Linux tests.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#pragma GCC visibility push(default) // the rest of the engine is hidden inside its framework

// ---- Build identity -------------------------------------------------------------------------

// Describes the boot program this binary was recompiled from. `has_game` is false in the public
// "shell" build, which contains no game code.
typedef struct {
    bool has_game;
    const char *title;       // display title chosen at build time
    const char *serial;      // e.g. "SLES-12345"
    const char *elf_name;    // e.g. "SLES_123.45"
    const char *elf_sha256;  // lowercase hex
    uint32_t function_count;
} port_identity;

const port_identity *port_engine_identity(void);

// ---- Session --------------------------------------------------------------------------------

typedef enum {
    PORT_STATE_IDLE = 0,
    PORT_STATE_STARTING = 1,
    PORT_STATE_RUNNING = 2,
    PORT_STATE_FINISHED = 3,  // the game thread returned or stop was requested
    PORT_STATE_FAILED = 4,    // see port_engine_last_error
} port_state;

typedef struct {
    const char *elf_path;   // boot program inside the extracted disc folder
    const char *disc_root;  // extracted disc folder
    const char *card_root;  // memory card folder ("mc0")
    const char *disc_image; // optional 2048-byte-sector image for titles that read raw LBNs; may be NULL
} port_boot_paths;

// Blocks the calling thread until the session ends. Call from a dedicated thread.
port_state port_engine_run(const port_boot_paths *paths);
void port_engine_request_stop(void);
void port_engine_set_paused(bool paused);
bool port_engine_is_paused(void);
port_state port_engine_state(void);
const char *port_engine_last_error(void);
uint64_t port_engine_vblank_count(void);
uint32_t port_engine_vblank_period_us(void);
// Writes what every guest thread is doing, with a rough call trace, to stderr. For finding hangs.
void port_engine_log_threads(void);

// Appends stdout and stderr to `path` for the lifetime of the process.
bool port_engine_redirect_logs(const char *path);

// ---- Video ---------------------------------------------------------------------------------

// Copies the newest frame as tightly packed RGBA8 when its serial differs from *serial.
bool port_video_copy(uint8_t *dst, size_t capacity, uint32_t *width, uint32_t *height, uint64_t *serial);
void port_video_set_present_rate(uint32_t fps);

// ---- Audio ---------------------------------------------------------------------------------

// Fills interleaved 48 kHz stereo float. Real-time safe apart from one short uncontended lock.
void port_audio_render(float *interleaved, uint32_t frames);

// ---- Input ---------------------------------------------------------------------------------

enum {
    PORT_BTN_UP = 1u << 0, PORT_BTN_DOWN = 1u << 1, PORT_BTN_LEFT = 1u << 2, PORT_BTN_RIGHT = 1u << 3,
    PORT_BTN_CROSS = 1u << 4, PORT_BTN_CIRCLE = 1u << 5, PORT_BTN_SQUARE = 1u << 6, PORT_BTN_TRIANGLE = 1u << 7,
    PORT_BTN_L1 = 1u << 8, PORT_BTN_R1 = 1u << 9, PORT_BTN_L2 = 1u << 10, PORT_BTN_R2 = 1u << 11,
    PORT_BTN_L3 = 1u << 12, PORT_BTN_R3 = 1u << 13, PORT_BTN_START = 1u << 14, PORT_BTN_SELECT = 1u << 15,
};
void port_pad_set(uint32_t buttons, float lx, float ly, float rx, float ry);

// ---- Disc import ---------------------------------------------------------------------------

typedef struct {
    char elf_name[64];
    char serial[32];
    char video_mode[8];
    char elf_sha256[65];
    uint64_t total_bytes;
    uint32_t file_count;
} port_disc_info;

// Return false to cancel.
typedef bool (*port_progress_fn)(void *user, uint64_t done, uint64_t total);

bool port_disc_inspect(const char *image_path, port_disc_info *out, char *error, size_t error_size);
// `dest_dir` must not exist; it is created and removed again on failure or cancellation.
bool port_disc_extract(const char *image_path, const char *dest_dir, port_progress_fn progress, void *user,
                       char *error, size_t error_size);

// ---- Memory card images (.ps2, with or without ECC) ----------------------------------------

// Adds the saves of an image to a folder card. Existing save folders are kept unless `replace`.
bool port_card_import(const char *image_path, const char *card_dir, bool replace, uint32_t *imported,
                      uint32_t *skipped, char *error, size_t error_size);
// Writes an 8 MB formatted image (528-byte pages, with ECC) holding every save folder.
bool port_card_export(const char *card_dir, const char *image_path, uint32_t *exported, char *error,
                      size_t error_size);

#pragma GCC visibility pop
#ifdef __cplusplus
}
#endif
