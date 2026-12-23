/* Porpoise - HTTPS through the console's own libSceNet / libSceSsl / libSceHttp2.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A session makes one request at a time, every phase with a timeout, and none at all when the
 * console isn't online. (RecompStore 4.0) Several sessions can be open, each on its own thread:
 * they share the console's libraries, which take up to four requests at once. */
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace porpoise::http
{
class Session
{
public:
    /* agent: the User-Agent its requests carry. */
    explicit Session(const char *name, const char *agent = "Porpoise/2.1") : name_(name), agent_(agent) {}
    ~Session() { term(); }
    /* False when the console is offline or the network can't be set up. */
    bool init();
    void term();
    /* The HTTP status (200 fills out), or -1 when the request failed. progress
     * is told the bytes read so far and may return false to stop; limit caps
     * the answer's size. */
    int get(const std::string &url, std::vector<std::uint8_t> &out,
            const std::function<bool(std::size_t)> &progress = {}, std::size_t limit = std::size_t(64) << 20);
    /* Like get(), but each piece goes to sink as it arrives instead of into memory
     * (big downloads straight to a file). sink may return false to stop. */
    int get_stream(const std::string &url, const std::function<bool(const std::uint8_t *, std::size_t)> &sink);
    /* (RecompStore 1.1.2) Bytes from..to of url (a Range request), each read handed to
     * sink as it comes, the whole request given timeout_s seconds. The answer is read only
     * when it's the part (206), or the whole file from its start (200, from == 0); its
     * status either way. */
    int get_part(const std::string &url, std::uint64_t from, std::uint64_t to,
                 const std::function<bool(const std::uint8_t *, std::size_t)> &sink, unsigned timeout_s);
    /* A form POST (form set) or a GET, keeping the answer whatever its status
     * (RetroAchievements explains a refusal in the body). The HTTP status, or
     * -1 when there was no answer. */
    int request(const std::string &url, const std::string *form, std::vector<std::uint8_t> &out,
                std::size_t limit = std::size_t(4) << 20);
    /* (RecompStore 2.2.3) A request is waiting for its turn: a long download that comes in pieces
     * lets it go first, so a quick one (Send logs, patch notes, pictures) needn't wait for it all. */
    static bool others_waiting();
    /* (RecompStore 4.0) How many requests can run at once: 4, or 1 on a console that refuses that. */
    static int at_once();
    /* The console's error code from the last request that failed (0 if none). */
    int last_error() const { return last_error_; }
    /* (RecompStore 2.7.3) init() said no because the console isn't connected (not a setup failure). */
    bool offline() const { return offline_; }

private:
    struct Ask
    {
        std::string url;
        const std::string *form = nullptr; /* a POST with it */
        std::string range;
        unsigned quiet_s = 20, total_s = 60; /* nothing for so long, and all of it */
        std::size_t read_size = std::size_t(4) << 20;
        bool stop_fails = true; /* sink saying stop makes it a failure */
    };
    int run(const Ask &a, const std::function<bool(int)> &want, const std::function<bool(const std::uint8_t *, std::size_t)> &sink);

    const char *name_;
    const char *agent_;
    int tmpl_ = -1;
    bool failed_ = false, offline_ = false;
    int last_error_ = 0;
};
} // namespace porpoise::http
