/* The PS5 pop-ups the installer and the launcher show: RecompStore's icon, a short title, and one line
 * under it, laid out by the system like its own. In C, for both.
 *
 * sceNotificationSend takes the layout as JSON (the PS5 Payload SDK's samples/notify). Its picture has to be
 * a file the system's own menus can open, which see /data as /user/data. Where the system doesn't take it,
 * the kernel's plain pop-up says the same.
 *
 * Keep the title under about 22 letters: that's one line. Include it once, after log_line and the two
 * functions it calls are declared.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef RS_TOAST_H
#define RS_TOAST_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define RS_TOAST_ICON RECOMP_DIR "/toast-icon.png"

typedef struct
{
    int32_t type, req_id, priority, msg_id, target_id, user_id, unk1, unk2, app_id, error_num, unk3;
    uint8_t use_icon_image_uri;
    char message[1024];
    char icon_uri[1024];
    char unk[1024];
    uint8_t pad[3];
} __attribute__((packed)) rs_kernel_toast_t;
typedef char rs_kernel_toast_is_0xc30_bytes[sizeof(rs_kernel_toast_t) == 0xc30 ? 1 : -1];

static const unsigned char rs_toast_icon[] = {
#include "toast_icon.inc"
};

/* The picture, written the first time (and again if it isn't the one here). */
static int rs_toast_icon_ready(void)
{
    struct stat st;
    if (stat(RS_TOAST_ICON, &st) == 0 && (size_t)st.st_size == sizeof rs_toast_icon)
        return 1;
    FILE *f = fopen(RS_TOAST_ICON ".tmp", "wb");
    if (!f)
        return 0;
    const size_t n = fwrite(rs_toast_icon, 1, sizeof rs_toast_icon, f);
    return fclose(f) == 0 && n == sizeof rs_toast_icon && rename(RS_TOAST_ICON ".tmp", RS_TOAST_ICON) == 0;
}

/* Text inside a JSON string: cut at the end of a letter when it doesn't fit. */
static void rs_toast_quote(char *out, size_t cap, const char *text)
{
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
    {
        if ((*p & 0xC0) != 0x80 && o + 8 > cap)
            break;
        if (*p == '"' || *p == '\\')
            out[o++] = '\\';
        out[o++] = (char)(*p < 0x20 ? ' ' : *p);
    }
    out[o] = '\0';
}

static void rs_toast(const char *title, const char *line, unsigned base_id)
{
    static unsigned count = 0;
    char head[200], sub[600], icon[200] = "", created[40];
    static char json[2400];
    rs_toast_quote(head, sizeof head, title);
    rs_toast_quote(sub, sizeof sub, line);
    const time_t now = time(NULL);
    struct tm tm;
    gmtime_r(&now, &tm);
    strftime(created, sizeof created, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    if (rs_toast_icon_ready())
        snprintf(icon, sizeof icon, "\"icon\":{\"type\":\"Url\",\"parameters\":{\"url\":\"/user%s\"}},", RS_TOAST_ICON);
    /* previewDisabled: what's shown instead when the player hides what pop-ups say. */
    snprintf(json, sizeof json,
             "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"Downloads\","
             "\"useCaseId\":\"IDC\",\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,"
             "\"viewData\":{%s\"message\":{\"body\":\"%s\"},\"subMessage\":{\"body\":\"%s\"}},"
             "\"platformViews\":{\"previewDisabled\":{\"viewData\":{%s\"message\":{\"body\":\"RecompStore\"}}}}},"
             "\"createdDateTime\":\"%s\",\"localNotificationId\":\"%u\"}",
             icon, head, sub, icon, created, base_id + ((unsigned)now % 800000u) * 1000u + (count++ % 1000u));
    if (sceNotificationSend(0xFE, true, json) != 0)
    {
        static rs_kernel_toast_t req;
        memset(&req, 0, sizeof req);
        snprintf(req.message, sizeof req.message, "%s\n%s", title, line);
        sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
    }
    log_line("toast: %s. %s", title, line);
}

#endif
