// Overlays: programs a game loads over each other at one address, each with its own function table.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

struct R5900Context;
class PS2Runtime;

namespace port_overlays
{
    using Function = void (*)(uint8_t *, R5900Context *, PS2Runtime *);

    struct Entry
    {
        uint32_t slot;
        Function function;
    };

    struct Overlay
    {
        uint32_t header; // guest address of the 64 byte MWo3 header, where the file is loaded
        uint32_t id;     // second word of that header
        uint32_t base;   // guest address of table[0]
        uint32_t slots;
        Function *table;
    };

    inline constexpr size_t kMaxOverlays = 16;
    inline Overlay g_overlays[kMaxOverlays];
    inline size_t g_count = 0;

    // Called once per overlay by the static initializer of the boot program's function table.
    inline bool add(const Overlay &overlay, const Entry *entries, size_t count)
    {
        if (g_count == kMaxOverlays)
            return false;
        for (size_t i = 0; i < count; ++i)
            overlay.table[entries[i].slot] = entries[i].function;
        g_overlays[g_count++] = overlay;
        return true;
    }

    // Slot of the overlay that is in guest memory right now, or null. The header is what the game itself
    // loaded, so this stays right however and whenever it swaps them.
    inline Function *slot(const uint8_t *rdram, uint32_t address)
    {
        for (size_t i = 0; i < g_count; ++i)
        {
            const Overlay &overlay = g_overlays[i];
            const uint32_t index = (address - overlay.base) >> 2;
            if (address < overlay.base || index >= overlay.slots || (address & 3u) != 0u || !rdram)
                continue;
            uint32_t loaded[2];
            std::memcpy(loaded, rdram + overlay.header, sizeof(loaded));
            if (loaded[0] == 0x336F574Du && loaded[1] == overlay.id) // "MWo3"
                return &overlay.table[index];
        }
        return nullptr;
    }
}
