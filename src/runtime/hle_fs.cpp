// NAND file system (/dev/fs and NAND files) mapped to a host directory.
#include "hle.h"
#include "game.h"
#include "title.h"
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <cerrno>
#include <cstdio>

namespace fs = std::filesystem;
static fs::path g_nand;
// non-throwing checks: an odd path must give an IOS error code, not an uncaught filesystem_error
static bool fexists(const fs::path& p) { std::error_code e; return fs::exists(p, e); }
static bool fisdir(const fs::path& p) { std::error_code e; return fs::is_directory(p, e); }

enum { FS_EINVAL = -101, FS_EACCESS = -102, FS_EEXIST = -105, FS_ENOENT = -106 };

// Rename onto an existing file moves the old file to "<name>.nxold" first and deletes it only
// after the new file is in place (the Switch can't rename onto an existing file, and a plain
// delete-then-rename loses the save if the process dies in between).
static const char* const OLD_SUFFIX = ".nxold";

// Finish or undo a Rename that was interrupted: "X.nxold" without "X" -> the new file never
// arrived, put the old one back; "X.nxold" next to "X" -> the new file is in place, drop the old.
static void recover_renames(const fs::path& root) {
    std::error_code ec;
    std::vector<fs::path> olds;
    const std::string suf = OLD_SUFFIX;
    for (auto it = fs::recursive_directory_iterator(root, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string n = it->path().filename().string();
        if (n.size() > suf.size() && n.compare(n.size() - suf.size(), suf.size(), suf) == 0) olds.push_back(it->path());
    }
    for (auto& o : olds) {
        std::string os = o.string();
        fs::path x = os.substr(0, os.size() - suf.size());
        if (!fexists(x)) {
            fprintf(g_log, "[nand] restoring %s from an interrupted rename\n", x.filename().string().c_str());
            if (::rename(os.c_str(), x.string().c_str()) != 0)
                fprintf(g_log, "[nand] restore failed (errno %d)\n", errno);
        } else {
            fs::remove(o, ec);
        }
    }
}

void nand_init(const char* root) {
    // saves live in a "nand" folder next to the game data folder
    fs::path r = fs::path(root);     // "sdmc:/..." isn't absolute to std::filesystem: absolute() would prepend the cwd
    if (r.filename().empty()) r = r.parent_path();
    g_nand = r.parent_path() / "nand";
    std::error_code ec;
    if (fisdir(g_nand)) recover_renames(g_nand);   // before the 0-byte cleanup and the /tmp wipe
    {
                char p[64]; snprintf(p, sizeof p, "title/%08x/%08x/data", (unsigned)(g_title.title_id >> 32), (unsigned)g_title.title_id);
        fs::create_directories(g_nand / p, ec);
        // a 0-byte save is a file created by a run that died before writing it; the game then
        // sees a length mismatch, tries to recreate it, gets "exists" (-6) and stops with
        // "fatal nand error". Remove such files so it recreates the save from scratch.
        std::vector<fs::path> empty;
        for (auto& e : fs::directory_iterator(g_nand / p, ec)) {
            std::error_code e2;
            if (e.is_regular_file(e2) && e.file_size(e2) == 0) empty.push_back(e.path());
        }
        for (auto& f : empty) {
            fprintf(g_log, "[nand] removing empty save file %s\n", f.filename().string().c_str());
            fs::remove(f, ec);
        }
    }
    fs::create_directories(g_nand / "shared2/sys", ec);
    // IOS empties /tmp at every boot; a left-over /tmp/sys/<file> from an interrupted save makes the
    // game's NANDSafeOpen fail with "exists" (-6)
    fs::remove_all(g_nand / "tmp", ec);
    fs::create_directories(g_nand / "tmp", ec);
    fprintf(g_log, "[nand] root %s\n", g_nand.string().c_str());
}
static fs::path host_path(const std::string& p) {
    std::string s = p;
    while (!s.empty() && s[0] == '/') s.erase(0, 1);
    return g_nand / s;
}

// ---------------------------------------------------------------- files
// One host FILE per open guest file (opening and closing a stream for every read/write made a
// 1 MB save take seconds on the Switch's SD card). Data moves straight between guest RAM and
// the stream: save data is bytes, so no swapping is needed.
#include <set>
struct NandFile {
    fs::path path;
    uint32_t pos = 0;
    int mode = 0;
    FILE* fp = nullptr;
    int64_t size = -1;   // cached file size (-1 = not known yet): seek/filestats no longer flush + fseek
};
static std::set<NandFile*> g_open_files;

static FILE* nf_stream(NandFile* f) {
    if (!f->fp) {
        f->fp = fopen(f->path.string().c_str(), (f->mode & 2) ? "r+b" : "rb");
        if (f->fp) setvbuf(f->fp, nullptr, _IOFBF, 64 * 1024);
    }
    return f->fp;
}
static void nf_release(NandFile* f) { if (f->fp) { fclose(f->fp); f->fp = nullptr; } }
// the Switch can't delete or rename a file that is open: drop our streams on it first
static void release_streams_under(const fs::path& p) {
    std::string ps = p.string();
    for (NandFile* f : g_open_files) {
        std::string fsn = f->path.string();
        if (fsn == ps || fsn.compare(0, ps.size() + 1, ps + "/") == 0) { nf_release(f); f->size = -1; }
    }
}
static int64_t nf_size(NandFile* f) {
    if (f->size >= 0) return f->size;
    FILE* fp = nf_stream(f);
    if (!fp) return -1;
    fflush(fp);
    long cur = ftell(fp);
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, cur, SEEK_SET);
    f->size = n;
    return n;
}
// guest range as one host pointer, when it doesn't cross a memory window
static uint8_t* guest_span(uint32_t a, uint32_t len) {
    if (!len) return MEM + xl(a);
    return xl(a + len - 1) - xl(a) == len - 1 ? MEM + xl(a) : nullptr;
}

int32_t nand_open(const std::string& path, uint32_t mode, void** handle) {
    fs::path hp = host_path(path);
    if (!fexists(hp) || fisdir(hp)) return FS_ENOENT;
    auto* f = new NandFile{hp, 0, (int)mode, nullptr};
    if (!nf_stream(f)) { delete f; return FS_EACCESS; }
    g_open_files.insert(f);
    *handle = f;
    return 0;
}
void nand_close(void* h) {
    auto* f = (NandFile*)h;
    nf_release(f);
    g_open_files.erase(f);
    delete f;
}
int32_t nand_read(void* h, uint32_t dst, uint32_t len) {
    auto* f = (NandFile*)h;
    FILE* fp = nf_stream(f);
    if (!fp) return FS_EACCESS;
    fseek(fp, f->pos, SEEK_SET);
    size_t got;
    if (uint8_t* p = guest_span(dst, len)) got = fread(p, 1, len, fp);
    else {
        std::vector<uint8_t> buf(len);
        got = fread(buf.data(), 1, len, fp);
        for (size_t i = 0; i < got; i++) W8(dst + (uint32_t)i, buf[i]);
    }
    f->pos += (uint32_t)got;
    return (int32_t)got;
}
int32_t nand_write(void* h, uint32_t src, uint32_t len) {
    auto* f = (NandFile*)h;
    if (!(f->mode & 2)) return FS_EACCESS;
    FILE* fp = nf_stream(f);
    if (!fp) return FS_EACCESS;
    fseek(fp, f->pos, SEEK_SET);
    size_t put;
    if (uint8_t* p = guest_span(src, len)) put = fwrite(p, 1, len, fp);
    else {
        std::vector<uint8_t> buf(len);
        for (uint32_t i = 0; i < len; i++) buf[i] = R8(src + i);
        put = fwrite(buf.data(), 1, len, fp);
    }
    f->pos += (uint32_t)put;
    if (f->size >= 0 && f->pos > f->size) {
        // grew: other handles on the same file must see the new size too
        for (NandFile* o : g_open_files) if (o->path == f->path) o->size = f->pos;
        f->size = f->pos;
    } else if (f->size < 0) {
        for (NandFile* o : g_open_files) if (o->path == f->path) o->size = -1;
    }
    return (int32_t)put;
}
int32_t nand_seek(void* h, int32_t off, int32_t whence) {
    auto* f = (NandFile*)h;
    int64_t size = nf_size(f);
    if (size < 0) return FS_EACCESS;
    int64_t base = whence == 0 ? 0 : whence == 1 ? f->pos : size;
    int64_t np = base + off;
    if (np < 0 || np > size) return FS_EINVAL;
    f->pos = (uint32_t)np;
    return (int32_t)np;
}
int32_t nand_filestats(void* h, uint32_t out) {
    auto* f = (NandFile*)h;
    int64_t size = nf_size(f);
    W32(out, (uint32_t)(size < 0 ? 0 : size));
    W32(out + 4, f->pos);
    return 0;
}

// ---------------------------------------------------------------- /dev/fs
static std::string path_at(uint32_t a, int max = 64) {
    std::string s;
    for (int i = 0; i < max; i++) { char c = (char)R8(a + i); if (!c) break; s += c; }
    return s;
}

int32_t fs_ioctl(uint32_t cmd, uint32_t in, uint32_t inlen, uint32_t out, uint32_t outlen) {
    std::error_code ec;
    static bool fslog = LOG_FULL && getenv("FS_LOG") != nullptr;   // FS_LOG: [env] section (debug = 1)
    if (fslog) fprintf(g_log, "[fs] ioctl %X in=%08X/%X out=%08X/%X %s\n", cmd, in, inlen, out, outlen, inlen ? (const char*)(MEM + xl(in)) : "");
    switch (cmd) {
        case 0x02:   // GetStats
            for (uint32_t i = 0; i < outlen; i += 4) W32(out + i, 0);
            if (outlen >= 0x1C) {   // NANDStats: block size, free/used/bad/reserved clusters, free/used inodes
                W32(out + 0x00, 0x4000);
                W32(out + 0x04, 0x10000); W32(out + 0x08, 0x3C00);
                W32(out + 0x0C, 0);       W32(out + 0x10, 0);
                W32(out + 0x14, 0x1800);  W32(out + 0x18, 0x800);
            }
            return 0;
        case 0x03: { // CreateDir(attr)
            fs::path p = host_path(path_at(in + 6));
            if (fexists(p)) return FS_EEXIST;
            fs::create_directories(p, ec);
            return 0;
        }
        case 0x05: return 0;   // SetAttr
        case 0x06: { // GetAttr(path) -> attr
            std::string gp = path_at(in);
            fs::path p = host_path(gp);
            if (!fexists(p)) return FS_ENOENT;
            for (uint32_t i = 0; i < outlen; i++) W8(out + i, 0);
            W32(out, 0x1000); W16(out + 4, 0x3031);               // owner / group
            for (size_t i = 0; i < gp.size() && i < 63; i++) W8(out + 6 + i, gp[i]);
            W8(out + 0x46, 3); W8(out + 0x47, 3); W8(out + 0x48, 3);
            return 0;
        }
        case 0x07: { // Delete
            fs::path p = host_path(path_at(in));
            if (!fexists(p)) return FS_ENOENT;
            release_streams_under(p);
            fs::remove_all(p, ec);
            return 0;
        }
        case 0x08: { // Rename(old[64], new[64])
            fs::path a = host_path(path_at(in)), b = host_path(path_at(in + 64));
            if (!fexists(a)) return FS_ENOENT;
            release_streams_under(a);
            release_streams_under(b);
            fs::path bold = b.string() + OLD_SUFFIX;
            bool kept_old = false;
            if (fexists(b)) {
                if (fisdir(b)) fs::remove_all(b, ec);
                else {
                    if (fexists(bold)) fs::remove(bold, ec);
                    if (::rename(b.string().c_str(), bold.string().c_str()) == 0) kept_old = true;
                    else if (::remove(b.string().c_str()) != 0)
                        fprintf(g_log, "[nand] rename: removing %s failed (errno %d)\n", b.string().c_str(), errno);
                }
                ec.clear();
            }
            if (::rename(a.string().c_str(), b.string().c_str()) == 0) {
                if (kept_old) fs::remove(bold, ec);
                return 0;
            }
            fprintf(g_log, "[nand] rename %s -> %s failed (errno %d); copying instead\n", a.string().c_str(), b.string().c_str(), errno);
            if (!fisdir(a)) {
                std::ifstream in(a, std::ios::binary);
                std::ofstream out(b, std::ios::binary | std::ios::trunc);
                out << in.rdbuf();
                out.close();
                if (in && out) {
                    in.close();
                    ::remove(a.string().c_str());
                    if (kept_old) fs::remove(bold, ec);
                    return 0;
                }
                fprintf(g_log, "[nand] copy failed\n");
            }
            // new file couldn't be put in place: give the game its old file back
            if (kept_old) { fs::remove(b, ec); ::rename(bold.string().c_str(), b.string().c_str()); }
            return FS_EINVAL;
        }
        case 0x09: { // CreateFile(attr)
            fs::path p = host_path(path_at(in + 6));
            if (fexists(p)) return FS_EEXIST;
            if (!fexists(p.parent_path())) return FS_ENOENT;
            std::ofstream(p, std::ios::binary);
            return 0;
        }
        case 0x0A: return 0;   // SetFileVerCtrl
        case 0x0D: return 0;   // Shutdown
    }
    fprintf(g_log, "[nand] /dev/fs ioctl %X (unhandled)\n", cmd);
    (void)inlen;
    return 0;
}

int32_t fs_ioctlv(uint32_t cmd, uint32_t nin, uint32_t nio, uint32_t vec) {
    static bool fslog = LOG_FULL && getenv("FS_LOG") != nullptr;   // FS_LOG: [env] section (debug = 1)
    if (fslog) { fprintf(g_log, "[fs] ioctlv %X nin=%u nio=%u", cmd, nin, nio);
        for (uint32_t k = 0; k < nin + nio; k++) fprintf(g_log, " [%08X/%X]", phys_to_guest(R32(vec + 8 * k)), R32(vec + 8 * k + 4));
        if (nin) fprintf(g_log, " %s", (const char*)(MEM + xl(phys_to_guest(R32(vec))))); fprintf(g_log, "\n"); }
    auto vptr = [&](int i) { return phys_to_guest(R32(vec + 8 * i)); };
    auto vlen = [&](int i) { return R32(vec + 8 * i + 4); };
    std::error_code ec;
    if (cmd == 0x04) {   // ReadDir
        fs::path p = host_path(path_at(vptr(0)));
        if (!fisdir(p)) return FS_ENOENT;
        std::vector<std::string> names;
        for (auto& e : fs::directory_iterator(p, ec)) names.push_back(e.path().filename().string());
        if (nio == 1 && nin == 1) { W32(vptr(1), (uint32_t)names.size()); return 0; }
        uint32_t maxn = R32(vptr(1));
        uint32_t buf = vptr(2), cnt = vptr(3), n = 0, o = 0;
        for (auto& s : names) {
            if (n >= maxn) break;
            for (char ch : s) W8(buf + o++, ch);
            W8(buf + o++, 0);
            n++;
        }
        W32(cnt, n);
        return 0;
    }
    if (cmd == 0x0C) {   // GetUsage(path) -> clusters, inodes (IOS counts the directory itself as an inode)
        std::string p = (const char*)(MEM + xl(vptr(0)));
        std::error_code ec;
        fs::path hp = host_path(p);
        if (!fs::exists(hp, ec)) return FS_ENOENT;
        uint32_t blocks = 0, inodes = 1;
        if (fs::is_directory(hp, ec)) {
            for (auto it = fs::recursive_directory_iterator(hp, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                inodes++;
                if (it->is_regular_file(ec)) blocks += (uint32_t)((it->file_size(ec) + 0x3FFF) / 0x4000);
            }
        } else blocks = (uint32_t)((fs::file_size(hp, ec) + 0x3FFF) / 0x4000);
        W32(vptr(1), blocks); W32(vptr(2), inodes);
        return 0;
    }
    fprintf(g_log, "[nand] /dev/fs ioctlv %X (unhandled)\n", cmd);
    (void)vlen;
    return 0;
}
