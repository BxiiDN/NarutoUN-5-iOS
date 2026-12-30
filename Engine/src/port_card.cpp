// PS2 memory card images to and from the runtime's folder card (one folder per save).
// The on-card layout: superblock, two-level FAT, 1 KB clusters, 512-byte directory entries.
#include "port_engine.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr char kMagic[] = "Sony PS2 Memory Card Format ";
    constexpr uint32_t kAllocated = 0x80000000u, kEnd = 0x7FFFFFFFu;
    constexpr uint16_t kFile = 0x0010, kDir = 0x0020, kExists = 0x8000;
    constexpr size_t kEntry = 512u;

    uint16_t rd16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
    uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
    void wr16(uint8_t *p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
    void wr32(uint8_t *p, uint32_t v) { wr16(p, uint16_t(v)); wr16(p + 2, uint16_t(v >> 16)); }

    std::vector<uint8_t> readFile(const fs::path &path, uint64_t limit)
    {
        std::error_code ec;
        const uint64_t size = fs::file_size(path, ec);
        if (ec || size > limit)
            throw std::runtime_error("File tidak bisa dibaca atau terlalu besar: " + path.filename().string());
        std::ifstream in(path, std::ios::binary);
        std::vector<uint8_t> data(size);
        if (!in || (size && !in.read(reinterpret_cast<char *>(data.data()), std::streamsize(size))))
            throw std::runtime_error("File gagal dibaca: " + path.filename().string());
        return data;
    }

    bool safeName(const std::string &name)
    {
        return !name.empty() && name.size() <= 31 && name != "." && name != ".." &&
               std::none_of(name.begin(), name.end(), [](unsigned char c)
                            { return c < 0x20 || c == '/' || c == '\\' || c == ':' || c == 0x7F; });
    }

    // ---- Reading -------------------------------------------------------------------------

    struct Item { std::string name; bool directory; uint32_t length, cluster; };

    class CardReader
    {
    public:
        explicit CardReader(const fs::path &path) : m_data(readFile(path, 70u * 1024u * 1024u))
        {
            if (m_data.size() < kEntry || std::memcmp(m_data.data(), kMagic, 28) != 0)
                throw std::runtime_error("Bukan image memory card PS2 yang sudah diformat.");
            m_page = rd16(&m_data[0x28]);
            m_perCluster = rd16(&m_data[0x2A]);
            m_clusters = rd32(&m_data[0x30]);
            m_offset = rd32(&m_data[0x34]);
            m_end = rd32(&m_data[0x38]);
            m_root = rd32(&m_data[0x3C]);
            if (m_page != 512u || m_perCluster != 2u || m_clusters < 16u || m_clusters > (1u << 17) ||
                uint64_t(m_offset) + m_end > m_clusters)
                throw std::runtime_error("Geometri memory card tidak didukung.");
            const uint64_t pages = uint64_t(m_clusters) * m_perCluster;
            if (m_data.size() == pages * (m_page + 16u))
                m_raw = m_page + 16u;
            else if (m_data.size() == pages * m_page)
                m_raw = m_page;
            else
                throw std::runtime_error("Ukuran memory card tidak cocok (terpotong?).");
        }

        std::vector<Item> list(uint32_t cluster, uint32_t count) const
        {
            if (count < 2u || count > 4096u)
                throw std::runtime_error("Folder memory card rusak.");
            const std::vector<uint8_t> raw = chain(cluster, uint64_t(count) * kEntry);
            std::vector<Item> items;
            for (uint32_t i = 2; i < count; ++i)
            {
                const uint8_t *e = &raw[i * kEntry];
                const uint16_t mode = rd16(e);
                if (!(mode & kExists) || !(mode & (kFile | kDir)))
                    continue;
                const char *text = reinterpret_cast<const char *>(e + 0x40);
                items.push_back({std::string(text, strnlen(text, 32)), (mode & kDir) != 0, rd32(e + 4), rd32(e + 0x10)});
            }
            return items;
        }

        std::vector<Item> root() const { return list(m_root, rd32(&chain(m_root, kEntry)[4])); }

        std::vector<uint8_t> chain(uint32_t cluster, uint64_t length) const
        {
            std::vector<uint8_t> out;
            if (length > uint64_t(m_end) * 1024u)
                throw std::runtime_error("Panjang file memory card tidak valid.");
            while (out.size() < length)
            {
                if (cluster >= m_end)
                    throw std::runtime_error("Rantai cluster memory card rusak.");
                append(out, m_offset + cluster);
                if (out.size() >= length)
                    break;
                const uint32_t next = fat(cluster);
                if (!(next & kAllocated) || (next & kEnd) == kEnd)
                    throw std::runtime_error("Rantai cluster memory card terputus.");
                cluster = next & kEnd; // loops end because `length` is bounded
            }
            out.resize(length);
            return out;
        }

    private:
        void append(std::vector<uint8_t> &out, uint32_t cluster) const
        {
            if (cluster >= m_clusters)
                throw std::runtime_error("Cluster memory card di luar batas.");
            for (uint32_t p = 0; p < m_perCluster; ++p)
            {
                const uint8_t *page = &m_data[(uint64_t(cluster) * m_perCluster + p) * m_raw];
                out.insert(out.end(), page, page + m_page);
            }
        }
        uint32_t word(uint32_t cluster, uint32_t index) const
        {
            std::vector<uint8_t> raw;
            append(raw, cluster);
            return rd32(&raw[index * 4u]);
        }
        uint32_t fat(uint32_t n) const
        {
            const uint32_t fatIndex = n / 256u;
            if (fatIndex / 256u >= 32u)
                throw std::runtime_error("FAT memory card di luar batas.");
            const uint32_t indirect = rd32(&m_data[0x50 + fatIndex / 256u * 4u]);
            return word(word(indirect, fatIndex % 256u), n % 256u);
        }

        std::vector<uint8_t> m_data;
        uint32_t m_page = 0, m_perCluster = 0, m_clusters = 0, m_offset = 0, m_end = 0, m_root = 0, m_raw = 0;
    };

    // ---- Writing -------------------------------------------------------------------------

    void eccBytes(const uint8_t *data, uint8_t *out)
    {
        static constexpr uint8_t masks[7] = {0x55, 0x33, 0x0F, 0x00, 0xAA, 0xCC, 0xF0};
        uint8_t column = 0x77, line0 = 0x7F, line1 = 0x7F;
        for (unsigned i = 0; i < 128u; ++i)
        {
            for (unsigned bit = 0; bit < 7u; ++bit)
                column ^= uint8_t((std::popcount(unsigned(data[i] & masks[bit])) & 1) << bit);
            if (std::popcount(unsigned(data[i])) & 1)
            {
                line0 ^= uint8_t(~i);
                line1 ^= uint8_t(i);
            }
        }
        out[0] = column;
        out[1] = line0 & 0x7F;
        out[2] = line1;
    }

    class CardWriter
    {
    public:
        CardWriter() : m_data(size_t(kClusters) * 1024u, 0xFF), m_fat(kFatEntries, kEnd)
        {
            const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()) + 9 * 3600;
            std::tm tm{};
            gmtime_r(&now, &tm); // card clocks run on Japan time
            const uint8_t stamp[8] = {0, uint8_t(tm.tm_sec), uint8_t(tm.tm_min), uint8_t(tm.tm_hour), uint8_t(tm.tm_mday),
                                      uint8_t(tm.tm_mon + 1), uint8_t(tm.tm_year + 1900), uint8_t((tm.tm_year + 1900) >> 8)};
            std::memcpy(m_stamp, stamp, 8);
        }

        void save(const fs::path &cardDir, const std::vector<fs::path> &saves)
        {
            // The root directory must start at cluster 0, so its chain is reserved first.
            std::vector<uint8_t> root((saves.size() + 2u) * kEntry, 0);
            const uint32_t rootCluster = reserve(root.size());
            entry(&root[0], kDirMode, uint32_t(saves.size() + 2u), 0u, 0u, ".");
            entry(&root[kEntry], 0xA426, 0u, 0u, 0u, "..");
            for (size_t i = 0; i < saves.size(); ++i)
            {
                std::vector<fs::path> files;
                for (const auto &item : fs::directory_iterator(cardDir / saves[i]))
                {
                    const std::string name = item.path().filename().string();
                    if (name.front() == '.')
                        continue;
                    if (!item.is_regular_file() || !safeName(name))
                        throw std::runtime_error("Isi save tidak bisa ditulis ke .ps2: " + saves[i].string() + "/" + name);
                    files.push_back(item.path());
                }
                std::sort(files.begin(), files.end());
                std::vector<uint8_t> dir((files.size() + 2u) * kEntry, 0);
                const uint32_t dirCluster = reserve(dir.size());
                entry(&dir[0], kDirMode, 0u, 0u, uint32_t(i + 2u), ".");
                entry(&dir[kEntry], kDirMode, 0u, 0u, 0u, "..");
                for (size_t f = 0; f < files.size(); ++f)
                {
                    const std::vector<uint8_t> bytes = readFile(files[f], 8u * 1024u * 1024u);
                    const uint32_t cluster = bytes.empty() ? 0xFFFFFFFFu : reserve(bytes.size());
                    put(cluster, bytes);
                    entry(&dir[(f + 2u) * kEntry], 0x8497, uint32_t(bytes.size()), cluster, 0u, files[f].filename().string());
                }
                put(dirCluster, dir);
                entry(&root[(i + 2u) * kEntry], kDirMode, uint32_t(files.size() + 2u), dirCluster, 0u, saves[i].string());
            }
            put(rootCluster, root);
        }

        void write(const fs::path &path)
        {
            uint8_t *sb = m_data.data();
            std::memset(sb, 0, kEntry);
            std::memcpy(sb, kMagic, 28);
            std::memcpy(sb + 0x1C, "1.2.0.0", 7);
            wr16(sb + 0x28, 512);
            wr16(sb + 0x2A, 2);
            wr16(sb + 0x2C, 16);
            wr16(sb + 0x2E, 0xFF00);
            wr32(sb + 0x30, kClusters);
            wr32(sb + 0x34, kAllocOffset);
            wr32(sb + 0x38, kAllocEnd);
            wr32(sb + 0x3C, 0);
            wr32(sb + 0x40, 1023);
            wr32(sb + 0x44, 1022);
            wr32(sb + 0x50, kIndirect);
            std::memset(sb + 0xD0, 0xFF, 128);
            sb[0x150] = 2;
            sb[0x151] = 0x2B;
            for (uint32_t i = 0; i < kFatClusters; ++i)
                wr32(&m_data[kIndirect * 1024u + i * 4u], kIndirect + 1u + i);
            for (uint32_t i = 0; i < kFatEntries; ++i)
                wr32(&m_data[(kIndirect + 1u) * 1024u + i * 4u], m_fat[i]);

            const fs::path partial = path.string() + ".partial";
            {
                std::ofstream out(partial, std::ios::binary | std::ios::trunc);
                for (size_t page = 0; page < m_data.size(); page += 512u)
                {
                    uint8_t spare[16]{};
                    for (size_t part = 0; part < 4u; ++part)
                        eccBytes(&m_data[page + part * 128u], spare + part * 3u);
                    out.write(reinterpret_cast<const char *>(&m_data[page]), 512);
                    out.write(reinterpret_cast<const char *>(spare), 16);
                }
                out.close();
                if (!out)
                {
                    std::error_code ignored;
                    fs::remove(partial, ignored);
                    throw std::runtime_error("Image memory card gagal ditulis.");
                }
            }
            fs::rename(partial, path);
        }

    private:
        static constexpr uint32_t kClusters = 8192u, kIndirect = 8u, kFatClusters = 32u, kFatEntries = kFatClusters * 256u;
        static constexpr uint32_t kAllocOffset = kIndirect + 1u + kFatClusters;
        static constexpr uint32_t kAllocEnd = 8135u;
        static constexpr uint16_t kDirMode = 0x8427;

        void entry(uint8_t *e, uint16_t mode, uint32_t length, uint32_t cluster, uint32_t parentIndex, const std::string &name) const
        {
            wr16(e, mode);
            wr32(e + 4, length);
            std::memcpy(e + 8, m_stamp, 8);
            wr32(e + 0x10, cluster);
            wr32(e + 0x14, parentIndex);
            std::memcpy(e + 0x18, m_stamp, 8);
            std::memcpy(e + 0x40, name.data(), std::min<size_t>(name.size(), 31));
        }

        uint32_t reserve(size_t bytes)
        {
            const uint32_t count = uint32_t((bytes + 1023u) / 1024u);
            // The last 16 clusters hold the backup erase blocks (1022 and 1023).
            if (m_next + count > kAllocEnd)
                throw std::runtime_error("Isi save melebihi kapasitas memory card 8 MB.");
            const uint32_t first = m_next;
            for (uint32_t i = 0; i < count; ++i)
                m_fat[first + i] = kAllocated | (i + 1u == count ? kEnd : first + i + 1u);
            m_next += count;
            return first;
        }

        void put(uint32_t cluster, const std::vector<uint8_t> &bytes)
        {
            if (!bytes.empty()) // reserve() hands out consecutive clusters
                std::memcpy(&m_data[size_t(kAllocOffset + cluster) * 1024u], bytes.data(), bytes.size());
        }

        std::vector<uint8_t> m_data;
        std::vector<uint32_t> m_fat;
        uint32_t m_next = 0;
        uint8_t m_stamp[8]{};
    };

    template <typename Fn>
    bool guarded(char *error, size_t size, Fn fn)
    {
        try
        {
            fn();
            return true;
        }
        catch (const std::exception &e)
        {
            if (error && size)
                std::snprintf(error, size, "%s", e.what());
            return false;
        }
    }
}

bool port_card_import(const char *imagePath, const char *cardDir, bool replace, uint32_t *imported, uint32_t *skipped,
                      char *error, size_t errorSize)
{
    return guarded(error, errorSize, [&]
                   {
        *imported = *skipped = 0;
        const CardReader card(imagePath);
        const fs::path root(cardDir);
        fs::create_directories(root);
        for (const Item &save : card.root())
        {
            if (!save.directory)
                continue;
            if (!safeName(save.name))
                throw std::runtime_error("Nama save di memory card tidak aman.");
            const fs::path target = root / save.name;
            if (fs::exists(target) && !replace)
            {
                ++*skipped;
                continue;
            }
            // Staged first, so a damaged card never leaves a half-written save behind.
            const fs::path staging = root / (".import-" + save.name);
            fs::remove_all(staging);
            fs::create_directories(staging);
            try
            {
                for (const Item &file : card.list(save.cluster, save.length))
                {
                    if (file.directory || !safeName(file.name))
                        throw std::runtime_error("Isi save tidak didukung: " + save.name);
                    const std::vector<uint8_t> bytes = card.chain(file.cluster, file.length);
                    std::ofstream out(staging / file.name, std::ios::binary);
                    out.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
                    out.close();
                    if (!out)
                        throw std::runtime_error("Save gagal ditulis: " + save.name);
                }
                fs::remove_all(target);
                fs::rename(staging, target);
            }
            catch (...)
            {
                std::error_code ignored;
                fs::remove_all(staging, ignored);
                throw;
            }
            ++*imported;
        } });
}

bool port_card_export(const char *cardDir, const char *imagePath, uint32_t *exported, char *error, size_t errorSize)
{
    return guarded(error, errorSize, [&]
                   {
        *exported = 0;
        std::vector<fs::path> saves;
        for (const auto &item : fs::directory_iterator(cardDir))
        {
            const std::string name = item.path().filename().string();
            if (item.is_directory() && !item.is_symlink() && name.front() != '.' && safeName(name))
                saves.push_back(item.path().filename());
        }
        std::sort(saves.begin(), saves.end());
        if (saves.empty())
            throw std::runtime_error("Belum ada save untuk diekspor.");
        CardWriter writer;
        writer.save(cardDir, saves);
        writer.write(imagePath);
        *exported = uint32_t(saves.size()); });
}
