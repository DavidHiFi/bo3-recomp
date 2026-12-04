// A small .zip extractor on zlib for iOS, where there is no unzip / tar to run (system() is unavailable).
// Stored and deflate entries, no encryption, no zip64 (the Compatibility Packs / Title Update are small).
#include "ios_support.h"
#ifdef BO3_IOS
#include <zlib.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>
namespace fs = std::filesystem;

namespace
{
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t U32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }

bool Extract(FILE* f, uint32_t localOff, uint16_t method, uint32_t csize, uint32_t usize, const fs::path& out)
{
    uint8_t lh[30];
    if (fseeko(f, localOff, SEEK_SET) != 0 || fread(lh, 1, 30, f) != 30 || U32(lh) != 0x04034b50) return false;
    if (fseeko(f, U16(lh + 26) + U16(lh + 28), SEEK_CUR) != 0) return false;
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    FILE* o = fopen(out.c_str(), "wb");
    if (!o) return false;
    std::vector<uint8_t> in(1 << 16), buf(1 << 16);
    bool ok = true;
    if (method == 0)
    {
        for (uint32_t left = csize; left && ok;)
        {
            size_t n = fread(in.data(), 1, std::min<uint32_t>(left, uint32_t(in.size())), f);
            if (n == 0 || fwrite(in.data(), 1, n, o) != n) ok = false;
            left -= uint32_t(n);
        }
    }
    else if (method == 8)
    {
        z_stream z{};
        if (inflateInit2(&z, -15) != Z_OK) { fclose(o); return false; }
        uint32_t left = csize;
        int r = Z_OK;
        while (ok && r != Z_STREAM_END)
        {
            if (z.avail_in == 0)
            {
                size_t n = fread(in.data(), 1, std::min<uint32_t>(left, uint32_t(in.size())), f);
                if (n == 0) { ok = false; break; }
                left -= uint32_t(n);
                z.next_in = in.data();
                z.avail_in = uInt(n);
            }
            z.next_out = buf.data();
            z.avail_out = uInt(buf.size());
            r = inflate(&z, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) { ok = false; break; }
            size_t have = buf.size() - z.avail_out;
            if (have && fwrite(buf.data(), 1, have, o) != have) ok = false;
        }
        inflateEnd(&z);
    }
    else ok = false;
    (void)usize;
    fclose(o);
    return ok;
}
}

bool IosUnzip(const std::string& zip, const std::string& dst)
{
    FILE* f = fopen(zip.c_str(), "rb");
    if (!f) return false;
    // end of central directory: in the last 64 KiB
    fseeko(f, 0, SEEK_END);
    off_t size = ftello(f);
    size_t tail = size_t(std::min<off_t>(size, 0x10000 + 22));
    std::vector<uint8_t> t(tail);
    fseeko(f, size - off_t(tail), SEEK_SET);
    if (fread(t.data(), 1, tail, f) != tail) { fclose(f); return false; }
    long eocd = -1;
    for (long i = long(tail) - 22; i >= 0; i--)
        if (U32(&t[i]) == 0x06054b50) { eocd = i; break; }
    if (eocd < 0) { fclose(f); return false; }
    uint16_t entries = U16(&t[eocd + 10]);
    uint32_t cdSize = U32(&t[eocd + 12]), cdOff = U32(&t[eocd + 16]);
    std::vector<uint8_t> cd(cdSize);
    if (fseeko(f, cdOff, SEEK_SET) != 0 || fread(cd.data(), 1, cdSize, f) != cdSize) { fclose(f); return false; }
    bool ok = true;
    size_t p = 0;
    fs::path root(dst);
    for (uint16_t e = 0; e < entries && ok; e++)
    {
        if (p + 46 > cd.size() || U32(&cd[p]) != 0x02014b50) { ok = false; break; }
        uint16_t method = U16(&cd[p + 10]), nameLen = U16(&cd[p + 28]), extraLen = U16(&cd[p + 30]), commentLen = U16(&cd[p + 32]);
        uint32_t csize = U32(&cd[p + 20]), usize = U32(&cd[p + 24]), localOff = U32(&cd[p + 42]);
        std::string name(reinterpret_cast<const char*>(&cd[p + 46]), nameLen);
        p += 46 + nameLen + extraLen + commentLen;
        if (name.empty() || name.find("..") != std::string::npos || name[0] == '/') continue;   // (no escaping the folder)
        if (name.back() == '/') { std::error_code ec; fs::create_directories(root / name, ec); continue; }
        ok = Extract(f, localOff, method, csize, usize, root / name);
    }
    fclose(f);
    return ok;
}
#endif
