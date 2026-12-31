#include "port_engine.h"
#include "host_control.h"
#include "port_hooks.h"
#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <unistd.h>

namespace
{
    std::atomic<port_state> g_state{PORT_STATE_IDLE};
    std::mutex g_errorMutex;
    std::string g_error;
    std::mutex g_runtimeMutex;
    PS2Runtime *g_runtime = nullptr; // guarded by g_runtimeMutex

    port_state fail(const std::string &message)
    {
        std::cerr << "[port] " << message << std::endl;
        {
            std::lock_guard lock(g_errorMutex);
            g_error = message;
        }
        g_state = PORT_STATE_FAILED;
        return PORT_STATE_FAILED;
    }
}

port_state port_engine_run(const port_boot_paths *paths)
{
    if (!port_engine_identity()->has_game)
        return fail("Build ini tidak memuat kode game hasil rekompilasi.");
    if (!paths || !paths->elf_path || !paths->disc_root || !paths->card_root)
        return fail("Path boot tidak lengkap.");

    port_state expected = g_state.load();
    do
    {
        if (expected == PORT_STATE_STARTING || expected == PORT_STATE_RUNNING)
            return expected;
    } while (!g_state.compare_exchange_weak(expected, PORT_STATE_STARTING));

    {
        std::lock_guard lock(g_errorMutex);
        g_error.clear();
    }
    port_hooks::setPaused(false);
    port_hooks::setVBlankPeriod(port_hooks::kNtscPeriodUs);
    port_host_begin_session();

    try
    {
        auto runtime = std::make_unique<PS2Runtime>();
        if (!runtime->initialize("port"))
            return fail("Runtime gagal diinisialisasi.");
        if (!runtime->loadELF(paths->elf_path))
            return fail("Program boot gagal dimuat.");

        PS2Runtime::IoPaths io = PS2Runtime::getIoPaths();
        io.hostRoot = paths->disc_root;
        io.cdRoot = paths->disc_root;
        io.mcRoot = paths->card_root;
        io.cdImage = paths->disc_image ? paths->disc_image : "";
        PS2Runtime::setIoPaths(io);

        {
            std::lock_guard lock(g_runtimeMutex);
            g_runtime = runtime.get();
        }
        g_state = PORT_STATE_RUNNING;
        runtime->run();
        {
            std::lock_guard lock(g_runtimeMutex);
            g_runtime = nullptr;
        }
    }
    catch (const std::exception &e)
    {
        std::lock_guard lock(g_runtimeMutex);
        g_runtime = nullptr;
        return fail(std::string("Runtime berhenti: ") + e.what());
    }
    g_state = PORT_STATE_FINISHED;
    return PORT_STATE_FINISHED;
}

void port_engine_request_stop()
{
    port_host_request_close();
    port_hooks::setPaused(false);
}

void port_engine_set_paused(bool paused)
{
    port_host_set_muted(paused);
    port_hooks::setPaused(paused);
}

bool port_engine_is_paused() { return port_hooks::isPaused(); }
port_state port_engine_state() { return g_state; }

const char *port_engine_last_error()
{
    thread_local std::string copy;
    std::lock_guard lock(g_errorMutex);
    copy = g_error;
    return copy.c_str();
}

uint64_t port_engine_vblank_count()
{
    std::lock_guard lock(g_runtimeMutex);
    return g_runtime ? g_runtime->memory().gs().vsyncTick.load() : 0u;
}

void port_engine_log_threads()
{
    std::lock_guard lock(g_runtimeMutex);
    if (!g_runtime)
        return;
    const uint8_t *ram = g_runtime->memory().getRDRAM();
    const auto word = [ram](uint32_t address)
    {
        uint32_t value = 0;
        if ((address & 0x1FFFFFFFu) <= PS2_RAM_SIZE - 4u)
            std::memcpy(&value, ram + (address & 0x1FFFFFFFu), 4);
        return value;
    };
    if (const char *path = std::getenv("PORT_RAM"))
        if (std::FILE *file = std::fopen(path, "wb"))
        {
            std::fwrite(ram, 1, PS2_RAM_SIZE, file);
            std::fwrite(g_runtime->memory().getScratchpad(), 1, PS2_SCRATCHPAD_SIZE, file);
            std::fclose(file);
        }
    const EeKernelSnapshot snapshot = g_runtime->eeScheduler().snapshot();
    for (const EeThreadSnapshot &thread : snapshot.threads)
    {
        std::fprintf(stderr, "[thread %d%s] pc=%x ra=%x sp=%x gp=%x entry=%x prio=%d status=%d wait=%d id=%d trace", thread.id,
                     thread.id == snapshot.runningThreadId ? "*" : "", thread.pc, thread.ra, thread.sp, thread.contextGp, thread.entry,
                     thread.currentPriority, int(thread.status), int(thread.waitReason), thread.waitId);
        // Saved return addresses: words on the stack that point just past a jal or jalr.
        for (uint32_t at = thread.sp & ~3u, found = 0; found < 14 && at < thread.sp + 0x1000u; at += 4)
        {
            const uint32_t value = word(at), call = word(value - 8u);
            if (value >= 0x100008u && value < PS2_RAM_SIZE && (value & 3u) == 0u && (call >> 26 == 3u || (call >> 26 == 0u && (call & 0x3Fu) == 9u)))
                std::fprintf(stderr, " %x", value), ++found;
        }
        std::fputc('\n', stderr);
    }
    for (const EeSemaphoreSnapshot &semaphore : snapshot.semaphores)
        if (semaphore.waiters)
            std::fprintf(stderr, "[sema %d] count=%d waiters=%u\n", semaphore.id, semaphore.count, semaphore.waiters);
    std::fflush(stderr);
}

uint32_t port_engine_vblank_period_us() { return port_hooks::vblankPeriodUs(); }

bool port_engine_redirect_logs(const char *path)
{
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0)
        return false;
    std::fflush(stdout);
    std::fflush(stderr);
    const bool ok = ::dup2(fd, STDOUT_FILENO) >= 0 && ::dup2(fd, STDERR_FILENO) >= 0;
    ::close(fd);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    return ok;
}
