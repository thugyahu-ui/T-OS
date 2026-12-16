#ifndef TOS_UAPI_H
#define TOS_UAPI_H

#include "tos_ipc.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TOS_UAPI_MAGIC   0x544F5355u /* "TOSU" */
#define TOS_UAPI_VERSION 1u
#define TOS_UAPI_MAX_PAYLOAD 1024u

typedef enum {
    TOS_UAPI_NOP            = 0,
    TOS_UAPI_NOTIFY         = 1,
    TOS_UAPI_LAUNCH_APP     = 2,
    TOS_UAPI_OPEN_URL       = 3,
    TOS_UAPI_CLIPBOARD_SET  = 4,
    TOS_UAPI_SET_VOLUME     = 5,
    TOS_UAPI_SET_BRIGHTNESS = 6
} TosUapiOpcode;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t opcode;
    uint32_t payload_len;
    uint32_t flags;
} TosUapiMsgHeader;

typedef struct {
    char title[64];
    char message[256];
} TosUapiNotifyPayload;

typedef struct {
    char text[512];
} TosUapiTextPayload;

typedef struct {
    int32_t value;
} TosUapiIntPayload;

/* Attaches a T OS app or plugin to the desktop shell IPC channel via TOS_IPC_FD */
static inline int tos_uapi_connect(TosIpcChannel* ch) {
    if (!ch) return -1;
    memset(ch, 0, sizeof(*ch));
    ch->fd = -1;
    const char* fd_env = getenv("TOS_IPC_FD");
    if (!fd_env || !fd_env[0]) return -1;
    char* endp = NULL;
    long fd = strtol(fd_env, &endp, 10);
    if (!endp || *endp != '\0' || fd < 0 || fd > 1048576) return -1;
    return tos_ipc_attach(ch, (int)fd);
}

static inline int tos_uapi_send(TosIpcChannel* ch, uint16_t opcode, const void* payload, uint32_t payload_len) {
    if (!ch || !ch->hdr || payload_len > TOS_UAPI_MAX_PAYLOAD) return -1;
    if (payload_len > 0 && !payload) return -1;

    uint32_t total = (uint32_t)sizeof(TosUapiMsgHeader) + payload_len;
    if (tos_ipc_available_write(ch) < total) return -1;

    TosUapiMsgHeader hdr;
    hdr.magic = TOS_UAPI_MAGIC;
    hdr.version = TOS_UAPI_VERSION;
    hdr.opcode = opcode;
    hdr.payload_len = payload_len;
    hdr.flags = 0;

    if (tos_ipc_write(ch, &hdr, (uint32_t)sizeof(hdr)) != (uint32_t)sizeof(hdr)) return -1;
    if (payload_len > 0) {
        if (tos_ipc_write(ch, payload, payload_len) != payload_len) return -1;
    }
    return 0;
}

static inline int tos_uapi_notify(TosIpcChannel* ch, const char* title, const char* message) {
    TosUapiNotifyPayload p;
    memset(&p, 0, sizeof(p));
    if (title) snprintf(p.title, sizeof(p.title), "%s", title);
    if (message) snprintf(p.message, sizeof(p.message), "%s", message);
    return tos_uapi_send(ch, TOS_UAPI_NOTIFY, &p, (uint32_t)sizeof(p));
}

static inline int tos_uapi_launch_app(TosIpcChannel* ch, const char* app_id) {
    if (!app_id || !app_id[0]) return -1;
    TosUapiTextPayload p;
    memset(&p, 0, sizeof(p));
    snprintf(p.text, sizeof(p.text), "%s", app_id);
    return tos_uapi_send(ch, TOS_UAPI_LAUNCH_APP, &p, (uint32_t)sizeof(p));
}

static inline int tos_uapi_open_url(TosIpcChannel* ch, const char* url) {
    if (!url || !url[0]) return -1;
    TosUapiTextPayload p;
    memset(&p, 0, sizeof(p));
    snprintf(p.text, sizeof(p.text), "%s", url);
    return tos_uapi_send(ch, TOS_UAPI_OPEN_URL, &p, (uint32_t)sizeof(p));
}

static inline int tos_uapi_set_clipboard(TosIpcChannel* ch, const char* text) {
    if (!text) return -1;
    TosUapiTextPayload p;
    memset(&p, 0, sizeof(p));
    snprintf(p.text, sizeof(p.text), "%s", text);
    return tos_uapi_send(ch, TOS_UAPI_CLIPBOARD_SET, &p, (uint32_t)sizeof(p));
}

static inline int tos_uapi_set_volume(TosIpcChannel* ch, int percent) {
    TosUapiIntPayload p;
    p.value = percent;
    return tos_uapi_send(ch, TOS_UAPI_SET_VOLUME, &p, (uint32_t)sizeof(p));
}

static inline int tos_uapi_set_brightness(TosIpcChannel* ch, int percent) {
    TosUapiIntPayload p;
    p.value = percent;
    return tos_uapi_send(ch, TOS_UAPI_SET_BRIGHTNESS, &p, (uint32_t)sizeof(p));
}

#ifdef __cplusplus
}
#endif

#endif /* TOS_UAPI_H */
