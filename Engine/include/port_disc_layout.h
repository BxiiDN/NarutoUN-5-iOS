// Where each file sat on the disc. Games hand sector numbers from the main CPU to their sound driver on
// the I/O processor, so both must agree on them even when only the extracted files are left.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace port_disc_layout
{
    inline constexpr const char *kFileName = ".port-layout"; // one "lba size path" line per file

    struct File
    {
        uint32_t lba = 0;
        uint32_t size = 0;
        std::string path; // relative to the disc folder, '/' separated

        uint32_t sectors() const { return std::max<uint32_t>(1u, static_cast<uint32_t>((uint64_t(size) + 2047u) / 2048u)); }
    };

    // Files of the disc extracted to `root`, ordered by sector. Empty when there is no layout file.
    inline std::vector<File> files(const std::filesystem::path &root)
    {
        static std::mutex mutex;
        static std::filesystem::path cachedRoot;
        static std::vector<File> cached;
        std::lock_guard lock(mutex);
        if (cachedRoot != root || cached.empty())
        {
            cachedRoot = root;
            cached.clear();
            std::ifstream in(root / kFileName);
            for (File file; in >> file.lba >> file.size && std::getline(in >> std::ws, file.path);)
                cached.push_back(file);
            std::sort(cached.begin(), cached.end(), [](const File &a, const File &b) { return a.lba < b.lba; });
        }
        return cached;
    }

    inline bool find(const std::filesystem::path &root, const std::filesystem::path &file, File &out)
    {
        const std::string wanted = file.lexically_relative(root).generic_string();
        for (const File &candidate : files(root))
            if (std::equal(candidate.path.begin(), candidate.path.end(), wanted.begin(), wanted.end(), [](unsigned char a, unsigned char b)
                           { return std::toupper(a) == std::toupper(b); }))
                return out = candidate, true;
        return false;
    }

    inline bool at(const std::filesystem::path &root, uint32_t lba, File &out)
    {
        for (const File &candidate : files(root))
            if (candidate.size != 0u && lba >= candidate.lba && lba - candidate.lba < candidate.sectors())
                return out = candidate, true;
        return false;
    }
}
