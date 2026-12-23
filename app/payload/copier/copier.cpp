/* RecompStore copier - sets a game up from the player's own disc image.
 *
 * A payload: the store sends it to the console's payload loader on port 9021
 * (etaHEN or elfldr), so it runs as its own process. The PS5 lets an app like
 * the store write only about a gigabyte quickly before slowing it to a few
 * MB/s; a payload writes at the drive's full speed, as an FTP server does.
 *
 * The store leaves the job in /data/recompstore/copyjob/job.txt:
 *     token=<number the store chose>
 *     image=<the .iso>
 *     target=<the folder its files go in>
 * and this writes its progress, at least twice a second, to status.txt there:
 *     token=  phase=copying|done|failed  done=  total=  error=  seconds=
 * kind=delete (path0=, path1=, ...) deletes a game's folder and the game files set up
 * for it instead; kind=copy copies one file (a disc image the game reads as it is) into
 * the target folder; (2.6) kind=folder copies a folder of the player's own (image=) into a
 * game's folder, leaving what's there already; (2.2) kind=tree copies an app's whole folder (image=) to a new folder
 * in another homebrew folder (target=), for the App manager's Move; (2.3.0) kind=backup makes a
 * game's save backup (target= the zip, manifest=, save<i>=, as<i>=, dir<i>=, usb= a copy's folder)
 * and kind=restore puts one back (image= the zip, target= the game's folder, the same save lines);
 * (4.0) kind=receive saves a download (target= its file, offset= where it goes on) that the store
 * sends it over a local connection (the status's port=).
 * A file called "cancel" in that folder stops it. Files already in place at
 * their full size are kept, so a stopped setup carries on. It writes only
 * inside the target folder, never the port's own eboot.bin, sce_sys or
 * sce_module, and shows no notifications.
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include "store_backup.hpp"
#include "store_disc.hpp"
#include "store_fs.hpp"
#include "store_zip.hpp"
#include "store_stfs.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <set>
#include <string>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <vector>

#ifndef RECOMP_DIR
#define RECOMP_DIR "/data/recompstore"
#endif

namespace
{
const std::string kDir = RECOMP_DIR;
const std::string kJobDir = kDir + "/copyjob";
const std::string kLog = kDir + "/logs/store.log";

void log_line(const char *fmt, ...)
{
    char body[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &tm);
    if (std::FILE *f = std::fopen(kLog.c_str(), "a"))
    {
        std::fprintf(f, "%s  copier: %s\n", stamp, body);
        std::fclose(f);
    }
}

double now_s()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) / 1e9;
}

bool read_text(const std::string &path, std::string &out)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    out.clear();
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    std::fclose(f);
    return true;
}

std::string field(const std::string &text, const char *key)
{
    const std::string k = std::string(key) + "=";
    std::size_t at = 0;
    while (at < text.size())
    {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        if (text.compare(at, k.size(), k) == 0)
            return text.substr(at + k.size(), end - at - k.size());
        at = end + 1;
    }
    return "";
}

bool exists(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

void make_dirs(const std::string &path)
{
    for (std::size_t i = 1; i <= path.size(); ++i)
        if (i == path.size() || path[i] == '/')
        {
            const std::string d = path.substr(0, i);
            if (mkdir(d.c_str(), 0777) == 0)
                chmod(d.c_str(), 0777);
        }
}

struct Status
{
    std::string token, phase = "starting", error;
    unsigned long long done = 0, total = 0;
    double seconds = 0;
    double last_write = 0;
    int changed = 0;          /* unzip: some old file had already been replaced */
    unsigned long long files = 0;
    int port = 0;             /* (4.0) receive: where the store's bytes are waited for */
    unsigned long long skipped = 0; /* (2.6) folder: files the game's folder had already, left as they were */
};
Status g_status;

/* Whole, at once: written beside, then renamed over, so the store never reads half. */
void write_status(bool force = false)
{
    const double t = now_s();
    if (!force && t - g_status.last_write < 0.4)
        return;
    g_status.last_write = t;
    char text[2048];
    std::snprintf(text, sizeof text, "token=%s\nphase=%s\ndone=%llu\ntotal=%llu\nseconds=%.1f\nchanged=%d\nfiles=%llu\nskipped=%llu\nport=%d\nerror=%s\n",
                  g_status.token.c_str(), g_status.phase.c_str(), g_status.done, g_status.total, g_status.seconds,
                  g_status.changed, g_status.files, g_status.skipped, g_status.port, g_status.error.c_str());
    const std::string tmp = kJobDir + "/status.tmp", fin = kJobDir + "/status.txt";
    if (std::FILE *f = std::fopen(tmp.c_str(), "wb"))
    {
        std::fputs(text, f);
        std::fclose(f);
        std::rename(tmp.c_str(), fin.c_str());
    }
}

int fail(const std::string &why)
{
    g_status.phase = "failed";
    g_status.error = why;
    write_status(true);
    log_line("failed: %s", why.c_str());
    unlink((kJobDir + "/running").c_str());
    return 1;
}

bool cancelled() { return exists(kJobDir + "/cancel"); }

/* ---- The copy: a reader thread fills 16 MB blocks in disc order, this thread writes them. */
constexpr std::size_t kBlock = 16u << 20;
constexpr int kBlocks = 3;

struct Pipe
{
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
    std::uint8_t *data[kBlocks] = {};
    std::size_t size[kBlocks] = {};
    std::vector<int> free_q, full_q; /* full_q: oldest first */
    bool stop = false, reader_done = false, read_failed = false;
    std::string bad;
    double read_s = 0;
    recomp::Disc *disc = nullptr;
    const std::vector<const recomp::DiscFile *> *files = nullptr;
};

void *reader_main(void *arg)
{
    Pipe &p = *static_cast<Pipe *>(arg);
    for (const recomp::DiscFile *f : *p.files)
    {
        std::uint64_t off = std::uint64_t(f->sector) * 2048;
        std::uint32_t left = f->size;
        while (left)
        {
            pthread_mutex_lock(&p.m);
            while (p.free_q.empty() && !p.stop)
                pthread_cond_wait(&p.cv, &p.m);
            if (p.stop)
            {
                pthread_mutex_unlock(&p.m);
                goto out;
            }
            const int bi = p.free_q.back();
            p.free_q.pop_back();
            pthread_mutex_unlock(&p.m);

            const std::size_t n = std::min<std::size_t>(left, kBlock);
            const double t0 = now_s();
            const bool ok = p.disc->read(off, p.data[bi], n);
            const double dt = now_s() - t0;

            pthread_mutex_lock(&p.m);
            p.read_s += dt;
            if (!ok)
            {
                p.read_failed = true;
                p.bad = f->path;
                p.free_q.push_back(bi);
                pthread_cond_broadcast(&p.cv);
                pthread_mutex_unlock(&p.m);
                goto out;
            }
            p.size[bi] = n;
            p.full_q.push_back(bi);
            pthread_cond_broadcast(&p.cv);
            pthread_mutex_unlock(&p.m);
            off += n;
            left -= std::uint32_t(n);
        }
    }
out:
    pthread_mutex_lock(&p.m);
    p.reader_done = true;
    pthread_cond_broadcast(&p.cv);
    pthread_mutex_unlock(&p.m);
    return nullptr;
}

bool write_all(int fd, const std::uint8_t *data, std::size_t n)
{
    std::size_t at = 0;
    while (at < n)
    {
        const ssize_t w = write(fd, data + at, n - at);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return false;
        at += std::size_t(w);
    }
    return true;
}

bool protected_name(const std::string &p)
{
    std::string top = p.substr(0, p.find('/'));
    for (char &c : top)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return top == "eboot.bin" || top == "sce_sys" || top == "sce_module" || top == "recompstore.json";
}
} // namespace

/* ---- (4.0) A download saved: the store sends its bytes over a local connection, and they're written
 * here at the drive's full speed (a title's own writes are slowed after about a gigabyte). Only into
 * the store's own downloads folder. The connection's first line is the job's token. ---- */
int receive_job(const std::string &path, const std::string &job)
{
    const std::string own = kDir + "/downloads/";
    if (path.rfind(own, 0) != 0 || path.find('/', own.size()) != std::string::npos || path.size() <= own.size())
        return fail("The copier only saves the store's own downloads.");
    const unsigned long long offset = std::strtoull(field(job, "offset").c_str(), nullptr, 10);
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT, 0666);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0 || (unsigned long long)st.st_size < offset || ftruncate(fd, off_t(offset)) != 0 ||
        lseek(fd, off_t(offset), SEEK_SET) != off_t(offset))
    {
        const int err = errno;
        if (fd >= 0) close(fd);
        return fail("The download's file couldn't be opened (" + std::to_string(err) + ").");
    }
    chmod(path.c_str(), 0666);
    const int ls = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof sa;
    if (ls < 0 || bind(ls, reinterpret_cast<sockaddr *>(&sa), sizeof sa) != 0 || listen(ls, 2) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr *>(&sa), &len) != 0)
    {
        const int err = errno;
        if (ls >= 0) close(ls);
        close(fd);
        return fail("The copier couldn't wait for the download (" + std::to_string(err) + ").");
    }
    g_status.port = ntohs(sa.sin_port);
    g_status.phase = "ready";
    write_status(true);
    /* Each wait is a second at most, so the store can see it's alive and a stop is heard. */
    const auto ready = [](int s) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval t{1, 0};
        return select(s + 1, &r, nullptr, nullptr, &t) > 0;
    };
    int in = -1;
    const double t0 = now_s();
    while (in < 0 && now_s() - t0 < 20 && !cancelled())
    {
        if (!ready(ls)) continue;
        in = accept(ls, nullptr, nullptr);
        if (in < 0) continue;
        std::string line;
        char c = 0;
        while (line.size() < 64 && ready(in) && recv(in, &c, 1, 0) == 1 && c != '\n') line += c;
        if (c == '\n' && line == g_status.token) break;
        close(in); /* not the store */
        in = -1;
    }
    close(ls);
    if (in < 0)
    {
        close(fd);
        return fail("The store never sent the download.");
    }
    constexpr std::size_t kBuf = 8u << 20;
    std::uint8_t *buf = static_cast<std::uint8_t *>(std::malloc(kBuf));
    if (!buf)
    {
        close(in);
        close(fd);
        return fail("The copier couldn't get memory to save with.");
    }
    std::size_t have = 0;
    unsigned long long saved = 0;
    double write_s = 0;
    bool ok = true, end = false;
    g_status.phase = "receiving";
    while (ok && !end)
    {
        if (ready(in))
        {
            const ssize_t n = recv(in, buf + have, kBuf - have, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) end = true; /* all of it, or the store went: what came is kept */
            else have += std::size_t(n);
        }
        if (have == kBuf || (end && have))
        {
            const double w0 = now_s();
            ok = write_all(fd, buf, have);
            write_s += now_s() - w0;
            saved += have;
            have = 0;
        }
        g_status.done = offset + saved;
        write_status();
    }
    std::free(buf);
    if (close(fd) != 0) ok = false;
    g_status.seconds = now_s() - t0;
    if (!ok)
    {
        close(in);
        return fail("Your PS5 ran out of room while downloading.");
    }
    g_status.phase = "done";
    write_status(true);
    unlink((kJobDir + "/running").c_str());
    /* After the lock is gone: the store may send the next copier at once. */
#ifdef SO_NOSIGPIPE
    const int one = 1;
    setsockopt(in, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#ifdef MSG_NOSIGNAL
    (void)send(in, "ok", 2, MSG_NOSIGNAL);
#else
    (void)send(in, "ok", 2, 0);
#endif
    close(in);
    log_line("saved %llu MB of a download in %.1f s, writing %.1f s", saved >> 20, g_status.seconds, write_s);
    return 0;
}

/* ---- An install: the store's verified download unpacked into the game's folder,
 * by the same code the store uses (store_zip.cpp). -------------------------------- */
int unzip_job(const std::string &zip_path, const std::string &root, const std::string &job)
{
    /* keep0=, keep1=, ... (1.1.2): the player's own files in the game's folder, which an
     * update leaves alone. Names inside the folder, spelled plainly. app= (1.1.3): the game's
     * title ID; its folder in the zip is the one installed (zip::app_prefix). */
    std::vector<std::string> keep;
    for (int i = 0; i < 32; ++i)
    {
        const std::string k = field(job, ("keep" + std::to_string(i)).c_str());
        if (k.empty())
            break;
        if (k[0] == '/' || !recomp::zip::safe_name(k))
            return fail("The copier can't keep " + k + ".");
        keep.push_back(k);
    }
    /* Only the store's own downloads, into a game's folder. */
    const std::string downloads = kDir + "/downloads/";
    if (zip_path.rfind(downloads, 0) != 0 || zip_path.find("/../") != std::string::npos)
        return fail("The copier only unpacks the store's own downloads.");
#ifdef RECOMP_TEST_ROOT
    const bool game_folder = root.rfind(RECOMP_TEST_ROOT, 0) == 0;
#else
    const bool game_folder = root.rfind("/data/homebrew/", 0) == 0 || root.rfind("/mnt/", 0) == 0;
#endif
    if (!game_folder || root.find("/../") != std::string::npos)
        return fail("The copier only installs into a game's folder.");
    log_line("install started (pid %d): %s -> %s", int(getpid()), zip_path.c_str(), root.c_str());
    const double t0 = now_s();
    g_status.phase = "installing";
    write_status(true);
    std::string error;
    bool changed = false;
    std::size_t files = 0;
    const bool ok = recomp::zip::unpack(
        zip_path, root,
        [](const char *step, std::uint64_t done, std::uint64_t total) {
            g_status.phase = std::strncmp(step, "Checking", 8) == 0 ? "checking" : "installing";
            g_status.done = done;
            g_status.total = total;
            write_status();
        },
        [](const std::string &line) { log_line("%s", line.c_str()); }, [] { return cancelled(); }, error, changed,
        files, &keep, field(job, "app"));
    g_status.changed = changed ? 1 : 0;
    g_status.seconds = now_s() - t0;
    if (!ok)
        return fail(error);
    g_status.files = files;
    g_status.phase = "done";
    write_status(true);
    log_line("install done: %zu files in %.1f s", files, now_s() - t0);
    {
        /* (2.6.1) The folder as the copier sees it, beside the store's own view in its log: a
         * different device or inode there means the store's sandbox sees another folder. */
        const std::string parent = root.substr(0, root.find_last_of('/'));
        for (const std::string &p : {parent, root})
        {
            struct stat st;
            if (stat(p.c_str(), &st) == 0)
                log_line("install: %s as the copier sees it: mode %o uid %u dev %llu ino %llu", p.c_str(), unsigned(st.st_mode & 07777),
                         unsigned(st.st_uid), (unsigned long long)st.st_dev, (unsigned long long)st.st_ino);
        }
    }
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* kind "stfs": a Title Update or DLC package (an Xbox 360 content package) unpacked into
 * the folder the game reads it from. */
int stfs_job(const std::string &package, const std::string &target)
{
    log_line("package started (pid %d): %s -> %s", int(getpid()), package.c_str(), target.c_str());
    const double t0 = now_s();
    g_status.phase = "copying";
    write_status(true);
    std::string error;
    std::size_t files = 0;
    const bool ok = recomp::stfs::unpack(
        package, target,
        [](std::uint64_t done, std::uint64_t total) {
            g_status.phase = "copying";
            g_status.done = done;
            g_status.total = total;
            write_status();
        },
        [](const std::string &line) { log_line("%s", line.c_str()); }, [] { return cancelled(); }, error, files);
    g_status.seconds = now_s() - t0;
    if (!ok)
        return fail(error);
    g_status.files = files;
    g_status.phase = "done";
    write_status(true);
    log_line("package done: %zu files in %.1f s", files, now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* kind "copy": one file - a disc image the game reads as it is - into target, beside the
 * game: written as <name>.part, checked for its size, then renamed into place. */
int copy_job(const std::string &src, const std::string &target)
{
    log_line("copy started (pid %d): %s -> %s", int(getpid()), src.c_str(), target.c_str());
    struct stat st;
    if (stat(src.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
        return fail("Your file can't be read.");
    const std::string leaf = src.substr(src.find_last_of('/') + 1);
    if (leaf.empty() || leaf[0] == '.' || protected_name(leaf))
        return fail("The copier won't write " + leaf + " into the game's folder.");
    const std::string dst = target + "/" + leaf, part = dst + ".part";
    const unsigned long long total = (unsigned long long)st.st_size;
    const int in = open(src.c_str(), O_RDONLY);
    if (in < 0)
        return fail("Your file can't be read.");
    const int out = open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (out < 0)
    {
        close(in);
        return fail("The game's folder can't be written to.");
    }
    constexpr std::size_t kChunk = 8u << 20;
    std::uint8_t *buf = static_cast<std::uint8_t *>(std::malloc(kChunk));
    const double t0 = now_s();
    double last_log = t0;
    std::string error;
    unsigned long long done = 0;
    g_status.phase = "copying";
    g_status.total = total;
    write_status(true);
    while (buf && error.empty())
    {
        const ssize_t n = pread(in, buf, kChunk, off_t(done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            error = "Your file couldn't be read at " + std::to_string(done >> 20) + " MB. It may be incomplete.";
        if (n <= 0)
            break;
        if (!write_all(out, buf, std::size_t(n)))
            error = "Writing the file failed. Is the storage full?";
        done += (unsigned long long)n;
        g_status.done = done;
        g_status.seconds = now_s() - t0;
        write_status();
        if (now_s() - last_log > 5)
        {
            last_log = now_s();
            log_line("%llu MB of %llu MB in %.0f s", done >> 20, total >> 20, now_s() - t0);
        }
        if (cancelled())
            error = "Stopped.";
    }
    if (!buf)
        error = "The copier couldn't get memory to copy with.";
    std::free(buf);
    close(in);
    if (close(out) != 0 && error.empty())
        error = "Writing the file failed. Is the storage full?";
    struct stat ds;
    if (error.empty() && (done != total || rename(part.c_str(), dst.c_str()) != 0 || stat(dst.c_str(), &ds) != 0 ||
                          (unsigned long long)ds.st_size != total))
        error = "The file didn't copy whole. Set it up again.";
    if (!error.empty())
    {
        unlink(part.c_str());
        return fail(error);
    }
    chmod(dst.c_str(), 0777);
    g_status.seconds = now_s() - t0;
    g_status.done = total;
    g_status.files = 1;
    g_status.phase = "done";
    write_status(true);
    log_line("copy done: %llu MB in %.1f s", total >> 20, now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* Acting as a folder's owner, to delete a folder a game made for itself alone (its user,
 * mode 0700): on the PS5 root with every capability is refused those, and their owner
 * isn't (seen on the console with RecompStore-PermTest.elf: as started, as root with
 * every capability and with three other auth IDs, Dusklight's userdata refused listing
 * and writing; as its owner, uid 1 and gid 0 with every capability, it listed, made a
 * file and removed it). Exactly that is done here: uid, ruid and svuid the owner's, rgid
 * and svgid its group, every capability; and with nullptr, everything put back. */
#ifdef __PROSPERO__
#include <ps5/kernel.h>
static struct StartCreds
{
    bool saved = false;
    uid_t uid = 0, ruid = 0, svuid = 0;
    gid_t rgid = 0, svgid = 0;
    std::uint8_t caps[16] = {};
} g_start;

static bool act_as(const recomp::fs::Who *who)
{
    const pid_t pid = getpid();
    if (!g_start.saved)
    {
        if (!who) return true; /* never changed */
        g_start.uid = kernel_get_ucred_uid(pid);
        g_start.ruid = kernel_get_ucred_ruid(pid);
        g_start.svuid = kernel_get_ucred_svuid(pid);
        g_start.rgid = kernel_get_ucred_rgid(pid);
        g_start.svgid = kernel_get_ucred_svgid(pid);
        if (kernel_get_ucred_caps(pid, g_start.caps) != 0) return false;
        g_start.saved = true;
    }
    if (!who)
        return (kernel_set_ucred_uid(pid, g_start.uid) | kernel_set_ucred_ruid(pid, g_start.ruid) |
                kernel_set_ucred_svuid(pid, g_start.svuid) | kernel_set_ucred_rgid(pid, g_start.rgid) |
                kernel_set_ucred_svgid(pid, g_start.svgid) | kernel_set_ucred_caps(pid, g_start.caps)) == 0;
    static const std::uint8_t all[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                         0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    return (kernel_set_ucred_uid(pid, uid_t(who->uid)) | kernel_set_ucred_ruid(pid, uid_t(who->uid)) |
            kernel_set_ucred_svuid(pid, uid_t(who->uid)) | kernel_set_ucred_rgid(pid, gid_t(who->gid)) |
            kernel_set_ucred_svgid(pid, gid_t(who->gid)) | kernel_set_ucred_caps(pid, all)) == 0;
}
#else
/* The desktop tests: a stand-in (test/private.so) that refuses a folder to anyone but its
 * owner takes the uid acted as. */
extern "C" __attribute__((weak)) int recomp_test_act_as(int uid);
static bool act_as(const recomp::fs::Who *who)
{
    return recomp_test_act_as && recomp_test_act_as(who ? int(who->uid) : -1) == 0;
}
#endif

/* kind "delete": a game's folder and the game files set up for it elsewhere (path0=,
 * path1=, ... in the job), each only if it's somewhere a game's files can be. Done here
 * because these files were written by this copier, and checked afterwards: a path that
 * is still there is a failure, never "deleted". */
int delete_job(const std::string &job)
{
#ifdef RECOMP_TEST_ROOT
    const std::string root = RECOMP_TEST_ROOT;
#else
    const std::string root = "/data/";
#endif
    std::vector<std::string> paths;
    for (int i = 0; i < 16; ++i)
    {
        const std::string key = "path" + std::to_string(i);
        const std::string p = field(job, key.c_str());
        if (p.empty())
            break;
        if (!recomp::fs::deletable(p, kDir, root))
            return fail("The copier won't delete " + p + ".");
        paths.push_back(p);
    }
    if (paths.empty())
        return fail("Nothing to delete.");
    /* keep0=, keep1=, ...: a game's saves, which stay (1.0.6). Only paths inside one being
     * deleted mean anything; spelled as plainly as the paths themselves. */
    std::vector<std::string> keep;
    for (int i = 0; i < 16; ++i)
    {
        const std::string key = "keep" + std::to_string(i);
        const std::string k = field(job, key.c_str());
        if (k.empty())
            break;
        /* Every part a name: none empty, "." or ".." (so "userdata/." can't stand for the folder). */
        bool inside = false, plain = k[0] == '/';
        for (std::size_t at = 1; plain && at <= k.size();)
        {
            std::size_t end = k.find('/', at);
            if (end == std::string::npos) end = k.size();
            const std::string part = k.substr(at, end - at);
            plain = !part.empty() && part != "." && part != "..";
            at = end + 1;
        }
        for (const char ch : k)
            plain = plain && static_cast<unsigned char>(ch) >= 0x20 && ch != 0x7F && ch != '\\';
        for (const std::string &p : paths)
            inside = inside || k.rfind(p + "/", 0) == 0;
        if (!inside || !plain)
            return fail("The copier can't keep " + k + ".");
        keep.push_back(k);
    }
    if (cancelled())
    {
        log_line("the store took this delete over before the copier started; leaving it to the store");
        unlink((kJobDir + "/running").c_str());
        return 0;
    }
    log_line("delete started (pid %d): %s%s", int(getpid()), paths[0].c_str(),
             paths.size() > 1 ? (" and " + std::to_string(paths.size() - 1) + " more").c_str() : "");
    const double t0 = now_s();
    g_status.phase = "deleting";
    write_status(true);
    std::size_t files = 0;
    /* The game files first and the game's own folder (path0) last, so a delete that stops
     * part way leaves the game showing as installed, with Delete there to press again. */
    for (std::size_t k = 0; k < paths.size(); ++k)
    {
        const std::size_t i = (k + 1) % paths.size();
        const std::string &p = paths[i];
        std::size_t n = 0;
        std::string bad;
        int err = 0;
        const bool ok = recomp::fs::remove_tree(
            p, n, bad, err,
            [&](std::size_t so_far) {
                g_status.done = files + so_far;
                write_status();
            },
            act_as, [](const std::string &line) { log_line("%s", line.c_str()); }, &keep);
        files += n;
        if (!ok)
        {
            g_status.files = files;
            const char *why = err == EACCES || err == EPERM ? "the console refused" : err == EBUSY ? "it's in use" : "error";
            return fail(bad + " couldn't be deleted (" + why + ", error " + std::to_string(err) + ").");
        }
        /* A folder holding a kept save is still there, emptied of the rest: the game's own
         * folder then counts as deleted once what makes it a game has gone. */
        const bool held = recomp::fs::holds(p, keep);
        if (!held && !recomp::fs::gone(p))
            return fail(p + " is still there after deleting it.");
        if (held && i == 0 && (!recomp::fs::gone(p + "/eboot.bin") || !recomp::fs::gone(p + "/sce_sys")))
            return fail(p + "/eboot.bin is still there after deleting it.");
        log_line("deleted %s: %zu files", p.c_str(), n);
        if (i > 0 && !held) /* the game files' folders: their empty parents too, never the homebrew folder's */
            recomp::fs::remove_empty_parents(p, [](const std::string &up) { log_line("removed the empty folder %s", up.c_str()); });
    }
    g_status.files = files;
    g_status.done = files;
    g_status.seconds = now_s() - t0;
    g_status.phase = "done";
    write_status(true);
    log_line("delete done: %zu files in %.1f s", files, now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}


/* (2.2) A folder directly inside a homebrew folder the store knows (the console's, the M.2
 * SSD's, extended storage's, a USB drive's), never RecompStore's own: what kind "tree" copies
 * from and to. */
bool homebrew_child(const std::string &p)
{
#ifdef RECOMP_TEST_ROOT
    std::vector<std::string> roots{std::string(RECOMP_TEST_ROOT) + "homebrew", std::string(RECOMP_TEST_ROOT) + "usb0/homebrew"};
#else
    std::vector<std::string> roots{"/data/homebrew", "/mnt/ext0/homebrew", "/mnt/ext1/homebrew"};
    for (int i = 0; i < 8; ++i) roots.push_back("/mnt/usb" + std::to_string(i) + "/homebrew");
#endif
    const std::size_t slash = p.find_last_of('/');
    if (slash == std::string::npos) return false;
    const std::string root = p.substr(0, slash), leaf = p.substr(slash + 1);
    if (std::find(roots.begin(), roots.end(), root) == roots.end()) return false;
    if (leaf.empty() || leaf[0] == '.' || leaf == "PPSA92000") return false;
    for (const char ch : leaf)
        if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7F || ch == '\\') return false;
    return true;
}

/* kind "tree" (2.2): an app's folder copied whole to a new folder in another homebrew folder,
 * then checked (every file there at its size). What was copied goes again if it fails, so the
 * app is only ever whole in one place or the other. The store deletes the old folder after. */
int tree_job(const std::string &from, const std::string &to)
{
    if (!homebrew_child(from) || !homebrew_child(to) || from == to)
        return fail("The copier only moves an app's folder from one homebrew folder to another.");
    if (exists(to))
        return fail(to + " is there already.");
    if (!exists(from + "/eboot.bin"))
        return fail(from + " isn't an app's folder (it has no eboot.bin).");
    log_line("move started (pid %d): %s -> %s", int(getpid()), from.c_str(), to.c_str());
    const double t0 = now_s();
    std::uint64_t total = 0;
    std::size_t nfiles = 0;
    recomp::fs::tree_size(from, total, nfiles, act_as);
    g_status.phase = "copying";
    g_status.total = total;
    write_status(true);
    std::uint64_t bytes = 0;
    std::size_t files = 0;
    std::string bad;
    int err = 0;
    double last_log = t0;
    const bool ok = recomp::fs::copy_tree(
        from, to, bytes, files, bad, err,
        [&](std::uint64_t so_far) {
            g_status.done = so_far;
            g_status.seconds = now_s() - t0;
            write_status();
            if (now_s() - last_log > 5)
            {
                last_log = now_s();
                log_line("%llu MB of %llu MB in %.0f s", (unsigned long long)(so_far >> 20), (unsigned long long)(total >> 20), now_s() - t0);
            }
            return !cancelled();
        },
        act_as, [](const std::string &line) { log_line("%s", line.c_str()); });
    auto undo = [&](const std::string &why) {
        std::size_t n = 0;
        std::string b;
        int e = 0;
        if (!recomp::fs::remove_tree(to, n, b, e, {}, act_as) || !recomp::fs::gone(to))
            log_line("the half copy at %s couldn't be removed (%s, error %d)", to.c_str(), b.c_str(), e);
        return fail(why);
    };
    if (!ok)
    {
        const char *why = err == ENOSPC ? "the drive is full" : err == ECANCELED ? "stopped" : err == EACCES || err == EPERM ? "the console refused" : "error";
        return undo(bad + " couldn't be copied (" + why + ", error " + std::to_string(err) + "). Nothing was moved.");
    }
    g_status.phase = "checking";
    g_status.done = total;
    write_status(true);
    sync();
    if (!recomp::fs::same_tree(from, to, bad, act_as))
        return undo(bad + " didn't copy whole. Nothing was moved.");
    g_status.files = files;
    g_status.seconds = now_s() - t0;
    g_status.phase = "done";
    write_status(true);
    log_line("move: copied %zu files, %llu MB in %.1f s, all checked", files, (unsigned long long)(bytes >> 20), now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* kind "folder" (2.6): a folder of the player's own (image=, a game's data folder from a PC,
 * on a drive or the console) copied with everything in it into a game's folder (target=), which
 * may have files already: those stay as they are (the port's own settings), so a stopped copy
 * carries on when it's set up again. Never the port's own eboot.bin, sce_sys or sce_module. */
int folder_job(const std::string &from, const std::string &to)
{
#ifdef RECOMP_TEST_ROOT
    const bool where = from.rfind(RECOMP_TEST_ROOT, 0) == 0;
#else
    const bool where = from.rfind("/data/", 0) == 0 || from.rfind("/mnt/", 0) == 0;
#endif
    if (!where || from.find("/../") != std::string::npos || from.find("/./") != std::string::npos || from.find("//") != std::string::npos)
        return fail("Your folder isn't somewhere the copier reads from.");
    if (from == to || to.rfind(from + "/", 0) == 0 || from.rfind(to + "/", 0) == 0)
        return fail("Your folder and the game's folder are the same place.");
    log_line("folder started (pid %d): %s -> %s", int(getpid()), from.c_str(), to.c_str());
    const double t0 = now_s();
    std::uint64_t total = 0;
    std::size_t nfiles = 0;
    recomp::fs::tree_size(from, total, nfiles, act_as);
    g_status.phase = "copying";
    g_status.total = total;
    write_status(true);
    std::uint64_t bytes = 0;
    std::size_t files = 0, skipped = 0;
    std::string bad;
    int err = 0;
    double last_log = t0;
    const bool ok = recomp::fs::merge_tree(
        from, to, bytes, files, skipped, bad, err,
        [&](std::uint64_t so_far) {
            g_status.done = so_far;
            g_status.seconds = now_s() - t0;
            write_status();
            if (now_s() - last_log > 5)
            {
                last_log = now_s();
                log_line("%llu MB of %llu MB in %.0f s", (unsigned long long)(so_far >> 20), (unsigned long long)(total >> 20), now_s() - t0);
            }
            return !cancelled();
        },
        [](const std::string &rel) { return protected_name(rel); }, act_as, [](const std::string &line) { log_line("%s", line.c_str()); });
    if (!ok)
    {
        const char *why = err == ENOSPC ? "the drive is full" : err == ECANCELED ? "stopped" : err == EACCES || err == EPERM ? "the console refused" : "error";
        return fail(bad + " couldn't be copied (" + why + ", error " + std::to_string(err) + "). Set it up again to carry on.");
    }
    sync();
    g_status.files = files;
    g_status.skipped = skipped;
    g_status.done = total;
    g_status.seconds = now_s() - t0;
    g_status.phase = "done";
    write_status(true);
    log_line("folder: copied %zu files (%llu MB), %zu there already, in %.1f s", files, (unsigned long long)(bytes >> 20), skipped, now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* (2.3.0) A save path the store hands over: absolute, under /data/ or a drive, spelled plainly. */
bool save_path_ok(const std::string &p)
{
#ifdef RECOMP_TEST_ROOT
    const bool where = p.rfind(RECOMP_TEST_ROOT, 0) == 0 || p.rfind("/mnt/usb", 0) == 0;
#else
    const bool where = p.rfind("/data/", 0) == 0 || p.rfind("/mnt/", 0) == 0;
#endif
    if (!where || p.find("/../") != std::string::npos || p.find("/./") != std::string::npos || p.find("//") != std::string::npos || p.back() == '/')
        return false;
    for (const char c : p)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F || c == '\\') return false;
    return true;
}

std::vector<recomp::backup::Save> job_saves(const std::string &job, std::string &bad)
{
    std::vector<recomp::backup::Save> out;
    for (int i = 0; i < 16; ++i)
    {
        const std::string path = field(job, ("save" + std::to_string(i)).c_str());
        if (path.empty()) break;
        recomp::backup::Save s;
        s.path = path;
        s.as = field(job, ("as" + std::to_string(i)).c_str());
        s.dir = field(job, ("dir" + std::to_string(i)).c_str()) != "0";
        if (!save_path_ok(path) || s.as.empty() || !recomp::zip::safe_name(s.as))
        {
            bad = path;
            return {};
        }
        out.push_back(s);
    }
    return out;
}

bool usb_backups_dir(const std::string &p)
{
    return p.rfind("/mnt/usb", 0) == 0 && p.find("/RecompStore Backups/") != std::string::npos && p.find("..") == std::string::npos;
}

auto backup_progress = [](const char *, std::uint64_t done, std::uint64_t total) {
    g_status.done = done;
    g_status.total = total;
    write_status();
};
auto backup_log = [](const std::string &line) { log_line("%s", line.c_str()); };

/* kind "backup" (2.3.0): the saves into target, a zip in the store's backups folder. */
int backup_job(const std::string &target, const std::string &job)
{
    const std::string root = kDir + "/backups/";
    if (target.rfind(root, 0) != 0 || target.find("..") != std::string::npos || target.size() < root.size() + 6 ||
        target.compare(target.size() - 4, 4, ".zip") != 0)
        return fail("The copier only writes backups into the store's backups folder.");
    const std::string mpath = field(job, "manifest"), usb = field(job, "usb");
    std::string manifest, bad;
    if (mpath != kJobDir + "/backup-manifest.json" || !read_text(mpath, manifest) || manifest.empty() || manifest.size() > 65536)
        return fail("The backup's list of saves is missing.");
    if (!usb.empty() && !usb_backups_dir(usb)) return fail("The copier only copies backups to a USB drive's RecompStore Backups.");
    const std::vector<recomp::backup::Save> saves = job_saves(job, bad);
    if (saves.empty()) return fail(bad.empty() ? std::string("There were no saves to back up.") : "A save's place isn't right: " + bad);
    log_line("backup started (pid %d): %zu save place(s) -> %s", int(getpid()), saves.size(), target.c_str());
    const double t0 = now_s();
    g_status.phase = "backingup";
    write_status(true);
    std::string why;
    std::size_t files = 0;
    std::uint64_t bytes = 0;
    if (!recomp::backup::make(target, manifest, saves, act_as, backup_progress, backup_log, why, files, bytes)) return fail(why);
    if (!usb.empty() && !recomp::backup::copy_checked(target, usb, backup_log, why))
        return fail("Your saves were backed up on the console, but not to the USB drive: " + why);
    g_status.files = files;
    g_status.seconds = now_s() - t0;
    g_status.phase = "done";
    write_status(true);
    log_line("backup done: %zu files, %llu KB in %.1f s, read back and checked", files, (unsigned long long)(bytes >> 10), now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

/* kind "restore" (2.3.0): a backup zip's saves put back where they belong. */
int restore_job(const std::string &zip, const std::string &target, const std::string &job)
{
    const std::string root = kDir + "/backups/";
    if ((zip.rfind(root, 0) != 0 && !usb_backups_dir(zip)) || zip.find("..") != std::string::npos || zip.size() < 5 ||
        zip.compare(zip.size() - 4, 4, ".zip") != 0)
        return fail("The copier only restores the store's own backups.");
    std::string bad;
    const std::vector<recomp::backup::Save> saves = job_saves(job, bad);
    if (saves.empty()) return fail(bad.empty() ? std::string("There were no saves to restore.") : "A save's place isn't right: " + bad);
    for (const recomp::backup::Save &s : saves)
        if (s.path.rfind(target + "/", 0) != 0 && s.path.rfind("/data/", 0) != 0
#ifdef RECOMP_TEST_ROOT
            && s.path.rfind(RECOMP_TEST_ROOT, 0) != 0
#endif
        )
            return fail("A save's place isn't the game's: " + s.path);
    log_line("restore started (pid %d): %s -> %zu save place(s)", int(getpid()), zip.c_str(), saves.size());
    const double t0 = now_s();
    g_status.phase = "restoring";
    write_status(true);
    std::string manifest, why;
    std::vector<recomp::zip::Entry> entries;
    if (!recomp::backup::check(zip, manifest, entries, backup_progress, why)) return fail("That backup can't be used: " + why + ".");
    std::size_t files = 0;
    if (!recomp::backup::restore(zip, entries, saves, act_as, backup_progress, backup_log, why, files))
        return fail(why + " Your saves are as they were.");
    g_status.files = files;
    g_status.seconds = now_s() - t0;
    g_status.phase = "done";
    write_status(true);
    log_line("restore done: %zu files in %.1f s, checked", files, now_s() - t0);
    unlink((kJobDir + "/running").c_str());
    return 0;
}

int main()
{
    make_dirs(kDir + "/logs");
    std::string job;
    if (!read_text(kJobDir + "/job.txt", job))
    {
        log_line("no job in %s", kJobDir.c_str());
        return 1;
    }
    g_status.token = field(job, "token");
    const std::string kind = field(job, "kind").empty() ? std::string("setup") : field(job, "kind");
    const std::string image = field(job, "image"), target = field(job, "target");
    if (cancelled())
    {
        log_line("the store took this setup over before the copier started; leaving it to the store");
        return 0;
    }

    /* One copier at a time: a second one leaves the first to it. */
    const std::string lock = kJobDir + "/running";
    int lfd = open(lock.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (lfd < 0)
    {
        struct stat st;
        const bool stale = stat((kJobDir + "/status.txt").c_str(), &st) != 0 || std::time(nullptr) - st.st_mtime > 20;
        if (!stale)
        {
            log_line("another copier is already working; this one leaves it to that");
            return 1;
        }
        unlink(lock.c_str());
        lfd = open(lock.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    }
    if (lfd >= 0)
    {
        char pid[32];
        const int n = std::snprintf(pid, sizeof pid, "%d\n", int(getpid()));
        write_all(lfd, reinterpret_cast<const std::uint8_t *>(pid), std::size_t(n));
        close(lfd);
    }
    write_status(true);

    /* Only into a game's folder on the console's storage or a drive. */
#ifdef RECOMP_TEST_ROOT
    const bool allowed_root = target.rfind(RECOMP_TEST_ROOT, 0) == 0; /* the desktop test only */
#else
    const bool allowed_root = target.rfind("/data/", 0) == 0 || target.rfind("/mnt/", 0) == 0;
#endif
    /* (2.3.0) A backup's target is its zip in the store's own backups folder (backup_job checks). */
    if (kind != "backup" && (target.size() < 8 || !allowed_root ||
        target.find("/../") != std::string::npos || target.find("/./") != std::string::npos))
        return fail("The game's folder isn't somewhere the store sets games up.");
    if (kind == "unzip")
        return unzip_job(image, target, job);
    if (kind == "receive")
        return receive_job(target, job); /* (4.0) */
    if (kind == "stfs")
        return stfs_job(image, target);
    if (kind == "delete")
        return delete_job(job);
    if (kind == "copy")
        return copy_job(image, target);
    if (kind == "tree")
        return tree_job(image, target);
    if (kind == "folder")
        return folder_job(image, target); /* (2.6) */
    if (kind == "backup")
        return backup_job(target, job); /* (2.3.0) */
    if (kind == "restore")
        return restore_job(image, target, job);
    if (kind != "setup")
        return fail("The copier doesn't know the job \"" + kind + "\".");
    log_line("started (pid %d): %s -> %s", int(getpid()), image.c_str(), target.c_str());

    recomp::Disc disc;
    std::string err;
    g_status.phase = "reading";
    write_status(true);
    if (!disc.open(image, err))
        return fail(err);
    /* An Xbox 360 game disc has default.xex, an original Xbox one default.xbe (1.1.1). The
     * store has checked the disc against its slot already. */
    if (!disc.find("default.xex") && !disc.find("default.xbe"))
        return fail("This disc image has no default.xex or default.xbe: it isn't a game disc, or it's the wrong one.");

    /* only0=, only1=, ... (1.1.2): the part of the disc the game needs ("DBZ3"), each copied
     * with its path on the disc. None: the whole disc. */
    std::vector<std::string> only;
    for (int i = 0; i < 16; ++i)
    {
        const std::string o = field(job, ("only" + std::to_string(i)).c_str());
        if (o.empty())
            break;
        if (o[0] == '/' || !recomp::zip::safe_name(o))
            return fail("The copier can't take " + o + " from the disc.");
        only.push_back(o);
    }
    std::vector<const recomp::DiscFile *> order, todo;
    unsigned long long total = 0, done = 0;
    for (const recomp::DiscFile &f : disc.files())
        if (!f.is_dir && !protected_name(f.path) && (only.empty() || recomp::zip::kept(f.path, only)))
        {
            order.push_back(&f);
            total += f.size;
        }
    std::sort(order.begin(), order.end(),
              [](const recomp::DiscFile *x, const recomp::DiscFile *y) { return x->sector < y->sector; });
    for (const recomp::DiscFile *f : order)
    {
        struct stat st;
        if (stat((target + "/" + f->path).c_str(), &st) == 0 && (unsigned long long)st.st_size == f->size)
            done += f->size; /* already there: a stopped setup carries on */
        else
            todo.push_back(f);
    }
    g_status.total = total;
    g_status.done = done;
    g_status.phase = "copying";
    write_status(true);
    log_line("%zu files, %llu MB, %llu MB still to copy", order.size(), total >> 20, (total - done) >> 20);

    Pipe pipe;
    for (int i = 0; i < kBlocks; ++i)
    {
        pipe.data[i] = static_cast<std::uint8_t *>(std::malloc(kBlock));
        if (!pipe.data[i])
            return fail("The copier couldn't get memory to copy with.");
        pipe.free_q.push_back(i);
    }
    pipe.disc = &disc;
    pipe.files = &todo;
    pthread_t reader;
    if (pthread_create(&reader, nullptr, reader_main, &pipe) != 0)
        return fail("The copier couldn't start reading.");

    const double t_start = now_s();
    double write_s = 0, last_log = t_start;
    unsigned long long copied = 0;
    std::string error;
    std::set<std::string> made;
    for (const recomp::DiscFile *f : todo)
    {
        const std::string dst = target + "/" + f->path;
        const std::string dir = dst.substr(0, dst.find_last_of('/'));
        if (made.insert(dir).second)
            make_dirs(dir);
        const int fd = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0777);
        if (fd < 0)
        {
            error = "Couldn't create " + f->path + ".";
            break;
        }
        std::uint32_t left = f->size;
        bool ok = true;
        while (left && ok)
        {
            pthread_mutex_lock(&pipe.m);
            while (pipe.full_q.empty() && !pipe.read_failed && !pipe.reader_done)
                pthread_cond_wait(&pipe.cv, &pipe.m);
            if (pipe.full_q.empty())
            {
                error = "The disc image couldn't be read at " + (pipe.bad.empty() ? f->path : pipe.bad) + ". It may be incomplete.";
                pthread_mutex_unlock(&pipe.m);
                ok = false;
                break;
            }
            const int bi = pipe.full_q.front();
            pipe.full_q.erase(pipe.full_q.begin());
            const std::size_t n = pipe.size[bi];
            pthread_mutex_unlock(&pipe.m);

            const double w0 = now_s();
#ifdef RECOMP_TEST_SLOW
            usleep(RECOMP_TEST_SLOW); /* the desktop test only: a slow drive */
#endif
            if (!write_all(fd, pipe.data[bi], n))
            {
                error = "Writing " + f->path + " failed. Is the storage full?";
                ok = false;
            }
            write_s += now_s() - w0;

            pthread_mutex_lock(&pipe.m);
            pipe.free_q.push_back(bi);
            pthread_cond_broadcast(&pipe.cv);
            pthread_mutex_unlock(&pipe.m);
            if (!ok)
                break;
            left -= std::uint32_t(n);
            done += n;
            copied += n;
            g_status.done = done;
            g_status.seconds = now_s() - t_start;
            write_status();
            const double t = now_s();
            if (t - last_log > 5)
            {
                last_log = t;
                log_line("%llu MB in %.0f s (%.1f MB/s); reading %.1f s, writing %.1f s", copied >> 20, t - t_start,
                         double(copied) / 1048576.0 / (t - t_start), pipe.read_s, write_s);
            }
            if (cancelled())
            {
                error = "Stopped.";
                ok = false;
            }
        }
        close(fd);
        if (!ok)
        {
            unlink(dst.c_str()); /* half a file: copied again next time */
            break;
        }
        chmod(dst.c_str(), 0777);
        if (!error.empty())
            break;
    }
    pthread_mutex_lock(&pipe.m);
    pipe.stop = true;
    pthread_cond_broadcast(&pipe.cv);
    pthread_mutex_unlock(&pipe.m);
    pthread_join(reader, nullptr);
    for (int i = 0; i < kBlocks; ++i)
        std::free(pipe.data[i]);
    if (!error.empty())
        return fail(error);

    /* Every file there at its size. */
    g_status.phase = "checking";
    write_status(true);
    sync();
    for (const recomp::DiscFile *f : order)
    {
        struct stat st;
        if (stat((target + "/" + f->path).c_str(), &st) != 0 || (unsigned long long)st.st_size != f->size)
            return fail(f->path + " didn't copy whole. Set up again to finish it.");
    }
    const double secs = now_s() - t_start;
    g_status.seconds = secs;
    g_status.done = total;
    g_status.phase = "done";
    write_status(true);
    log_line("done: copied %llu MB in %.1f s (%.1f MB/s); reading %.1f s, writing %.1f s", copied >> 20, secs,
             secs > 0 ? double(copied) / 1048576.0 / secs : 0.0, pipe.read_s, write_s);
    unlink(lock.c_str());
    return 0;
}
