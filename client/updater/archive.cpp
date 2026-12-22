#include "archive.hpp"

#include <miniz.h>

#include <cstdint>
#include <memory>
#include <string_view>

#include "error.hpp"
#include "manifest.hpp"

namespace iraklia::update {

namespace {

constexpr std::size_t kMaxUnpacked = 1u << 30;

[[noreturn]] void bad(const std::string& why) { throw Error(Code::archive, "archive: " + why); }

void add(std::vector<Entry>& out, std::string name, std::string data, bool executable) {
    for (char& c : name) if (c == '\\') c = '/';  // zip made by an old Compress-Archive
    if (name.starts_with("./")) name = name.substr(2);
    const auto slash = name.find('/');
    if (slash == std::string::npos) bad("file outside the top folder: " + name);
    name = name.substr(slash + 1);
    if (!safe_path(name)) bad("unsafe path " + name);
    out.push_back({std::move(name), std::move(data), executable});
}

std::vector<Entry> read_zip(const std::string& data) {
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data.data(), data.size(), 0)) bad("not a zip");
    const std::unique_ptr<mz_zip_archive, void (*)(mz_zip_archive*)> close(&zip, [](mz_zip_archive* z) { mz_zip_reader_end(z); });
    std::vector<Entry> out;
    std::size_t total = 0;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st)) bad("unreadable entry");
        const std::string_view name = st.m_filename;
        if (st.m_is_directory || name.ends_with('/') || name.ends_with('\\')) continue;
        total += static_cast<std::size_t>(st.m_uncomp_size);
        if (st.m_uncomp_size > kMaxUnpacked || total > kMaxUnpacked) bad("too large");
        std::string content(static_cast<std::size_t>(st.m_uncomp_size), '\0');
        if (!content.empty() && !mz_zip_reader_extract_to_mem(&zip, i, content.data(), content.size(), 0)) bad("damaged entry " + std::string(name));
        add(out, std::string(name), std::move(content), false);
    }
    return out;
}

std::string gunzip(const std::string& data) {
    const auto byte = [&](std::size_t i) { return i < data.size() ? static_cast<unsigned char>(data[i]) : 0u; };
    if (data.size() < 20 || byte(0) != 0x1f || byte(1) != 0x8b || byte(2) != 8) bad("not a gzip");
    const unsigned flags = byte(3);
    std::size_t at = 10;
    if (flags & 4) at += 2 + byte(at) + (byte(at + 1) << 8);
    for (const unsigned bit : {8u, 16u})  // name, comment
        if (flags & bit) {
            while (at < data.size() && data[at] != '\0') ++at;
            ++at;
        }
    if (flags & 2) at += 2;
    if (at + 8 >= data.size()) bad("gzip cut");
    std::size_t size = 0;
    void* p = tinfl_decompress_mem_to_heap(data.data() + at, data.size() - at - 8, &size, 0);
    if (!p) bad("damaged gzip");
    std::string out(static_cast<const char*>(p), size);
    mz_free(p);
    std::uint32_t crc = 0;
    for (std::size_t i = 0; i < 4; ++i) crc |= static_cast<std::uint32_t>(byte(data.size() - 8 + i)) << (8 * i);
    if (mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char*>(out.data()), out.size()) != crc) bad("damaged gzip");
    return out;
}

std::vector<Entry> read_tar(const std::string& tar) {
    std::vector<Entry> out;
    std::string long_name;
    const auto field = [&](std::size_t at, std::size_t size) {
        const std::string_view s = std::string_view(tar).substr(at, size);
        return std::string(s.substr(0, s.find('\0')));
    };
    const auto octal = [&](std::size_t at, std::size_t size) {
        std::uint64_t n = 0;
        for (const char c : field(at, size)) {
            if (c == ' ') continue;
            if (c < '0' || c > '7') bad("unreadable number");
            n = n * 8 + static_cast<std::uint64_t>(c - '0');
        }
        return n;
    };
    for (std::size_t at = 0; at + 512 <= tar.size();) {
        if (tar[at] == '\0') return out;  // end marker
        const auto size = octal(at + 124, 12);
        if (size > tar.size() - at - 512) bad("cut");
        const char type = tar[at + 156];
        std::string data = tar.substr(at + 512, static_cast<std::size_t>(size));
        if (type == 'L') long_name = data.c_str();  // GNU: name longer than 100 characters
        else {
            std::string name = field(at, 100);
            if (std::string_view(tar).substr(at + 257, 6) == std::string_view("ustar\0", 6))
                if (const auto prefix = field(at + 345, 155); !prefix.empty()) name = prefix + "/" + name;
            if (!long_name.empty()) name = std::move(long_name);
            long_name.clear();
            if (type == '0' || type == '\0') add(out, std::move(name), std::move(data), (octal(at + 100, 8) & 0100) != 0);
            else if (type != '5') bad("unexpected entry " + name);  // links: we ship none
        }
        at += 512 + (static_cast<std::size_t>(size) + 511) / 512 * 512;
    }
    return out;
}

}  // namespace

std::vector<Entry> read_archive(const std::string& data) {
    auto entries = data.starts_with("PK") ? read_zip(data) : read_tar(gunzip(data));
    if (entries.empty()) bad("empty");
    return entries;
}

}  // namespace iraklia::update
