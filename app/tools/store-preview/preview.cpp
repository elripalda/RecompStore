/* RecompStore preview: renders the store's screens offscreen with any Vulkan
 * driver (lavapipe) and writes PNGs, to check the UI without a console.
 *   store-preview <assets dir> <out dir> <script>
 * The script presses buttons and takes the pictures; the commands are at the end of this file.
 * Based on Porpoise's tools/ui-preview (GPL-3.0-or-later). */
#include <unistd.h>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "store_app.hpp"
#include "porpoise_pad.hpp"
#include "ui_gfx.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance, const char *);
using namespace porpoise::ui;
#define GI(name) auto name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name))
#define GD(name) auto name = reinterpret_cast<PFN_##name>(gdpa(device, #name))

namespace recomp
{
void preview_job(const char *kind, const char *app, int percent);
void preview_storage_lost(bool lost);

/* The store's insides, for what buttons can't reach in a picture (a clash, a full disk, the clock). */
struct StorePreview
{
    Store &s;
    void ready()
    {
        /* Past the logo, and no first-start screen or news over every other picture. */
        s.booted_ = true;
        s.fly_t_ = s.enter_t_ = 9;
        s.setup_checked_ = s.news_checked_ = s.fixed_clock_ = true;
    }
    bool pref(const std::string &k, int v)
    {
        StorePrefs &p = s.prefs_;
        if (k == "motion") p.reduced_motion = v;
        else if (k == "oled") p.oled = v;
        else if (k == "backdrop") p.backdrop = v;
        else if (k == "size") { p.ui_size = v; s.home_rev_ = ~0u; }
        else if (k == "lib_view") p.lib_view = v;
        else if (k == "lib_order") p.lib_order = v;
        else if (k == "case") p.case_color = v;
        else if (k == "advanced") p.advanced = v;
        else if (k == "home_one") /* the first screen with the latest games alone */
        {
            p.home_rows = v ? std::vector<std::string>{"new", "popgames", "popemus", "trending", "upgames"} : std::vector<std::string>{};
            s.home_firsts_ = v ? 1 : 2, s.home_rev_ = ~0u, s.home_key_.clear();
        }
        else return false;
        return true;
    }
    bool show(const std::string &what, const std::string &a, const std::string &b)
    {
        if (what == "setup") { s.open_panel(Store::PanelSetup); return true; }
        if (what == "sub") { s.go_tab(Store::Settings, 1); s.open_sub(std::atoi(a.c_str())); return true; }
        if (what == "place") { if (const App *x = s.find(a)) s.start_install(*x, ""); return true; }
        if (what == "delete") { s.open(a); s.confirm_ = true; s.confirm_t_ = 0; return true; }
        if (what == "manage") { for (const ConsoleApp &c : s.console_) if (c.title_id == a) { s.open_manage(c); s.mng_stage_ = std::atoi(b.c_str()); return true; } return true; }
        if (what == "upload") { s.open_upload(std::atoi(b.c_str()), a, 0); return true; }
        if (what == "saves") { s.open_saves(a); return true; }
        if (what == "mods") { s.open_mods(a); return true; }
        if (what == "myapps") { s.open_myapps(); return true; }
        if (what == "collection") { if (!s.catalog_.collections.empty()) s.open_collection(s.catalog_.collections.front().id); return true; }
        if (what == "dev") { s.open_dev(a); return true; }
        if (what == "files") { s.open_files(a); return true; }
        if (what == "ask") { s.rq_ = {}; s.rq_.kind = a; s.rq_.to = "/mnt/ext1/homebrew"; if (!s.console_.empty()) s.rq_app_ = s.console_.front(); s.open_panel(Store::PanelAsk); return true; }
        if (what == "news") { s.open_panel(Store::PanelNews); return true; }
        if (what == "keyboard") { s.open_kb(std::atoi(a.c_str())); return true; }
        if (what == "codes") { s.open_keypad(); return true; }
        if (what == "language") { s.open_language(); return true; }
        if (what == "boot") { s.booted_ = false; s.boot_t_ = float(std::atof(a.c_str())); return true; }
        if (what == "lost") { s.lost_ = true; s.lost_t_ = 0; return true; }
        if (what == "toast") { s.toast(a + (b.empty() ? "" : " " + b)); return true; }
        if (what == "logs") { s.open_logs(a); return true; }
        if (what == "versions") { if (const App *x = s.find(a)) s.open_versions(*x); return true; }
        if (what == "clash")
        {
            s.clash_job_ = JobState();
            s.clash_job_.app_id = a;
            s.clash_job_.clash_with = "PS5SX2";
            s.clash_job_.clash_tid = a;
            s.clash_job_.clash_new = "PPSA97003";
            s.clash_ = true;
            s.clash_t_ = 0;
            return true;
        }
        if (what == "moved")
        {
            s.moved_job_ = JobState();
            s.moved_job_.app_id = a;
            s.moved_job_.source_old = "someone/old-port";
            s.moved_job_.source_new = "someone/new-port";
            s.moved_ = true;
            s.moved_t_ = 0;
            return true;
        }
        if (what == "opening")
        {
            if (const App *x = s.find(a)) s.show_open_card(x->name, x->id, x->id);
            s.opening_ = true;
            s.opening_t_ = 0;
            return true;
        }
        if (what == "finished") { s.finished(a, std::atoi(b.c_str()), ""); return true; }
        if (what == "notice") { s.notice_ = a + " " + b; s.notice_bad_ = true; return true; }
        return false;
    }
    void go(const std::string &tab)
    {
        const int t = tab == "catalog" ? Store::AllApps : tab == "library" ? Store::Library : tab == "downloads" ? Store::Updates : tab == "settings" ? Store::Settings : Store::Discover;
        s.go_tab(t, 1);
    }
    void open(const std::string &id) { s.open(id); }
};
} // namespace recomp
int main(int argc, char **argv)
{
    if (argc < 4) { std::fprintf(stderr, "usage: store-preview <assets> <out> <script>\n"); return 2; }
    const std::string assets = argv[1], out = argv[2];
    const bool k4 = std::getenv("PREVIEW_4K") != nullptr;
    const unsigned W = k4 ? 3840 : 1920, H = k4 ? 2160 : 1080;
    VkInstance instance = VK_NULL_HANDLE;
    auto vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vkGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS)
        return 1;
    GI(vkEnumeratePhysicalDevices);
    GI(vkCreateDevice);
    GI(vkGetDeviceProcAddr);
    GI(vkGetPhysicalDeviceMemoryProperties);
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    std::uint32_t n = 1;
    vkEnumeratePhysicalDevices(instance, &n, &gpu);
    const float prio = 1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueCount = 1;
    q.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    VkDevice device = VK_NULL_HANDLE;
    if (vkCreateDevice(gpu, &dci, nullptr, &device) != VK_SUCCESS)
        return 1;
    PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
    GD(vkGetDeviceQueue);
    GD(vkCreateImage);
    GD(vkGetImageMemoryRequirements);
    GD(vkAllocateMemory);
    GD(vkBindImageMemory);
    GD(vkCreateImageView);
    GD(vkCreateRenderPass);
    GD(vkCreateFramebuffer);
    GD(vkCreateCommandPool);
    GD(vkAllocateCommandBuffers);
    GD(vkBeginCommandBuffer);
    GD(vkEndCommandBuffer);
    GD(vkCmdBeginRenderPass);
    GD(vkCmdEndRenderPass);
    GD(vkCmdCopyImageToBuffer);
    GD(vkQueueSubmit);
    GD(vkQueueWaitIdle);
    GD(vkCreateBuffer);
    GD(vkGetBufferMemoryRequirements);
    GD(vkBindBufferMemory);
    GD(vkMapMemory);
    GD(vkResetCommandBuffer);
    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device, 0, 0, &queue);

    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(gpu, &mp);
    auto memtype = [&](std::uint32_t bits, VkMemoryPropertyFlags f) {
        for (std::uint32_t i = 0; i < mp.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & f) == f)
                return i;
        return 0u;
    };

    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {W, H, 1};
    ii.mipLevels = ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    VkImage image;
    vkCreateImage(device, &ii, nullptr, &image);
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkDeviceMemory imem;
    vkAllocateMemory(device, &ai, nullptr, &imem);
    vkBindImageMemory(device, image, imem, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view;
    vkCreateImageView(device, &vi, nullptr, &view);

    VkAttachmentDescription att{};
    att.format = format;
    att.samples = VK_SAMPLE_COUNT_1_BIT;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    att.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo rpi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rpi.attachmentCount = 1;
    rpi.pAttachments = &att;
    rpi.subpassCount = 1;
    rpi.pSubpasses = &sub;
    VkRenderPass rp;
    vkCreateRenderPass(device, &rpi, nullptr, &rp);
    VkFramebufferCreateInfo fbi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fbi.renderPass = rp;
    fbi.attachmentCount = 1;
    fbi.pAttachments = &view;
    fbi.width = W;
    fbi.height = H;
    fbi.layers = 1;
    VkFramebuffer fb;
    vkCreateFramebuffer(device, &fbi, nullptr, &fb);

    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = VkDeviceSize(W) * H * 4;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer readback;
    vkCreateBuffer(device, &bi, nullptr, &readback);
    vkGetBufferMemoryRequirements(device, readback, &req);
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory rmem;
    vkAllocateMemory(device, &ai, nullptr, &rmem);
    vkBindBufferMemory(device, readback, rmem, 0);
    void *mapped = nullptr;
    vkMapMemory(device, rmem, 0, VK_WHOLE_SIZE, 0, &mapped);

    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;
    vkCreateCommandPool(device, &cpi, nullptr, &pool);
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(device, &cai, &cmd);

    GfxInit gi;
    gi.instance = instance;
    gi.gpu = gpu;
    gi.device = device;
    gi.queue = queue;
    gi.queue_family = 0;
    gi.render_pass = rp;
    gi.slots = 1;
    gi.get_instance_proc = vkGetInstanceProcAddr;
    gi.get_device_proc = gdpa;
    gi.asset_dir = assets;
    /* (2.6) PREVIEW_LANG=<code> (de, ar, ja, zh-Hans, ...): the store in that language. */
    if (const char *lang = std::getenv("PREVIEW_LANG"))
        for (int i = 0; i < recomp::kLangs; ++i)
            if (std::strcmp(recomp::language_code(recomp::Lang(i)), lang) == 0)
                recomp::apply_language(i + 1, std::getenv("PREVIEW_LANG_DIR") ? std::getenv("PREVIEW_LANG_DIR") : "");
    gi.cjk_font = recomp::fallback_font();
    gi.cjk_also = recomp::language_names();
    if (const char *cache = std::getenv("PREVIEW_CACHE"))
        gi.cache_dir = cache; /* the baked text atlases, as Porpoise keeps them */
    Gfx gfx;
    /* Covers decode on a worker thread in Porpoise; here, in place, so every
     * scene shows them (PREVIEW_ASYNC=1 to see the worker's way). */
    const bool async = std::getenv("PREVIEW_ASYNC") != nullptr;
    gfx.set_async_loads(async);
    if (!gfx.init(gi))
    {
        std::fprintf(stderr, "gfx init failed\n");
        return 1;
    }

    auto render = [&](const char *name, auto &&draw) {
        gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false);
        draw();
        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkBeginCommandBuffer(cmd, &b);
        gfx.record_uploads(cmd); /* streamed textures (Wii banners) */
        VkClearValue clear{};
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = rp;
        rbi.framebuffer = fb;
        rbi.renderArea.extent = {W, H};
        rbi.clearValueCount = 1;
        rbi.pClearValues = &clear;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        gfx.record(cmd);
        vkCmdEndRenderPass(cmd);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {W, H, 1};
        vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &copy);
        vkEndCommandBuffer(cmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vkQueueWaitIdle(queue);
        auto *px = static_cast<unsigned char *>(mapped);
        for (std::size_t i = 0; i < std::size_t(W) * H; ++i)
            px[i * 4 + 3] = 255;
        const bool jpg = std::getenv("PREVIEW_JPG") != nullptr; /* quicker, for a film */
        const std::string path = out + "/" + name + (jpg ? ".jpg" : ".png");
        if (jpg) stbi_write_jpg(path.c_str(), int(W), int(H), 4, px, 93);
        else stbi_write_png(path.c_str(), int(W), int(H), 4, px, int(W * 4));
        std::printf("wrote %s\n", path.c_str());
    };

    auto render_noop = [&]() {
        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkBeginCommandBuffer(cmd, &b);
        gfx.record_uploads(cmd);
        VkClearValue clear{};
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = rp; rbi.framebuffer = fb; rbi.renderArea.extent = {W, H};
        rbi.clearValueCount = 1; rbi.pClearValues = &clear;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        gfx.record(cmd);
        vkCmdEndRenderPass(cmd);
        vkEndCommandBuffer(cmd);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
        vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        vkQueueWaitIdle(queue);
    };

    recomp::Store store;
    recomp::StorePreview pv{store};
    store.start(gfx, out, true, float(W) / 1920.f);
    store.set_display(W, H);
    auto step = [&](std::uint32_t buttons) {
        porpoise::pad::State p;
        p.buttons = buttons;
        store.update(p, 0.016f);
        gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false);
        store.draw(gfx);
    };
    auto press = [&](std::uint32_t b) { step(b); step(0); };
    auto wait = [&](int frames) { for (int i = 0; i < frames; ++i) step(0); render_noop(); };
    static const std::map<std::string, std::uint32_t> buttons = {
        {"up", porpoise::pad::BtnUp}, {"down", porpoise::pad::BtnDown}, {"left", porpoise::pad::BtnLeft}, {"right", porpoise::pad::BtnRight},
        {"cross", porpoise::pad::BtnCross}, {"circle", porpoise::pad::BtnCircle}, {"square", porpoise::pad::BtnSquare}, {"triangle", porpoise::pad::BtnTriangle},
        {"l1", porpoise::pad::BtnL1}, {"r1", porpoise::pad::BtnR1}, {"l2", porpoise::pad::BtnL2}, {"r2", porpoise::pad::BtnR2},
        {"l3", porpoise::pad::BtnL3}, {"r3", porpoise::pad::BtnR3}, {"options", porpoise::pad::BtnOptions}};
    /* (2.2.3) A screen's own time per frame (update and draw, not the GPU), and how often it asks the
     * engine things, while a direction is pressed every tenth frame. */
    auto measure = [&](const std::string &name, std::uint32_t dir) {
        extern std::map<std::string, long> g_perf_calls;
        wait(60);
        g_perf_calls.clear();
        double total = 0, worst = 0;
        const int N = 240;
        for (int i = 0; i < N; ++i)
        {
            const auto t0 = std::chrono::steady_clock::now();
            step(dir && i % 10 == 0 ? dir : 0);
            const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            total += took;
            worst = std::max(worst, took);
        }
        std::string calls;
        for (auto &kv : g_perf_calls) calls += " " + kv.first + "=" + std::to_string(kv.second / N);
        std::printf("perf %-22s avg %6.2f ms  worst %6.2f ms  per frame:%s\n", name.c_str(), total / N, worst, calls.c_str());
    };

    /* One command to a line:
     *   ready                     past the logo
     *   tab home|catalog|library|downloads|settings
     *   open <app>                its page
     *   press <button> [times]    up down left right cross circle square triangle l1 r1 l2 r2 l3 r3 options
     *   tap <button>              for one frame, with nothing after it (before a film)
     *   hold <button> <frames>
     *   wait <frames>
     *   shot <name>               a picture, once what moves has settled where it is
     *   film <name> <frames> [n]  every frame drawn as it is, every n-th kept: name-000, name-002, ...
     *   show <what> [a] [b]       a screen buttons can't reach (StorePreview::show)
     *   pref <name> <value>
     *   env <NAME> <value>        what the made-up engine answers (preview_stubs.cpp)
     *   job <kind> <app> <percent>
     *   perf <name> [button] */
    std::ifstream script(argv[3]);
    std::string line;
    while (std::getline(script, line))
    {
        std::istringstream in(line);
        std::string cmd, a, b, c;
        in >> cmd >> a >> b;
        std::getline(in >> std::ws, c);
        if (cmd.empty() || cmd[0] == '#') continue;
        if (cmd == "ready") pv.ready();
        else if (cmd == "tab") pv.go(a);
        else if (cmd == "open") pv.open(a);
        else if (cmd == "press" && buttons.count(a)) for (int i = 0; i < std::max(1, std::atoi(b.c_str())); ++i) { press(buttons.at(a)); wait(b.empty() ? 0 : 3); }
        else if (cmd == "tap" && buttons.count(a)) step(buttons.at(a)); /* pressed for one frame, let go in the next */
        else if (cmd == "hold" && buttons.count(a)) for (int i = 0; i < std::atoi(b.c_str()); ++i) step(buttons.at(a));
        else if (cmd == "wait") wait(std::atoi(a.c_str()));
        else if (cmd == "pref" && pv.pref(a, std::atoi(b.c_str()))) {}
        else if (cmd == "env") { if (b.empty()) unsetenv(a.c_str()); else setenv(a.c_str(), (b + (c.empty() ? "" : " " + c)).c_str(), 1); }
        else if (cmd == "job") recomp::preview_job(a == "none" ? "" : a.c_str(), b.c_str(), std::atoi(c.c_str()));
        else if (cmd == "perf") measure(a, buttons.count(b) ? buttons.at(b) : 0);
        else if (cmd == "show" && pv.show(a, b, c)) {}
        else if (cmd == "shot")
        {
            /* Other alphabets' letters are made on a worker, and so are pictures with PREVIEW_ASYNC. */
            const bool slow = async || std::getenv("PREVIEW_LANG");
            for (int i = 0; i < (slow ? 40 : 2); ++i) { step(0); render_noop(); if (slow) usleep(20000); }
            render(a.c_str(), [&] { store.draw(gfx); });
        }
        else if (cmd == "film")
            for (int i = 0, n = std::max(1, std::atoi(c.c_str())); i < std::atoi(b.c_str()); ++i)
            {
                step(0);
                if (async) usleep(12000);
                char name[96];
                std::snprintf(name, sizeof name, "%s-%03d", a.c_str(), i);
                if (i % n) render_noop();
                else render(name, [&] { store.draw(gfx); });
            }
        else { std::fprintf(stderr, "not understood: %s\n", line.c_str()); return 2; }
    }
    return 0;
}
