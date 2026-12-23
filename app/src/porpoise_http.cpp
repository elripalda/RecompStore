/* Porpoise - HTTPS through the console's own libSceNet / libSceSsl / libSceHttp2.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The way the payload SDK's http2_get sample and PS5SX2's cover fetcher
 * (ps5/frontend/fe_ps5.cpp) use these libraries. */
#include "porpoise_http.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <new>

#include "trace.hpp"

extern "C"
{
    int sceNetInit(void);
    int sceNetPoolCreate(const char *name, int size, int flags);
    int sceNetPoolDestroy(int pool);
    int sceSslInit(std::size_t pool_size);
    int sceSslTerm(int ctx);
    int sceHttp2Init(int net_pool, int ssl_ctx, std::size_t pool_size, int max_requests);
    int sceHttp2Term(int ctx);
    int sceHttp2CreateTemplate(int ctx, const char *user_agent, int http_version, int auto_proxy);
    int sceHttp2DeleteTemplate(int tmpl);
    int sceHttp2CreateRequestWithURL(int tmpl, const char *method, const char *url, std::uint64_t content_length);
    int sceHttp2DeleteRequest(int req);
    int sceHttp2SendRequest(int req, const void *data, std::size_t size);
    int sceHttp2GetStatusCode(int req, int *status);
    int sceHttp2ReadData(int req, void *data, std::size_t size);
    int sceHttp2SetResolveTimeOut(int id, std::uint32_t usec);
    int sceHttp2SetConnectTimeOut(int id, std::uint32_t usec);
    int sceHttp2SetSendTimeOut(int id, std::uint32_t usec);
    int sceHttp2SetRecvTimeOut(int id, std::uint32_t usec);
    int sceHttp2SetTimeOut(int id, std::uint32_t usec);
    int sceHttp2SetAutoRedirect(int id, int enable);
    int sceHttp2AddRequestHeader(int id, const char *name, const char *value, std::uint32_t mode);
    int sceNetCtlInit(void);
    void sceNetCtlTerm(void);
    int sceNetCtlGetState(int *state);
}

namespace porpoise::http
{
namespace
{
/* (RecompStore 4.0) One set of the console's network libraries, shared by every session, and up to
 * four requests at once. Up to 3.0.1 each session set them all up for itself and only one could at a
 * time, so a download stopped each time a picture, the patch notes or a phone wanted the network, and
 * was set up again afterwards. Measured on a console (cobanov/PS5LM's changelog):
 * - more than four requests, or a pool over 512 KB, is refused (0x817b121c);
 * - templates made on several threads at the same moment crash the app: one at a time, under the lock;
 * - a read comes back about twice a second, whatever was asked for: 256 KB reads gave 0.65 MB/s,
 *   4 MB ones 3 to 6 MB/s, and two requests at once 7 to 10.
 * Should the bigger set-up be refused, the one from before is used: one request at a time. */
struct Net
{
    std::mutex m;
    std::condition_variable turn;
    int pool = -1, ssl = -1, ctx = -1;
    bool netctl = false;
    int users = 0;      /* sessions open now */
    int slots = 1;      /* requests at once */
    bool stale = false; /* a request failed on it: made again once nobody uses it */
    double last_use = 0;
    int busy = 0;
    unsigned head = 0, tail = 0; /* whose turn it is: first come, first served */
};
Net &net()
{
    static Net *n = new Net; /* never destroyed: a thread may still use it as the app closes */
    return *n;
}
std::atomic<int> g_waiting{0};

constexpr std::size_t kRead = 4u << 20;

double now_s()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return double(t.tv_sec) + double(t.tv_nsec) / 1e9;
}

/* (with the lock held, and nobody using it) */
void net_down(Net &n)
{
    if (n.ctx >= 0) sceHttp2Term(n.ctx);
    if (n.ssl >= 0) sceSslTerm(n.ssl);
    if (n.pool >= 0) sceNetPoolDestroy(n.pool);
    if (n.netctl) sceNetCtlTerm();
    n.ctx = n.ssl = n.pool = -1;
    n.netctl = n.stale = false;
}

bool net_up(Net &n, const char *name)
{
    struct Size { int pool; std::size_t ssl, http; int requests; };
    for (const Size &z : {Size{128 * 1024, 512 * 1024, 512 * 1024, 4}, Size{64 * 1024, 256 * 1024, 256 * 1024, 1}})
    {
        n.pool = sceNetPoolCreate(name, z.pool, 0);
        n.ssl = n.pool >= 0 ? sceSslInit(z.ssl) : -1;
        n.ctx = n.ssl >= 0 ? sceHttp2Init(n.pool, n.ssl, z.http, z.requests) : -1;
        char line[160];
        std::snprintf(line, sizeof line, "%s: https pool %#x ssl %#x http2 %#x, %d at once", name, unsigned(n.pool), unsigned(n.ssl),
                      unsigned(n.ctx), z.requests);
        ps5::debug::mark(line);
        if (n.ctx >= 0)
        {
            n.slots = z.requests;
            return true;
        }
        if (n.ssl >= 0) sceSslTerm(n.ssl);
        if (n.pool >= 0) sceNetPoolDestroy(n.pool);
        n.ssl = n.pool = -1;
    }
    return false;
}

/* A request's place among the ones the library takes at once. */
struct Turn
{
    Turn()
    {
        Net &n = net();
        std::unique_lock<std::mutex> l(n.m);
        const unsigned me = n.tail++;
        const auto mine = [&] { return n.head == me && n.busy < n.slots; };
        if (!mine())
        {
            ++g_waiting;
            n.turn.wait(l, mine);
            --g_waiting;
        }
        ++n.head;
        ++n.busy;
        n.turn.notify_all();
    }
    ~Turn()
    {
        Net &n = net();
        {
            std::lock_guard<std::mutex> l(n.m);
            --n.busy;
        }
        n.turn.notify_all();
    }
};
} // namespace

bool Session::others_waiting() { return g_waiting.load() > 0; }

int Session::at_once()
{
    Net &n = net();
    std::lock_guard<std::mutex> l(n.m);
    return n.slots;
}

bool Session::init()
{
    if (tmpl_ >= 0) return true;
    offline_ = failed_ = false;
    Net &n = net();
    std::lock_guard<std::mutex> l(n.m);
    /* Fresh after a failure, and after a while of nothing: rest mode closes the connections it kept. */
    if (n.users == 0 && n.ctx >= 0 && (n.stale || now_s() - n.last_use > 30)) net_down(n);
    if (!n.netctl) n.netctl = sceNetCtlInit() == 0;
    int state[4] = {-1, 0, 0, 0};
    const int gs = sceNetCtlGetState(state);
    if (gs == 0 && state[0] >= 0 && state[0] < 3)
    {
        ps5::debug::mark((std::string(name_) + ": the console is not online").c_str());
        offline_ = true;
        if (n.users == 0) net_down(n);
        return false;
    }
    if (n.ctx < 0)
    {
        (void)sceNetInit(); /* an error only means it is up already */
        if (!net_up(n, name_)) return false;
    }
    tmpl_ = sceHttp2CreateTemplate(n.ctx, agent_, 3, 1);
    if (tmpl_ < 0)
    {
        last_error_ = tmpl_;
        n.stale = true;
        if (n.users == 0) net_down(n);
        return false;
    }
    ++n.users;
    n.last_use = now_s();
    return true;
}

void Session::term()
{
    if (tmpl_ < 0) return;
    Net &n = net();
    std::lock_guard<std::mutex> l(n.m);
    sceHttp2DeleteTemplate(tmpl_);
    tmpl_ = -1;
    if (failed_) n.stale = true;
    failed_ = false;
    n.last_use = now_s();
    if (--n.users == 0 && n.stale) net_down(n);
}

/* One request, from its turn to the end of its answer. want says which statuses' answers are read;
 * read_size is what each read asks for. */
int Session::run(const Ask &a, const std::function<bool(int)> &want,
                 const std::function<bool(const std::uint8_t *, std::size_t)> &sink)
{
    if (tmpl_ < 0) return -1;
    last_error_ = 0;
    Turn turn;
    int req = -1;
    {
        Net &n = net();
        std::lock_guard<std::mutex> l(n.m);
        req = sceHttp2CreateRequestWithURL(tmpl_, a.form ? "POST" : "GET", a.url.c_str(), a.form ? std::uint64_t(a.form->size()) : 0);
    }
    if (req < 0)
    {
        last_error_ = req;
        failed_ = true;
        return -1;
    }
    constexpr std::uint32_t kSec = 1000 * 1000;
    sceHttp2SetResolveTimeOut(req, 10 * kSec);
    sceHttp2SetConnectTimeOut(req, 10 * kSec);
    sceHttp2SetSendTimeOut(req, 10 * kSec);
    sceHttp2SetRecvTimeOut(req, a.quiet_s * kSec);
    sceHttp2SetTimeOut(req, a.total_s * kSec);
    sceHttp2SetAutoRedirect(req, 1);
    if (a.form) sceHttp2AddRequestHeader(req, "Content-Type", "application/x-www-form-urlencoded", 0 /* overwrite */);
    if (!a.range.empty()) sceHttp2AddRequestHeader(req, "Range", a.range.c_str(), 0 /* overwrite */);
    int status = -1;
    int e = sceHttp2SendRequest(req, a.form ? a.form->data() : nullptr, a.form ? a.form->size() : 0);
    if (e == 0) e = sceHttp2GetStatusCode(req, &status);
    if (e != 0)
    {
        last_error_ = e;
        status = -1;
    }
    else if (want(status))
    {
        std::size_t size = std::clamp<std::size_t>(a.read_size, 64 * 1024, kRead);
        std::unique_ptr<std::uint8_t[]> buf(new (std::nothrow) std::uint8_t[size]);
        if (!buf) buf.reset(new std::uint8_t[size = 64 * 1024]);
        for (;;)
        {
            const int n = sceHttp2ReadData(req, buf.get(), size);
            if (n < 0)
            {
                last_error_ = n;
                status = -1;
                break;
            }
            if (n == 0) break;
            if (!sink(buf.get(), std::size_t(n)))
            {
                if (a.stop_fails) status = -1;
                break;
            }
        }
    }
    sceHttp2DeleteRequest(req);
    if (last_error_ != 0) failed_ = true;
    return status;
}

int Session::get(const std::string &url, std::vector<std::uint8_t> &out, const std::function<bool(std::size_t)> &progress,
                 std::size_t limit)
{
    out.clear();
    Ask a;
    a.url = url;
    a.total_s = progress ? 600 : 60;
    a.read_size = limit;
    return run(a, [](int st) { return st == 200; }, [&](const std::uint8_t *p, std::size_t n) {
        out.insert(out.end(), p, p + n);
        return out.size() <= limit && (!progress || progress(out.size()));
    });
}

int Session::get_stream(const std::string &url, const std::function<bool(const std::uint8_t *, std::size_t)> &sink)
{
    Ask a;
    a.url = url;
    a.quiet_s = 30;
    a.total_s = 3600; /* a big game on a slow line */
    return run(a, [](int st) { return st == 200; }, sink);
}

int Session::get_part(const std::string &url, std::uint64_t from, std::uint64_t to,
                      const std::function<bool(const std::uint8_t *, std::size_t)> &sink, unsigned timeout_s)
{
    Ask a;
    a.url = url;
    char range[64];
    std::snprintf(range, sizeof range, "bytes=%llu-%llu", (unsigned long long)from, (unsigned long long)to);
    a.range = range;
    a.total_s = timeout_s;
    a.stop_fails = false; /* it has what it wanted; the status stands */
    return run(a, [from](int st) { return st == 206 || (st == 200 && from == 0); }, sink);
}

int Session::request(const std::string &url, const std::string *form, std::vector<std::uint8_t> &out, std::size_t limit)
{
    out.clear();
    Ask a;
    a.url = url;
    a.form = form;
    a.total_s = 60;
    a.read_size = limit;
    return run(a, [](int) { return true; }, [&](const std::uint8_t *p, std::size_t n) {
        out.insert(out.end(), p, p + n);
        return out.size() <= limit;
    });
}
} // namespace porpoise::http
