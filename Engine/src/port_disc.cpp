// ISO 9660 reader for importing the user's own disc image. Reads 2048-byte images and raw
// 2352-byte dumps, never writes to the source and refuses names that could leave the target folder.
#include "port_disc_layout.h"
#include "port_engine.h"
#include "sha256.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr uint32_t kSector = 2048u;
    constexpr size_t kMaxFiles = 100000u;
    constexpr int kMaxDepth = 16;

    uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }

    struct Entry { std::string path; uint32_t lba = 0; uint32_t size = 0; bool directory = false; };

    class Image
    {
    public:
        explicit Image(const char *path) : m_file(std::fopen(path, "rb"), &std::fclose)
        {
            if (!m_file)
                throw std::runtime_error("File disc tidak bisa dibuka.");
            fseeko(m_file.get(), 0, SEEK_END);
            m_bytes = static_cast<uint64_t>(ftello(m_file.get()));
            for (const auto &[stride, offset] : {std::pair{2048u, 0u}, {2352u, 24u}, {2352u, 16u}})
            {
                m_stride = stride;
                m_offset = offset;
                uint8_t sector[kSector];
                if (readable(16u, kSector) && (read(16u, sector, kSector), std::memcmp(sector + 1, "CD001", 5) == 0))
                {
                    m_root = Entry{"", le32(sector + 156 + 2), le32(sector + 156 + 10), true};
                    return;
                }
            }
            throw std::runtime_error("Bukan image disc ISO 9660 (CHD/CSO harus diubah ke ISO dulu).");
        }

        bool readable(uint32_t lba, uint64_t size) const
        {
            const uint64_t sectors = (size + kSector - 1u) / kSector;
            return sectors == 0u || (uint64_t(lba) + sectors - 1u) * m_stride + m_offset + kSector <= m_bytes + (kSector - 1u);
        }

        void read(uint32_t lba, uint8_t *dst, size_t size)
        {
            size_t done = 0;
            while (done < size)
            {
                // Contiguous for plain images; one sector at a time for raw dumps.
                const size_t chunk = m_stride == kSector ? size - done : std::min<size_t>(kSector, size - done);
                if (fseeko(m_file.get(), static_cast<off_t>((uint64_t(lba) + done / kSector) * m_stride + m_offset), SEEK_SET) != 0 ||
                    std::fread(dst + done, 1, chunk, m_file.get()) != chunk)
                    throw std::runtime_error("Image disc terpotong atau rusak.");
                done += chunk;
            }
        }

        std::vector<Entry> files()
        {
            std::vector<Entry> out;
            std::set<uint32_t> visited;
            walk(m_root, 0, visited, out);
            return out;
        }

    private:
        static std::string cleanName(const uint8_t *raw, size_t length)
        {
            std::string name(reinterpret_cast<const char *>(raw), length);
            if (const size_t version = name.find(';'); version != std::string::npos)
                name.resize(version);
            while (!name.empty() && name.back() == '.')
                name.pop_back();
            const bool bad = name.empty() || name == ".." || std::any_of(name.begin(), name.end(), [](unsigned char c)
                                                                       { return c < 0x20 || c == '/' || c == '\\' || c == ':' || c == 0x7F; });
            if (bad)
                throw std::runtime_error("Image disc memuat nama file yang tidak aman.");
            return name;
        }

        void walk(const Entry &dir, int depth, std::set<uint32_t> &visited, std::vector<Entry> &out)
        {
            if (depth > kMaxDepth || dir.size > 16u * 1024u * 1024u || !readable(dir.lba, dir.size))
                throw std::runtime_error("Struktur folder disc tidak valid.");
            if (!visited.insert(dir.lba).second)
                return;
            std::vector<uint8_t> data((size_t(dir.size) + kSector - 1u) / kSector * kSector);
            read(dir.lba, data.data(), data.size());
            for (size_t pos = 0; pos + 33u < data.size();)
            {
                const size_t length = data[pos];
                if (length == 0u)
                {
                    pos = (pos / kSector + 1u) * kSector; // records never cross a sector
                    continue;
                }
                const size_t nameLength = data[pos + 32];
                if (length < 34u || pos + length > data.size() || 33u + nameLength > length)
                    throw std::runtime_error("Entri folder disc rusak.");
                const uint8_t *record = data.data() + pos;
                pos += length;
                if (nameLength == 1u && record[33] <= 1u)
                    continue; // "." and ".."
                Entry entry;
                const std::string name = cleanName(record + 33, nameLength);
                entry.path = dir.path.empty() ? name : dir.path + "/" + name;
                entry.lba = le32(record + 2);
                entry.size = le32(record + 10);
                entry.directory = (record[25] & 2u) != 0u;
                if (entry.directory)
                    walk(entry, depth + 1, visited, out);
                else if (!readable(entry.lba, entry.size))
                    throw std::runtime_error("Dump disc tidak lengkap: " + entry.path);
                else
                    out.push_back(entry);
                if (out.size() > kMaxFiles)
                    throw std::runtime_error("Terlalu banyak file di dalam disc.");
            }
        }

        std::unique_ptr<std::FILE, int (*)(std::FILE *)> m_file;
        uint64_t m_bytes = 0;
        uint32_t m_stride = kSector, m_offset = 0;
        Entry m_root;
    };

    std::string upper(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        return text;
    }

    const Entry *find(const std::vector<Entry> &files, const std::string &path)
    {
        for (const Entry &entry : files)
            if (upper(entry.path) == upper(path))
                return &entry;
        return nullptr;
    }

    std::string configValue(const std::string &text, const std::string &key)
    {
        size_t start = 0;
        while (start < text.size())
        {
            const size_t end = std::min(text.find_first_of("\r\n", start), text.size());
            const std::string line = text.substr(start, end - start);
            start = end + 1;
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            auto trim = [](std::string s)
            {
                const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
                return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
            };
            if (upper(trim(line.substr(0, equals))) == key)
                return trim(line.substr(equals + 1));
        }
        return {};
    }

    void copyText(char *dst, size_t capacity, const std::string &src)
    {
        std::snprintf(dst, capacity, "%s", src.c_str());
    }

    void inspect(Image &image, const std::vector<Entry> &files, port_disc_info &info)
    {
        std::memset(&info, 0, sizeof(info));
        const Entry *cnf = find(files, "SYSTEM.CNF");
        if (!cnf || cnf->size > 64u * 1024u)
            throw std::runtime_error("SYSTEM.CNF tidak ada: ini bukan disc PS2.");
        std::string text(cnf->size, '\0');
        image.read(cnf->lba, reinterpret_cast<uint8_t *>(text.data()), text.size());

        std::string boot = configValue(text, "BOOT2");
        if (const size_t colon = boot.find(':'); colon != std::string::npos)
            boot.erase(0, colon + 1);
        if (const size_t version = boot.find(';'); version != std::string::npos)
            boot.resize(version);
        std::replace(boot.begin(), boot.end(), '\\', '/');
        boot.erase(0, std::min(boot.find_first_not_of('/'), boot.size()));
        const Entry *elf = boot.empty() ? nullptr : find(files, boot);
        if (!elf || elf->size < 52u || elf->size > 64u * 1024u * 1024u)
            throw std::runtime_error("Program boot PS2 tidak ditemukan di disc.");

        std::vector<uint8_t> bytes(elf->size);
        image.read(elf->lba, bytes.data(), bytes.size());
        if (std::memcmp(bytes.data(), "\x7f"
                                      "ELF",
                        4) != 0)
            throw std::runtime_error("Program boot bukan ELF PS2.");

        std::string serial = upper(elf->path);
        serial.erase(std::remove(serial.begin(), serial.end(), '.'), serial.end());
        std::replace(serial.begin(), serial.end(), '_', '-');
        copyText(info.elf_name, sizeof(info.elf_name), elf->path);
        copyText(info.serial, sizeof(info.serial), serial);
        copyText(info.video_mode, sizeof(info.video_mode), configValue(text, "VMODE"));
        copyText(info.elf_sha256, sizeof(info.elf_sha256), port::sha256Hex(bytes.data(), bytes.size()));
        for (const Entry &entry : files)
            info.total_bytes += entry.size;
        info.file_count = static_cast<uint32_t>(files.size());
    }

    void setError(char *error, size_t size, const char *message)
    {
        if (error && size)
            std::snprintf(error, size, "%s", message);
    }
}

bool port_disc_inspect(const char *path, port_disc_info *out, char *error, size_t errorSize)
{
    try
    {
        Image image(path);
        inspect(image, image.files(), *out);
        return true;
    }
    catch (const std::exception &e)
    {
        setError(error, errorSize, e.what());
        return false;
    }
}

bool port_disc_extract(const char *path, const char *destination, port_progress_fn progress, void *user, char *error,
                       size_t errorSize)
{
    const fs::path root(destination);
    bool created = false;
    try
    {
        Image image(path);
        const std::vector<Entry> files = image.files();
        port_disc_info info;
        inspect(image, files, info);
        if (fs::exists(root))
            throw std::runtime_error("Folder tujuan sudah ada.");
        fs::create_directories(root);
        created = true;

        std::vector<uint8_t> buffer(1024u * 1024u);
        uint64_t done = 0;
        for (const Entry &entry : files)
        {
            const fs::path target = root / entry.path;
            fs::create_directories(target.parent_path());
            std::unique_ptr<std::FILE, int (*)(std::FILE *)> out(std::fopen(target.c_str(), "wbx"), &std::fclose);
            if (!out)
                throw std::runtime_error("File tujuan tidak bisa ditulis: " + entry.path);
            for (uint64_t offset = 0; offset < entry.size;)
            {
                const size_t count = std::min<uint64_t>(buffer.size(), entry.size - offset);
                image.read(entry.lba + static_cast<uint32_t>(offset / kSector), buffer.data(), count);
                if (std::fwrite(buffer.data(), 1, count, out.get()) != count)
                    throw std::runtime_error("Penyimpanan penuh atau gagal menulis.");
                offset += count;
                done += count;
                if (progress && !progress(user, done, info.total_bytes))
                    throw std::runtime_error("Impor dibatalkan.");
            }
            if (std::fclose(out.release()) != 0)
                throw std::runtime_error("Penyimpanan penuh atau gagal menulis.");
        }
        std::ofstream layout(root / port_disc_layout::kFileName);
        for (const Entry &entry : files)
            layout << entry.lba << ' ' << entry.size << ' ' << entry.path << '\n';
        layout.close();
        if (!layout)
            throw std::runtime_error("Penyimpanan penuh atau gagal menulis.");
        return true;
    }
    catch (const std::exception &e)
    {
        setError(error, errorSize, e.what());
        std::error_code ignored;
        if (created)
            fs::remove_all(root, ignored);
        return false;
    }
}
