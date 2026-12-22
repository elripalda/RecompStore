/* RecompStore preview: renders the store's screens offscreen with any Vulkan
 * driver (lavapipe) and writes PNGs, to check the UI without a console.
 *   store-preview <assets dir> <out dir>
 * Based on Porpoise's tools/ui-preview (GPL-3.0-or-later). */
#include <unistd.h>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include "store_app.hpp"
#include "ui_gfx.hpp"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetInstanceProcAddr(VkInstance, const char *);
using namespace porpoise::ui;
#define GI(name) auto name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name))
#define GD(name) auto name = reinterpret_cast<PFN_##name>(gdpa(device, #name))

namespace recomp { void preview_job(const char *kind, const char *app); void preview_storage_lost(bool lost); }
int main(int argc, char **argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: store-preview <assets> <out>\n"); return 2; }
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
        const std::string path = out + "/" + name + ".png";
        stbi_write_png(path.c_str(), int(W), int(H), 4, px, int(W * 4));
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
    store.preview_no_setup(); /* (3.0.1) not over every other picture */
    store.start(gfx, out, true, float(W) / 1920.f);
    store.set_display(W, H);
    porpoise::pad::State none;
    auto settle = [&](int frames) { for (int i = 0; i < frames; ++i) store.update(none, 0.016f); };
    auto press = [&](std::uint32_t b) { porpoise::pad::State p; p.buttons = b; store.update(p, 0.016f); store.update(none, 0.016f); };
    auto frame = [&](const char *name) {
        /* Async picture loads finish over a few frames. */
        for (int i = 0; i < 40; ++i) { gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false); store.draw(gfx); render_noop(); usleep(30000); }
        render(name, [&] { store.draw(gfx); });
    };
    (void)press;
    const char *only = std::getenv("PREVIEW_ONLY");
    auto want = [&](const char *n) { return !only || std::strstr(only, n); };
    /* (2.2.3) PREVIEW_PERF: each screen's own time per frame (update and draw, not the GPU), and how
     * often it asks the engine things, over 120 frames once it has settled. */
    if (std::getenv("PREVIEW_PERF"))
    {
        extern std::map<std::string, long> g_perf_calls;
        auto measure = [&](const char *name, int scroll) {
            settle(60);
            for (int i = 0; i < 20; ++i) { gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false); store.draw(gfx); render_noop(); }
            g_perf_calls.clear();
            double total = 0, worst = 0;
            const int N = 120;
            for (int i = 0; i < N; ++i)
            {
                porpoise::pad::State p;
                if (scroll && (i % 10) == 0) p.buttons = scroll == 1 ? porpoise::pad::BtnDown : porpoise::pad::BtnRight;
                const auto t0 = std::chrono::steady_clock::now();
                store.update(p, 0.016f);
                gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false);
                store.draw(gfx);
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                total += ms; worst = std::max(worst, ms);
                render_noop();
            }
            std::string calls;
            for (auto &kv : g_perf_calls) calls += " " + kv.first + "=" + std::to_string(kv.second / N);
            std::printf("perf %-22s avg %6.2f ms  worst %6.2f ms  per frame:%s\n", name, total / N, worst, calls.c_str());
        };
        if (std::getenv("PREVIEW_PERF_DL"))
        {
            /* While an install downloads, two more waiting (the pill, the page's Downloading). */
            recomp::preview_job("install", "PPSA92011");
            store.preview_queue({"PPSA64008", "PPSA94202"}, 0);
        }
        store.preview_tab(0); measure("discover", 0);
        store.preview_tab(0); store.preview_row(1, 0); measure("discover-scroll", 1);
        store.preview_mine(0, 0, 0); measure("library-myapps-grid", 0);
        store.preview_mine(0, 0, 0); measure("library-myapps-scroll", 1);
        store.preview_library(1, 0); measure("library-updates", 0);
        store.preview_console2(0, 0, 0, ""); measure("library-console-grid", 0);
        store.preview_console2(0, 1, 1, ""); measure("library-console-list", 1);
        store.preview_category(4, 0, 0); measure("games-tab", 0);
        store.preview_open("PPSA92011"); measure("app-page", 0);
        store.preview_settings(0); measure("settings", 0);
        return 0;
    }
    if (std::getenv("PREVIEW_V30"))
    {
        /* (3.0) The slider, Trending, the slider part-way through its turn, and Search. */
        store.preview_enter(99); store.preview_tab(0); settle(60);
        store.preview_row(0, 0); settle(60); frame("v30-discover");
        store.preview_row(1, 2); settle(60); frame("v30-trending");
        store.preview_row(0, 0); store.update(none, 3.0f); settle(30); frame("v30-slide-later");
        store.preview_search_full(""); settle(30); frame("v30-search-empty");
        store.preview_search_full("s", 0, 1); settle(30); frame("v30-search-typed");
        store.preview_search_full("zzzz"); settle(30); frame("v30-search-none");
        store.preview_search_full("", 0, 0, 0); store.preview_close_search(); settle(10);
        store.preview_tab(1); settle(90); frame("v30-library");
        store.preview_tab(2); settle(90); frame("v30-myapps");
        store.preview_tab(3); settle(90); frame("v30-updates");
        store.preview_settings(0); settle(90); frame("v30-settings");
        store.preview_settings(3); settle(90); frame("v30-settings-about");
        /* (3.0.1) Check your setup (PREVIEW_NET, PREVIEW_SMP_STATE), and its row. */
        store.preview_settings(0); store.preview_general(6); settle(60); frame("v301-settings-row");
        store.preview_panel(14); settle(30); frame("v301-setup"); store.preview_panel_close();
        return 0;
    }
    if (want("v27"))
    {
        /* (2.7) The boot, the flight, the entrance, Discover's grid and frosted edges, a page growing
         * out of its tile, an install flying to Downloads, Settings on the aurora. */
        for (float bt : {0.3f, 0.75f, 1.0f, 1.3f, 2.2f, 3.2f})
        {
            store.preview_boot(bt);
            char name[40];
            std::snprintf(name, sizeof name, "v27-boot-%.2f", bt);
            gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false); store.draw(gfx); render_noop(); render(name, [&] { store.draw(gfx); });
        }
        store.preview_tab(0); settle(60);
        for (float ft : {0.25f, 0.5f, 0.9f})
        {
            store.preview_flight(ft);
            char name[40];
            std::snprintf(name, sizeof name, "v27-fly-%.2f", ft);
            frame(name);
        }
        for (float et : {0.4f, 0.8f, 1.2f, 1.6f, 2.0f, 2.6f})
        {
            store.preview_enter(et);
            char name[40];
            std::snprintf(name, sizeof name, "v27-enter-%.2f", et);
            frame(name);
        }
        store.preview_enter(99);
        store.preview_row(0, 0); settle(60); frame("v27-discover-header");
        store.preview_row(1, 1); settle(60); frame("v27-discover-cats");
        store.preview_row(2, 2); settle(60); frame("v27-discover-row1");
        store.preview_row(3, 3); settle(60); frame("v27-discover-row2");
        store.preview_row(5, 0); settle(60); frame("v27-discover-row4");
        store.preview_row(40, 0); settle(60); frame("v27-discover-last");
        store.preview_row(2, 2); settle(60); frame("v27-discover-row1b");
        store.preview_row(2, 0); settle(60);
        for (float gt : {0.06f, 0.16f, 0.26f, 0.38f, 0.55f, 0.8f})
        {
            const std::string id = "PPSA92011";
            store.preview_grow(id, gt);
            char name[40];
            std::snprintf(name, sizeof name, "v27-grow-%.2f", gt);
            frame(name);
        }
        store.preview_tab(1); settle(60);
        store.preview_grow("PPSA92011", 0.2f); frame("v27-grow-lib-0.20");
        store.preview_grow("PPSA92011", 0.32f); frame("v27-grow-lib-0.32");
        store.preview_tab(0); store.preview_row(2, 0); settle(60);
        store.preview_grow("PPSA92011", 0.8f); settle(1);
        for (float ct : {0.08f, 0.2f})
        {
            store.preview_close(ct);
            char name[40];
            std::snprintf(name, sizeof name, "v27-close-%.2f", ct);
            frame(name);
        }
        store.preview_open("PPSA92011"); settle(60); frame("v27-page");
        recomp::preview_job("install", "PPSA64008");
        store.preview_queue({"PPSA94202"}, 0);
        for (float ft : {0.2f, 0.5f, 0.78f})
        {
            store.preview_fly("PPSA92011", ft);
            char name[40];
            std::snprintf(name, sizeof name, "v27-fly-dl-%.2f", ft);
            frame(name);
        }
        store.preview_settings(0); settle(60); frame("v27-settings");
        store.preview_general(3); settle(30); frame("v27-settings-boot-sound");
        store.preview_tab(1); settle(60); frame("v27-library");
        return 0;
    }
    for (float bt : {0.55f, 1.25f, 1.7f, 3.2f})
    {
        store.preview_boot(bt);
        char name[32];
        std::snprintf(name, sizeof name, "boot-%.2f", bt);
        if (want("boot")) { gfx.begin(0, float(W), float(H), 12.0f, 0.0f, false); store.draw(gfx); render_noop(); render(name, [&] { store.draw(gfx); }); }
    }
    store.preview_tab(0);
    settle(120);
    if (want("netfix"))
    {
        /* (2.7.3) The catalog couldn't be loaded, and why; Settings > Storage > Repair. */
        store.preview_tab(0); settle(60); frame("netfix-discover-net");
        store.preview_storage_row(4); settle(30); frame("netfix-settings-storage");
    }
    if (want("discover")) frame("discover");
    store.preview_row(0, 0);
    settle(30);
    if (want("discover")) frame("discover-banner");
    store.preview_tab(1); settle(90); if (want("library")) frame("library");
    store.preview_tab(2); settle(90); if (want("updates")) frame("updates");
    store.preview_settings(0); settle(90); if (want("settings")) frame("settings-general");
    store.preview_settings(1); settle(90); if (want("settings")) frame("settings-adding");
    store.preview_settings(3); settle(90); if (want("settings")) frame("settings-about");
    /* (2.2) Library > On this PS5 and the App manager. */
    if (want("v22"))
    {
        store.preview_console(0); settle(60); frame("v22-console-top");
        store.preview_console(4); settle(60); frame("v22-console-app");
        store.preview_console(5, 1); settle(60); frame("v22-console-biggest");
        store.preview_console(4, 0, "PS5SX2 is PPSA97003 now. Its new tile shows up once the store closes, and the old one goes. Saves it made as PPSA99203 stay with PPSA99203.");
        settle(60); frame("v22-console-note");
        store.preview_console(4); settle(30);
        store.preview_manage(0, 0); settle(10); frame("v22-manage");
        store.preview_manage(1, 0); settle(10); frame("v22-manage-move");
        store.preview_manage(2, 1); settle(10); frame("v22-manage-newid");
        store.preview_manage(3, 0); settle(10); frame("v22-manage-delete");
        store.preview_console(9); settle(30); store.preview_manage(3, 0); settle(10); frame("v22-manage-delete-store");
        store.preview_console(8); settle(30); store.preview_manage(0, 0); settle(10); frame("v22-manage-store");
        store.preview_console(3); settle(30); store.preview_manage(0, 0); settle(10); frame("v22-manage-folder");
        recomp::preview_job("mmove", "/data/homebrew/PPSA99203"); store.preview_console(4); settle(30); frame("v22-console-moving");
        recomp::preview_job("", "");
        store.preview_general(2); settle(30); frame("v22-settings-refresh");
    }
    /* (2.2.1) Reload ShadowMountPlus through the launcher; the console's storage lost mid-session. */
    if (want("v221"))
    {
        store.preview_console(1); settle(60); frame("v221-console-reload");
        store.preview_console(1, 0, "Closing the store for a moment\xE2\x80\xA6"); settle(60); frame("v221-console-closing");
        setenv("PREVIEW_SMP_STATE", "0", 1); store.preview_console(0); settle(60); frame("v221-console-smp-off");
        setenv("PREVIEW_SMP_STATE", "1", 1);
        recomp::preview_storage_lost(true);
        store.preview_console(0); store.preview_lost(true); settle(30); frame("v221-lost-box");
        store.preview_lost(false); settle(30); frame("v221-lost-console");
        recomp::preview_storage_lost(false);
        store.preview_general(1); settle(30); frame("v221-settings-smp");
    }
    if (const char *id = std::getenv("PREVIEW_PAGE")) { store.preview_open(id); settle(60); if (want("custom")) frame("page-custom");
        /* (2.7.4) PREVIEW_FOCUSES: "0,4,8": the page with each of those focused (a panel that scrolls). */
        if (const char *fs = std::getenv("PREVIEW_FOCUSES"))
            for (const char *q = fs; *q;)
            {
                const int fi = std::atoi(q);
                store.preview_focus(fi); settle(40); frame(("page-custom-f" + std::to_string(fi)).c_str());
                while (*q && *q != ',') ++q;
                if (*q == ',') ++q;
            }
    }
    if (want("opencard")) /* (2.6) Open on a game just installed, and on one already there */
    {
        store.preview_tab(0); settle(60);
        setenv("PREVIEW_ON_HOME", "0", 1); store.preview_open_card("PPSA92011"); settle(20); frame("v26-open-adding");
        setenv("PREVIEW_ON_HOME", "1", 1); store.preview_open_card("PPSA92011"); settle(20); frame("v26-open-opening");
    }
    /* (2.6) The setup badge's three states, Not plug and play, and a whole folder as game files. */
    if (want("v26"))
    {
        store.preview_open("PPSA97772"); store.preview_focus(0); settle(60); frame("v26-badge-plug-and-play");
        store.preview_open("PPSA19111"); store.preview_focus(0); settle(60); frame("v26-badge-bring-your-files");
        store.preview_open("PPSA99670"); store.preview_focus(0); settle(60); frame("v26-badge-manual-setup");
        store.preview_row(0, 0); store.preview_tab(0); settle(120); frame("v26-tiles-manual-chip");
        if (const char *usb = std::getenv("PREVIEW_USB"))
        {
            store.preview_open("PPSA19111"); settle(30);
            store.preview_picker("valve", std::string(usb) + "/Half-Life"); settle(5); frame("v26-folder-picker-wrong");
            store.preview_picker("valve", std::string(usb) + "/Half-Life/valve"); settle(5); frame("v26-folder-picker-right");
            store.preview_open("PPSA19111"); settle(30);
            store.preview_choose("valve", std::string(usb) + "/Half-Life/valve"); store.preview_focus(2); settle(10); frame("v26-folder-chosen");
            recomp::preview_job("folder", "PPSA19111"); settle(10); frame("v26-folder-copying");
            recomp::preview_job("", "");
        }
    }
    /* (2.6) Files: a drive's folders, Look in's pinned and recent, Options, Delete asked. */
    if (want("lang")) /* (2.6) PREVIEW_LANG=<code>: the main screens in that language */
    {
        store.preview_tab(0); settle(90); frame("lang-discover");
        store.preview_tab(1); settle(90); frame("lang-library");
        store.preview_tab(2); settle(90); frame("lang-updates");
        store.preview_general(0); settle(60); frame("lang-settings");
        store.preview_language(true); settle(20); frame("lang-list");
        store.preview_language(false);
        store.preview_open("PPSA92011"); settle(60); frame("lang-page");
        store.preview_row(0, 0);
        store.preview_tabs({"games", "emulators", "apps", "tools"}, true);
        store.preview_tab(0); settle(60); frame("lang-tabs");
        store.preview_tabs({}, false);
    }
    if (want("v26f"))
        if (const char *usb = std::getenv("PREVIEW_USB"))
        {
            const std::string u = usb;
            store.preview_tab(1); settle(10);
            store.preview_files(u + "/ROMs", {u + "/ROMs/N64", u + "/Half-Life/valve"}, {u + "/Games"}, 0); settle(20); frame("v26-files");
            store.preview_files(u + "/ROMs", {u + "/ROMs/N64", u + "/Half-Life/valve"}, {u + "/Games"}, 1); settle(20); frame("v26-files-options");
            store.preview_files(u + "/ROMs", {u + "/ROMs/N64"}, {}, 2); settle(20); frame("v26-files-delete");
            store.preview_files(u + "/ROMs/N64", {u + "/ROMs/N64"}, {u + "/Games"}, 0, u + "/ROMs/readme.txt"); settle(20); frame("v26-files-pasting");
            store.preview_files(u + "/ROMs", {u + "/ROMs/N64", u + "/Half-Life/valve"}, {u + "/Games"}, 0, "", 0, 4); settle(20); frame("v26-files-lookin");
            store.preview_files("", {}, {}, 0); settle(1);
            store.preview_close_picker();
        }
    /* (2.6) Drives: everything on the right a press away; an app's sheet with Files; a folder's menu. */
    if (want("v26d"))
    {
        store.preview_console2(0, 0, 0, ""); settle(30);
        store.preview_drives(0); settle(60); frame("v26-drives");
        store.preview_drives(0, 1, 6); settle(60); frame("v26-drives-folder");
        store.preview_drive_menu(1); settle(5); frame("v26-drives-folder-menu");
        store.preview_close_picker();
        store.preview_drives(0, 1, 0); settle(30); store.preview_drive_menu(1); settle(5); frame("v26-drives-app-sheet");
        store.preview_close_manage();
    }
    /* (2.6) Updates, its own tab; a row's patch notes open under it. */
    if (want("v26u"))
    {
        store.preview_tab(2); settle(90); frame("v26-updates");
        store.preview_upd_open("PPSA92007"); settle(30); frame("v26-updates-notes");
        store.preview_upd_open(""); store.preview_tab(1); settle(90); frame("v26-myapps-no-updates-view");
    }
    /* (2.7.2) Developers: the name and badge under an app's name, on tiles and rows; their page; their
     * card in More from; the logs going to them; a developer's row on Discover; a tester's beta of an
     * app that's out; the store update's notes. */
    if (want("devs"))
    {
        if (std::getenv("PREVIEW_ONLY_UPDATES")) goto updates272;
        store.preview_tab(0); store.preview_row(2, 0); settle(90); frame("v272-discover-row");
        store.preview_row_titled("Ripalda", 0); settle(60); frame("v272-discover-dev-row");
        store.preview_open("PPSA92011"); settle(60); frame("v272-page-original");
        store.preview_open("PPSA64007"); settle(60); frame("v272-page-community");
        store.preview_open("PPSA99764"); settle(60); store.preview_focus(99); settle(10); frame("v272-page-dev-row-focus");
        store.preview_open("PPSA94202"); settle(60); frame("v272-page-unverified");
        store.preview_open("PPSA92011"); settle(30); store.preview_related(0, 0); settle(40); frame("v272-related-0");
        store.preview_related(1, 0); settle(40); frame("v272-related-1");
        store.preview_related(2, 0); settle(40); frame("v272-related-2");
        store.preview_related(-1, 0); store.preview_scroll_page(0);
        store.preview_dev("elripalda", 1); settle(30); frame("v272-dev-page");
        store.preview_panel_close();
        store.preview_dev("thesmokesession", 0); settle(30); frame("v272-dev-page-2");
        store.preview_panel_close();
        store.preview_open("PPSA92011"); settle(30); store.preview_logs("", 0); settle(20); frame("v272-logs-verified");
        store.preview_logs_close();
        store.preview_open("PPSA97773"); settle(30); store.preview_logs("", 0); settle(20); frame("v272-logs-plain");
        store.preview_logs_close();
        store.preview_row(1, 0); store.preview_category(8, 0, 0); settle(60); frame("v272-library");
        store.preview_search("ripalda", false); settle(40); frame("v272-search-dev");
        store.preview_search("", false);
        if (std::getenv("PREVIEW_BETA_OPT"))
        {
            store.preview_open("PPSA64007"); settle(40); store.preview_focus(99); settle(5);
            store.preview_versions(0); settle(5); frame("v272-versions-beta");
            store.preview_versions(0, true); settle(5); frame("v272-versions-beta-ask");
            store.preview_versions_close();
        }
    updates272:
        if (std::getenv("PREVIEW_STORE_UPDATE"))
        {
            store.preview_row(1, 0); store.preview_tab(2); settle(60); frame("v272-updates");
            store.preview_upd_open("#store"); settle(30); frame("v272-updates-store-notes");
            store.preview_upd_open("");
        }
    }
    store.preview_open("PPSA92011"); settle(60); if (want("page")) frame("page-2011");
    store.preview_focus(1); if (want("page")) frame("page-2011-slot");
    if (const char *usb = std::getenv("PREVIEW_USB"))
    {
        store.preview_picker("game", std::string(usb) + "/Games");
        if (want("picker")) frame("picker");
        store.preview_open("PPSA92011");
    }
    store.preview_choose("game", "/mnt/usb0/Games/SmackDown vs Raw 2011.iso");
    store.preview_focus(2); if (want("page")) frame("page-2011-chosen");
    recomp::preview_job("setup", "PPSA92011"); if (want("page")) frame("page-2011-setup");
    recomp::preview_job("install", "PPSA92007");
    store.preview_open("PPSA92007"); settle(60);
    store.preview_speed(5.6f); if (want("page")) frame("page-2007-downloading");
    recomp::preview_job("", "");
    store.preview_speed(0);
    store.preview_open("PPSA92011"); settle(5); store.preview_focus(0); if (want("page")) frame("page-2011-open");
    store.preview_notice("SvR 2011 didn't open (0x80940005). If it isn't on your home screen yet, start ShadowMountPlus (Settings > General), give it a few seconds, then try again.", true);
    if (want("page")) frame("page-2011-open-failed");
    store.preview_notice("", false);
    store.preview_notes(1); if (want("notes")) frame("page-2011-notes-focus");
    store.preview_notes(2); if (want("notes")) frame("page-2011-notes-open");
    store.preview_notes(2, 9); if (want("notes")) frame("page-2011-notes-scrolled");
    store.preview_notes(0);
    store.preview_focus(3); if (want("page")) frame("page-2011-delete-focus");
    store.preview_confirm(); if (want("page")) frame("page-2011-confirm");
    store.preview_open("PPSA99902"); settle(60); if (want("page")) frame("page-unleashed");
    store.preview_general(1); settle(30); if (want("settings")) frame("settings-general-smp");
    store.preview_general(2); store.preview_settings_note("ShadowMountPlus is running; it's looking for new games now.", false); settle(30);
    if (want("settings")) frame("settings-general-refresh");
    store.preview_settings_note("", false);
    store.preview_general(3); settle(30); if (want("check")) frame("settings-general-check");
    /* A game set up from a GameCube disc image, and one that needs a newer store. */
    store.preview_open("PPSA99309"); settle(60); if (want("ww")) frame("page-windwaker");
    store.preview_focus(1); if (want("ww")) frame("page-windwaker-slot");
    if (const char *usb = std::getenv("PREVIEW_USB"))
    {
        store.preview_picker("game", std::string(usb) + "/Games");
        if (want("ww")) frame("picker-windwaker");
        store.preview_open("PPSA99309");
    }
    store.preview_open("PPSA99310"); settle(60); if (want("ww")) frame("page-needs-newer");
    store.preview_tab(2); settle(90); if (want("ww")) frame("updates-windwaker");
    /* 1.0.6: Discover's sections, scrolling; Coming soon; the lists scrolling; Keep my saves. */
    if (want("v106"))
    {
        store.preview_tab(0); settle(30);
        const int lines[][2] = {{0, 0}, {1, 2}, {2, 3}, {3, 1}, {4, 0}, {5, 2}, {6, 1}};
        const char *names[] = {"d106-banner", "d106-grid1", "d106-grid2", "d106-soon", "d106-spotlight", "d106-wide", "d106-bottom"};
        for (int i = 0; i < 7; ++i) { store.preview_row(lines[i][0], lines[i][1]); settle(5); frame(names[i]); }
        store.preview_open("soon-oot"); settle(60); frame("d106-soon-page");
        store.preview_tab(2); store.preview_row(0, 0); settle(30); frame("u106-top");
        store.preview_row(0, 7); settle(5); frame("u106-scrolled");
        store.preview_tab(1); store.preview_row(0, 0); settle(30); frame("l106-top");
        store.preview_row(0, 7); settle(5); frame("l106-scrolled");
        store.preview_open("PPSA92011"); settle(60); store.preview_focus(3); store.preview_confirm(1); frame("c106-keep-saves");
        store.preview_confirm(2); frame("c106-delete-everything");
    }
    /* 1.0.8: a Title Update the store downloads itself (Spider-Man: Edge of Time). */
    if (want("v108"))
    {
        store.preview_open("PPSA99300"); settle(60); store.preview_focus(2); frame("p108-download");
        store.preview_choose("update", recomp::kDownloadChoice); store.preview_focus(3); frame("p108-chosen");
        recomp::preview_job("fetch", "PPSA99300"); frame("p108-downloading");
        recomp::preview_job("", "");
        store.preview_row(0, 0); store.preview_settings(3); settle(90); frame("p108-about");
    }
    /* 1.1.0: Settings > Redeem a code, its keypad, and a beta game in the Library. */
    if (want("v110"))
    {
        store.preview_row(0, 0); store.preview_settings(2); settle(90); frame("r110-section");
        store.preview_redeem_note("Beta Test Game is unlocked. It's in your Library.", false); frame("r110-section-note");
        store.preview_redeem_note("", false);
        store.preview_keypad("", 0, 0); settle(10); frame("r110-keypad");
        store.preview_keypad("12345", 4, 0); frame("r110-typing");
        store.preview_keypad("12345678", 11, 0); frame("r110-full");
        store.preview_keypad("12345678", 11, 0, "That code isn't right. Check the numbers and try again.", true); frame("r110-wrong");
        store.preview_keypad("12345678", 11, 1); frame("r110-checking");
        store.preview_keypad("", 0, 2, "Beta Test Game is unlocked. It's in your Library.", false, "PPSA99777"); frame("r110-unlocked");
        store.preview_keypad_close();
        store.preview_tab(1); store.preview_row(0, 0); settle(60); frame("r110-library");
        store.preview_open("PPSA99777"); settle(60); frame("r110-page");
        store.preview_tab(2); store.preview_row(0, 0); settle(60); frame("r110-updates");
        store.preview_tab(0); store.preview_row(1, 0); settle(60); frame("r110-discover");
    }
    /* 1.1.0: Send logs on a game's page, and the keyboard for its message. */
    if (want("logs"))
    {
        store.preview_open("PPSA92011"); settle(60); store.preview_focus(4); frame("l110-page-focus");
        store.preview_logs("", 0); frame("l110-dialog");
        store.preview_logs("The game freezes when I", 0, 0, "", true, 2, 3); frame("l110-keyboard");
        store.preview_logs("The game freezes when I open Create a Superstar and pick a face paint. Happens every time.", 2); frame("l110-typed");
        store.preview_logs("The game freezes when I open Create a Superstar and pick a face paint. Happens every time.", 2, 1); frame("l110-sending");
        store.preview_logs("The game freezes when I open Create a Superstar and pick a face paint. Happens every time.", 1, 2, "Sent. Thanks for helping."); frame("l110-sent");
        store.preview_logs("", 2, 3, "That's a lot of logs at once. Try again in an hour."); frame("l110-failed");
        store.preview_logs_close();
        store.preview_open("PPSA92007"); settle(60); store.preview_focus(1); frame("l110-page-not-installed");
        /* With the controller: X on Send logs, X on the message, type H i (caps first), Done. */
        using namespace porpoise::pad;
        store.preview_open("PPSA92011"); settle(30); store.preview_focus(4);
        press(BtnCross); settle(10); press(BtnCross); settle(10);
        press(BtnDown); press(BtnRight); press(BtnRight); press(BtnRight); press(BtnRight); press(BtnRight); press(BtnCross); /* h */
        press(BtnUp); press(BtnRight); press(BtnRight); press(BtnCross); /* i */
        press(BtnTriangle); press(BtnUp); press(BtnCross); press(BtnSquare); press(BtnCross); settle(10);
        frame("l110-input-kb");
        press(BtnCircle); settle(20); frame("l110-input-dialog");
        store.preview_logs_close();
    }
    /* 1.1.0, with the controller: X on Redeem a code, type 1 2 (Right, X), Square deletes
     * the 2, Down Down Down onto 0... then Open it from the unlocked box. */
    if (want("v110in"))
    {
        using namespace porpoise::pad;
        store.preview_row(0, 0); store.preview_settings(2); settle(30);
        press(BtnCross); settle(20);
        press(BtnCross); press(BtnRight); press(BtnCross); press(BtnSquare);
        press(BtnDown); press(BtnDown); press(BtnDown); press(BtnCross); press(BtnCross); settle(10);
        frame("r110-input");
        store.preview_keypad("", 0, 2, "Beta Test Game is unlocked. It's in your Library.", false, "PPSA99777");
        press(BtnCross); settle(60);
        frame("r110-open-it");
        press(BtnCircle); settle(60);
        frame("r110-open-it-back");
    }
    /* 2.0: categories, the Library, Customize, the title ID guard, Refresh, pins. Tab kinds:
     * Discover 0, Library 1, Settings 3, Games 4, Emulators 5, Apps 6. */
    if (want("v2"))
    {
        store.preview_tab(0); store.preview_row(0, 0); settle(90); frame("v2-discover");
        store.preview_row(1, 1); settle(30); frame("v2-discover-cats");
        store.preview_pin("PPSA94202"); store.preview_pin("PPSA64007"); store.preview_pin("PPSA99764");
        store.preview_row(2, 0); settle(30); frame("v2-discover-pinned");
        store.preview_row(4, 2); settle(40); frame("v2-discover-emulators-row");
        store.preview_category(4, 0, 0); settle(60); frame("v2-games");
        store.preview_category(4, 2, 0, true); settle(30); frame("v2-games-chip");
        store.preview_category(5, 0, 0); settle(60); frame("v2-emulators");
        store.preview_category(6, 0, 1); settle(60); frame("v2-apps");
        store.preview_category(7, 0, 0); settle(60); frame("v2-tools");
        store.preview_library(0, 2); settle(60); frame("v2-library");
        store.preview_prefs(1, false); store.preview_library(0, 1); settle(60); frame("v2-library-list");
        store.preview_prefs(1, true); settle(5); frame("v2-library-list-advanced");
        store.preview_prefs(0, false);
        store.preview_library(1, 0); settle(60); frame("v2-library-updates");
        store.preview_queue({"PPSA64008", "PPSA94202"}, 1); recomp::preview_job("install", "PPSA64007"); settle(10); frame("v2-library-updating");
        recomp::preview_job("", ""); store.preview_queue({}, 0);
        store.preview_library(2, 0); settle(60); frame("v2-library-betas");
        store.preview_customize(0); settle(60); frame("v2-customize");
        store.preview_customize(6); settle(10); frame("v2-customize-advanced");
        store.preview_open("PPSA94202"); settle(60); store.preview_clash("RPCS3", "PPSA97001", false); settle(10); frame("v2-clash");
        store.preview_clash("RPCS3", "PPSA97001", false, 1); frame("v2-clash-over");
        store.preview_clash("RPCS3", "PPSA97001", true); frame("v2-clash-pkg");
        store.preview_clash("Old Port", "", false); frame("v2-clash-cantmove");
        store.preview_clash_close(); store.preview_open("PPSA92011"); settle(60); frame("v2-page-moved");
        store.preview_tab(0); store.preview_row(0, 0); store.preview_refresh(1); settle(30); frame("v2-refreshing");
        store.preview_refresh(2); frame("v2-refreshed");
    }
    /* 2.0, stage 3 and 4: Link a phone, Sources, the sheet, the keyboard for an address, a
     * custom source's app, the charts and the sources' row on Discover, the report QR. */
    if (want("v2b"))
    {
        store.preview_tab(0); store.preview_row(2, 0); settle(90); frame("v2b-discover-top");
        store.preview_row(5, 0); settle(60); frame("v2b-discover-sources");
        store.preview_link(-1); settle(60); frame("v2b-link");
        store.preview_link(0); settle(10); frame("v2b-link-focus");
        setenv("PREVIEW_DEVICES", "2", 1); store.preview_link(1); settle(10); frame("v2b-link-devices");
        setenv("PREVIEW_LINK", "1", 1); store.preview_link(-1); settle(10); frame("v2b-link-waiting");
        setenv("PREVIEW_LINK", "3", 1); frame("v2b-link-error");
        setenv("PREVIEW_LINK", "2", 1); unsetenv("PREVIEW_DEVICES");
        store.preview_sources(-1); settle(60); frame("v2b-sources");
        store.preview_sources(0); store.preview_src_note("Added. Reading it now\xE2\x80\xA6", false); settle(10); frame("v2b-sources-add");
        store.preview_src_note("", false);
        store.preview_sources(1); settle(10); frame("v2b-sources-row");
        store.preview_sheet(2, "https://raw.githubusercontent.com/someone/ps5-lists/main/emulators.json", 2); settle(10); frame("v2b-sheet-source");
        store.preview_sheet(1, "drkn/ps5-ftp", 0); frame("v2b-sheet-phone");
        store.preview_sheet_close();
        store.preview_kb(1, "github.com/someone/mgba-p", 2, 9); settle(5); frame("v2b-kb-source");
        store.preview_kb(2, "It installs but crashes on start", 3, 2); frame("v2b-kb-report");
        store.preview_logs_close();
        store.preview_open("PPSA77001"); settle(60); frame("v2b-page-custom");
        store.preview_open("gh-1a2b3c4d5e"); settle(60); store.preview_focus(1); frame("v2b-page-custom-gh");
        store.preview_open("PPSA97771"); settle(60); frame("v2b-page-testing");
        store.preview_category(5, 0, 0); settle(60); frame("v2b-emulators");
        store.preview_open("PPSA92011"); settle(30);
        setenv("PREVIEW_REPORT", "R7K2QX", 1);
        store.preview_logs("The game freezes when I open Create a Superstar.", 1, 2, "Sent. Thanks for helping."); settle(10); frame("v2b-logs-report");
        store.preview_logs_close(); unsetenv("PREVIEW_REPORT");
        setenv("PREVIEW_TESTER", "1", 1);
        store.preview_general(4); settle(30); frame("v2b-general-tester");
        store.preview_settings(3); settle(30); frame("v2b-about");
        setenv("PREVIEW_ROOT", "/mnt/ext1/homebrew", 1);
        store.preview_prefs(0, true); store.preview_customize(7); settle(30); frame("v2b-customize-root");
        store.preview_open("PPSA92011"); settle(30); frame("v2b-page-root");
        unsetenv("PREVIEW_ROOT"); store.preview_prefs(0, false);
        store.preview_open("PPSA99764"); store.preview_focus(0); settle(60); frame("v2b-page-emulator");
        store.preview_open("PPSA97772"); store.preview_focus(0); settle(60); frame("v2b-page-app");
    }
    /* (2.2.2) The header's join between its words and its picture, still and part way through a turn. */
    if (want("seam"))
    {
        const std::vector<std::string> four = {"PPSA92011", "PPSA64007", "PPSA94202", "PPSA99314"};
        for (const char *style : {"carousel", "split", "spotlight"})
        {
            store.preview_header(style, four); store.preview_tab(0); store.preview_row(1, 0); settle(60);
            for (float f : {0.15f, 0.35f, 0.6f, 1.0f})
            {
                store.preview_slide(1, f);
                char name[64];
                std::snprintf(name, sizeof name, "seam-%s-%03d", style, int(f * 100));
                frame(name);
            }
        }
        store.preview_header("mosaic", four); store.preview_row(1, 0); settle(40); frame("seam-mosaic");
        store.preview_header("carousel"); store.preview_slide(0, 1.f);
    }
    /* (2.2.2) The Library's views, Downloads, where to install, storage, the app page's rows,
     * Customize and its tabs, Settings > ShadowMountPlus and Storage, What's new. With
     * PREVIEW_CATALOG=site/catalog222.json and CHARTS=site/charts222.json. */
    /* (2.2.3) Library is the whole store, My Apps what's on the console (with Drives); the patch notes
     * of a release whose body is HTML and long addresses. */
    if (want("v223"))
    {
        store.preview_tab(0); store.preview_row(1, 0); settle(90); frame("v223-discover");
        store.preview_category(8, 0, 0); settle(60); frame("v223-library");
        store.preview_category(8, 2, 0); store.preview_all_sort(1, false); settle(30); frame("v223-library-emulators-popular");
        store.preview_category(8, 0, 0); store.preview_all_sort(0, true); settle(30); frame("v223-library-sort-focus");
        store.preview_all_sort(0, false);
        store.preview_mine(0, 0, 0); settle(60); frame("v223-myapps");
        store.preview_mine(15, 0, 0); settle(60); frame("v223-myapps-scrolled");
        store.preview_library(1, 0); settle(60); frame("v223-myapps-updates");
        store.preview_console2(0, 0, 0, ""); settle(60); frame("v223-myapps-console");
        store.preview_drives(0); settle(60); frame("v223-myapps-drives");
        store.preview_drives(2); settle(60); frame("v223-myapps-drives-usb");
        /* Downloads: a long name, how far, the rest waiting; Refresh's note beside it. */
        recomp::preview_job("install", "PPSA92011"); store.preview_queue({"PPSA64008", "PPSA94202"}, 0);
        store.preview_tab(0); store.preview_row(1, 0); store.preview_refresh(2); settle(40); frame("v223-pill");
        store.preview_smp_row(-1); settle(30); frame("v223-settings-smp");
        store.preview_refresh(0);
        store.preview_customize(0); settle(30); frame("v223-customize");
        store.preview_customize(7); settle(40); frame("v223-customize-motion");
        store.preview_category(8, 0, 15); settle(60); frame("v223-library-scrolled");
        store.preview_shimmer(true); store.preview_category(8, 0, 0); settle(20); frame("v223-shimmer"); store.preview_shimmer(false);
        store.preview_open("PPSA64007"); store.preview_focus(0); settle(60); frame("v223-page");
        store.preview_related(0, 1); settle(60); frame("v223-page-related");
        store.preview_related(-1, 0); store.preview_scroll_page(0); store.preview_focus(3); settle(30); frame("v223-page-actions");
        store.preview_row(1, 0); recomp::preview_job("", "");
        if (const char *ra = std::getenv("PREVIEW_RA_NOTES"))
        {
            setenv("PREVIEW_NOTES", ra, 1);
            store.preview_open("PPSA99764"); settle(60); frame("v223-notes-page");
            store.preview_notes(2); settle(10); frame("v223-notes-open");
            int lines = 0;
            const float over = store.preview_notes_overflow(&lines);
            std::printf("notes check: %d lines, widest goes %.1f px past its box%s\n", lines, over, over > 0.5f ? " (FAIL)" : " (ok)");
            store.preview_notes(2, 12); settle(10); frame("v223-notes-scrolled");
            store.preview_notes(0);
            unsetenv("PREVIEW_NOTES");
        }
    }
    if (want("v230"))
    {
        /* (2.3.0) Upload from your phone, a game's saves, the phone's requests, Send logs' category,
         * Back up saves first, Storage's new row. */
        store.preview_open("PPSA92011"); store.preview_focus(0); settle(60); frame("v230-page-saves-row");
        store.preview_picker("game", "/data"); settle(30); frame("v230-chooser-phone-row");
        store.preview_upload(0, 0); settle(10); frame("v230-upload-starting");
        recomp::ReceiverStatus st; st.known = true; st.state = "listening"; st.ip = "192.168.1.42"; st.port = 8380;
        store.preview_upload_status(st, "482913"); settle(10); frame("v230-upload-waiting");
        st.state = "receiving"; st.file = "SmackDown vs Raw 2011.iso"; st.bytes = 3ull << 30; st.total = 7ull << 30; st.speed = 41ull << 20;
        store.preview_upload_status(st, "482913"); settle(10); frame("v230-upload-receiving");
        st.state = "listening"; st.ip.clear(); st.file.clear();
        store.preview_upload_status(st, "482913"); settle(10); frame("v230-upload-no-ip");
        st.state = "locked"; st.ip = "192.168.1.42"; st.error = "Too many wrong codes. Close this screen and open it again for a new code.";
        store.preview_upload_status(st, "482913"); settle(10); frame("v230-upload-locked");
        store.preview_panel_close();
        std::vector<recomp::Backup> bl(3);
        bl[0].file = "PPSA92011 2026-10-20 191500.zip"; bl[0].made = "2026-10-20T19:15:00Z"; bl[0].mtime = 1792523700; bl[0].where = "Console storage"; bl[0].ok = true; bl[0].version = "1.0.0"; bl[0].size = 4ull << 20;
        bl[1] = bl[0]; bl[1].file = "PPSA92011 2026-10-18 101200 auto.zip"; bl[1].mtime = 1792318320; bl[1].auto_made = true; bl[1].size = 3ull << 20;
        bl[2] = bl[0]; bl[2].where = "USB drive 1"; bl[2].usb = true; bl[2].mtime = 1792232400; bl[2].size = 3ull << 20;
        store.preview_saves(bl, 0); settle(10); frame("v230-saves");
        store.preview_saves(bl, 3); settle(10); frame("v230-saves-row");
        store.preview_saves(bl, 3, 3, 1); settle(10); frame("v230-saves-choose");
        store.preview_saves(bl, 3, 1, 1); settle(10); frame("v230-saves-restore");
        store.preview_saves({}, 0); settle(10); frame("v230-saves-empty");
        store.preview_upload(2, -1); store.preview_upload_status(st, "482913"); settle(10); frame("v230-saves-to-phone");
        store.preview_panel_close();
        store.preview_confirm(2); store.preview_backup_first(true); settle(20); frame("v230-delete-backup-first");
        store.preview_backup_first(false); settle(5); frame("v230-delete-backup-off");
        store.preview_backup_first(true); store.preview_row(1, 0);
        store.preview_open("PPSA92011");
        store.preview_logs("", 0, 0, "", false, 1, 0, -1); settle(20); frame("v230-logs-empty");
        store.preview_logs("It", 1, 0, "", false, 1, 0, 1); settle(20); frame("v230-logs-not-ready");
        store.preview_logs("The game freezes when I open Create a Superstar.", 3, 0, "", false, 1, 0, 1); settle(20); frame("v230-logs-ready");
        store.preview_logs_close();
        recomp::LinkAction la; la.kind = "delete"; la.id = 7; la.app = "PPSA92011";
        recomp::ConsoleApp ca; ca.folder = "/data/homebrew/PPSA92011"; ca.name = "SmackDown vs. Raw 2011"; ca.size = 7516192768LL; ca.root = "/data/homebrew";
        store.preview_ask(la, ca); settle(10); frame("v230-phone-delete");
        la.kind = "move"; la.to = "/mnt/usb0/homebrew"; store.preview_ask(la, ca); settle(10); frame("v230-phone-move");
        store.preview_panel_close(); store.preview_row(1, 0);
        store.preview_storage_row(2); settle(30); frame("v230-settings-storage");
    }
    if (want("v231"))
    {
        /* (2.3.0) round 2: Ready to play, likes, mods, tester feedback, collections, Most liked, search,
         * Restore my apps, Move from Drives. */
        store.preview_open("PPSA92011"); store.preview_focus(0); settle(80); frame("v231-page-ready-like-mods");
        store.preview_mods(0); settle(10); frame("v231-mods");
        store.preview_mods(1, 1); settle(10); frame("v231-mods-ask");
        store.preview_panel_close();
        store.preview_feedback("", -1, 0); settle(20); frame("v231-feedback-empty");
        store.preview_feedback("Crashes when I open the second level.", 1, 3); settle(20); frame("v231-feedback-ready");
        store.preview_logs_close();
        store.preview_tab(0); store.preview_row_titled("Starter pack", 1); settle(90); frame("v231-discover-collection");
        store.preview_row_titled("Most liked", 0); settle(40); frame("v231-discover-most-liked");
        store.preview_collection("starter"); settle(20); frame("v231-collection");
        store.preview_collection("starter", 1, 1); settle(10); frame("v231-collection-where");
        store.preview_panel_close();
        store.preview_search("", false); settle(40); frame("v231-library-search-pill");
        store.preview_search("ga", true); settle(40); frame("v231-library-search-typing");
        store.preview_search("perfect", false); settle(40); frame("v231-library-search-results");
        store.preview_search("zzz", false); settle(40); frame("v231-library-search-none");
        store.preview_search("", false);
        store.preview_storage_row(3); settle(30); frame("v231-settings-storage");
        store.preview_myapps(0, {}); settle(10); frame("v231-myapps");
        recomp::MyAppsList l; l.from = "Ruben's iPhone"; l.made = "2026-10-20T19:00:00Z";
        l.apps = {{"PPSA92011", "SmackDown vs. Raw 2011", "1.0.0"}, {"PPSA64007", "Perfect Dark", "2.0.0"}, {"PPSA97772", "", ""}, {"PPSA99764", "", ""}, {"GONE01", "An old app", "1.0"}};
        store.preview_myapps(1, l); settle(10); frame("v231-myapps-list");
        store.preview_panel_close();
        store.preview_console2(0, 0, 0, ""); settle(30);
        store.preview_drives(0, 1, 0); settle(60); frame("v231-drives-apps");
        store.preview_drive_move(0); settle(10); frame("v231-drives-move");
    }
    if (want("v222"))
    {
        store.preview_pin("PPSA64007"); store.preview_pin("PPSA99764"); store.preview_pin("PPSA97772"); store.preview_pin("PPSA92011");
        store.preview_prefs2(0, true); store.preview_header("carousel"); store.preview_tab(0); store.preview_row(1, 0); settle(90);
        frame("v222-discover-icons-blue");
        store.preview_row(2, 1); settle(40); frame("v222-discover-favorites");
        store.preview_row(5, 0); settle(40); frame("v222-discover-top-emulators");
        store.preview_prefs2(1, true); store.preview_row(1, 0); settle(40); frame("v222-discover-icons-colorful");
        store.preview_prefs2(0, true);
        store.preview_mine(0, 0, 0, true); settle(60); frame("v222-mine-grid-row");
        store.preview_mine(2, 0, 1); settle(60); frame("v222-mine-list");
        store.preview_mine(0, 1, 0); settle(60); frame("v222-mine-favorites");
        store.preview_mine(0, 0, 0);
        store.preview_console2(0, 0, 0, "all"); settle(60); frame("v222-console-grid");
        store.preview_console2(0, 0, 0, "all", 2); settle(30); frame("v222-console-row");
        store.preview_console2(2, 1, 0, "all"); settle(60); frame("v222-console-list");
        store.preview_console2(0, 0, 1, "all", 2); settle(60); frame("v222-console-biggest");
        store.preview_console2(0, 0, 3, "/mnt/usb0/homebrew", 3); settle(60); frame("v222-console-usb");
        store.preview_console2(3, 0, 0, "all");
        store.preview_select({"/data/homebrew/PPSA99203", "/mnt/usb0/homebrew/PPSA99251", "/data/homebrew/old-port-backup"}); settle(60);
        frame("v222-console-select");
        store.preview_panel(6, 1); settle(10); frame("v222-delete-confirm");
        store.preview_panel_close(); store.preview_select_off();
        store.preview_console2(0, 0, 0, "all"); store.preview_panel(3, 0); settle(30); frame("v222-storage");
        store.preview_panel_close();
        store.preview_library(1, 0); settle(60); frame("v222-updates");
        store.preview_library(2, 0); settle(60); frame("v222-betas");
        /* Downloads: one going, two waiting, one done, one stopped on a question. */
        recomp::preview_job("install", "PPSA64008");
        store.preview_queue({"PPSA94202", "PPSA99764"}, 0);
        store.preview_finished("PPSA92007", 0, "Installed 0.9.1");
        store.preview_finished("PPSA99320", 2, "Needs your answer: another app has its title ID");
        store.preview_tab(0); store.preview_row(1, 0); settle(40); frame("v222-discover-downloading");
        store.preview_panel(1, 1); settle(10); frame("v222-queue");
        store.preview_panel_close();
        store.preview_open("PPSA94202"); settle(60); frame("v222-page-queued");
        recomp::preview_job("", "");
        /* Where to install a new app. */
        store.preview_open("PPSA99314"); settle(60); frame("v222-page-new");
        store.preview_place("PPSA99314", 0); settle(10); frame("v222-place");
        setenv("PREVIEW_USB_FREE_MB", "150", 1); store.preview_place("PPSA99314", 2); settle(10); frame("v222-place-usb-full");
        unsetenv("PREVIEW_USB_FREE_MB"); store.preview_panel_close();
        /* An app's page: the star, Auto-update, and the rows under it. */
        store.preview_auto({"PPSA64007"}, false);
        store.preview_open("PPSA64007"); settle(60); frame("v222-page-top");
        store.preview_related(0, 1); settle(60); frame("v222-page-related");
        store.preview_related(2, 0); settle(60); frame("v222-page-related-author");
        store.preview_open("PPSA92011"); settle(60); frame("v222-page-2011");
        /* Customize, its tabs. */
        store.preview_row(0, 0); store.preview_customize(1); settle(30); frame("v222-customize");
        store.preview_customize(9); settle(30); frame("v222-customize-scrolled");
        store.preview_panel(5, 1); settle(10); frame("v222-tabs");
        store.preview_panel_close();
        store.preview_tabs({"emulators", "games", "tools"}, true); store.preview_tab(0); settle(60); frame("v222-tabs-custom-bar");
        store.preview_tabs({}, false);
        /* Settings. */
        store.preview_general(1); settle(30); frame("v222-settings-general");
        setenv("PREVIEW_SMP_VERSION", "1.7beta4", 1); store.preview_smp_row(0); settle(30); frame("v222-settings-smp-old");
        setenv("PREVIEW_SMP_VERSION", "1.7-beta5fix1", 1); store.preview_smp_row(1); settle(30); frame("v222-settings-smp-current");
        setenv("PREVIEW_SMP_STATE", "0", 1); store.preview_smp_row(2); settle(30); frame("v222-settings-smp-off");
        setenv("PREVIEW_SMP_STATE", "1", 1); unsetenv("PREVIEW_SMP_VERSION");
        recomp::preview_job("smpget", ""); store.preview_settings_note("Getting ShadowMountPlus 1.7-beta5fix1 from GitHub\xE2\x80\xA6", false);
        store.preview_smp_row(0); settle(10); frame("v222-settings-smp-getting");
        recomp::preview_job("", ""); store.preview_settings_note("", false);
        store.preview_storage_row(0); settle(30); frame("v222-settings-storage");
        store.preview_settings_note("Cleared 1.3 GB from the download cache.", false); frame("v222-settings-storage-cleared");
        store.preview_settings_note("", false);
        store.preview_settings(3); settle(30); frame("v222-settings-about");
        store.preview_panel(4, 0); settle(10); frame("v222-whats-new");
        store.preview_panel_close();
    }
    /* 2.1: Discover's header styles, a part of the store sorted, Versions (a GitHub app's and a
     * beta's), an app kept at an older version, a beta's notes, and where an app downloads from
     * changed. With PREVIEW_NOTES (releases with their files), PREVIEW_NEWEST and PREVIEW_HELD. */
    if (want("s21"))
    {
        store.preview_tab(0); store.preview_row(0, 0); settle(90); frame("v21-carousel");
        store.preview_header("spotlight"); store.preview_row(0, 0); settle(30); frame("v21-spotlight");
        store.preview_row(1, 1); settle(40); frame("v21-spotlight-below");
        store.preview_header("split", {"PPSA92011", "PPSA64007", "PPSA94202", "PPSA99314"}); store.preview_row(0, 0); settle(30); frame("v21-split");
        store.preview_row(0, 2); settle(40); frame("v21-split-card");
        store.preview_header("split", {"PPSA92011", "PPSA64007"}); store.preview_row(0, 0); settle(30); frame("v21-split-two");
        {
            /* With the controller: Up from Tools into the split header's bottom card, Up, Left onto the
             * banner, Right, then Down along the cards and out to the buttons. */
            using namespace porpoise::pad;
            store.preview_header("split", {"PPSA92011", "PPSA64007", "PPSA94202", "PPSA99314"});
            store.preview_row(1, 3); settle(10); press(BtnUp); settle(30); frame("v21-split-up-from-tools");
            press(BtnUp); press(BtnLeft); settle(30); frame("v21-split-left-to-banner");
            press(BtnRight); press(BtnDown); press(BtnDown); press(BtnDown); settle(30); frame("v21-split-down-out");
            store.preview_header("mosaic"); store.preview_row(1, 3); settle(10); press(BtnUp); settle(30); frame("v21-mosaic-up-from-tools");
            press(BtnUp); settle(20); press(BtnLeft); settle(30); frame("v21-mosaic-up-left");
        }
        store.preview_header("mosaic"); store.preview_row(0, 0); settle(40); frame("v21-mosaic");
        store.preview_row(0, 2); settle(40); frame("v21-mosaic-small");
        store.preview_header("none"); store.preview_tab(0); store.preview_row(0, 0); settle(40); frame("v21-none");
        store.preview_header("carousel");
        store.preview_sort(0, "az"); store.preview_category(4, 0, 0); settle(60); frame("v21-games-az");
        store.preview_sort(0, "installs"); store.preview_category(4, 0, 0); settle(30); frame("v21-games-installs");
        store.preview_sort(0, "new"); store.preview_category(4, 0, 0); settle(30); frame("v21-games-new");
        store.preview_sort(0, "az"); store.preview_tab(0); store.preview_row(3, 0); settle(40); frame("v21-discover-category-az");
        store.preview_sort(0, "manual");
        /* Versions on SvR 2011's page (installed: Open, Delete, Send logs, Versions). */
        store.preview_open("PPSA92011"); settle(60); store.preview_focus(3); frame("v21-page-versions-focus");
        store.preview_versions(6); settle(5); frame("v21-versions");
        store.preview_versions(8); settle(5); frame("v21-versions-scrolled");
        store.preview_versions(3, true); settle(5); frame("v21-versions-ask");
        store.preview_versions(0, true); settle(5); frame("v21-versions-ask-newest");
        store.preview_versions_close();
        const char *notes = std::getenv("PREVIEW_NOTES");
        const std::string keep_notes = notes ? notes : "";
        unsetenv("PREVIEW_NOTES"); store.preview_versions(0); settle(5); frame("v21-versions-offline");
        store.preview_versions_close();
        if (!keep_notes.empty()) setenv("PREVIEW_NOTES", keep_notes.c_str(), 1);
        /* Not installed: Versions beside Send logs; the newest picked. */
        store.preview_open("PPSA94002"); settle(60); store.preview_focus(2); frame("v21-page-not-installed-versions");
        store.preview_versions(0, true); settle(5); frame("v21-versions-ask-not-installed");
        store.preview_versions_close();
        /* Kept at 1.0.0: its page still offers the newest; the Library says it's kept. */
        setenv("PREVIEW_HELD", "PPSA92011=1.0.0", 1);
        store.preview_open("PPSA92011"); settle(60); store.preview_focus(0); frame("v21-page-kept");
        store.preview_row(0, 0); store.preview_prefs(1, false); store.preview_library(0, 5); settle(60); frame("v21-library-kept");
        store.preview_library(1, 0); settle(60); frame("v21-updates-kept");
        store.preview_prefs(0, false); store.preview_library(0, 0); settle(60); frame("v21-library-kept-tiles");
        unsetenv("PREVIEW_HELD");
        /* A beta: its notes for this build, its builds as Versions. */
        store.preview_open("PPSA69424"); settle(60); store.preview_focus(0); frame("v21-beta-page");
        store.preview_focus(3); frame("v21-beta-page-versions-focus");
        store.preview_versions(0); settle(5); frame("v21-beta-versions");
        store.preview_versions(1, true); settle(5); frame("v21-beta-versions-ask");
        store.preview_versions_close();
        store.preview_notes(2); frame("v21-beta-notes");
        store.preview_notes(0);
        {
            const char *inst = std::getenv("PREVIEW_INSTALLED");
            const std::string keep_inst = inst ? inst : "";
            setenv("PREVIEW_INSTALLED", "PPSA69424=0.9.2", 1);
            setenv("PREVIEW_HELD", "PPSA69424=0.9.2", 1);
            store.preview_open("PPSA69424"); settle(60); store.preview_focus(0); frame("v21-beta-kept");
            store.preview_versions(1); settle(5); frame("v21-beta-kept-versions");
            store.preview_versions(0, true); settle(5); frame("v21-beta-kept-ask-newest");
            store.preview_versions_close();
            store.preview_row(0, 0); store.preview_library(2, 0); settle(60); frame("v21-betas-kept");
            unsetenv("PREVIEW_HELD");
            if (!keep_inst.empty()) setenv("PREVIEW_INSTALLED", keep_inst.c_str(), 1);
        }
        /* Where SvR 2011 downloads from changed. */
        store.preview_open("PPSA92011"); settle(60); store.preview_moved("someone/SvR2011-PS5", "elripalda/SvR2011-Recomp-PS5"); settle(5);
        frame("v21-moved");
        store.preview_moved("someone/SvR2011-PS5", "elripalda/SvR2011-Recomp-PS5", 0); frame("v21-moved-update");
        store.preview_moved_close();
    }
    return 0;
}
