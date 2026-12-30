/* iccoa_common.h - ICCOA CarLink receiver: what every part of the protocol shares.
 *
 * Platform free (C11, no C library needed beyond <stdint.h>/<stddef.h>): the same file is
 * built for the head unit (Windows CE, ARM) and for the tests on this computer.
 *
 * The protocol facts below were learnt from the open source Touareg ICCOA implementation
 * (luanqibazao0123-bot/touareg-iccoa, GPL-2.0) and from its documentation. No code of that
 * project is used here; everything is written anew for this program, under the GPL-3.0 of
 * SensusCarPlay (see NOTICE.txt). */
#ifndef ICCOA_COMMON_H
#define ICCOA_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- error codes ------------------------------------------------------------ */

enum {
    ICCOA_OK = 0,
    ICCOA_ERR_ARG = -1,
    ICCOA_ERR_ROOM = -2,          /* output buffer too small */
    ICCOA_ERR_SHORT = -3,         /* input too short / needs more bytes */
    ICCOA_ERR_CRC = -4,
    ICCOA_ERR_WIRE = -5,          /* not the shape a message of this kind has */
    ICCOA_ERR_CRYPTO = -6,
    ICCOA_ERR_PIN = -7,
    ICCOA_ERR_IO = -8,
    ICCOA_ERR_AGAIN = -9
};

/* ---- byte order ------------------------------------------------------------- */

static inline uint16_t iccoa_get16be(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] << 8 | p[1]);
}
static inline uint32_t iccoa_get32be(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline uint64_t iccoa_get64be(const uint8_t *p) {
    return (uint64_t)iccoa_get32be(p) << 32 | iccoa_get32be(p + 4);
}
static inline void iccoa_put16be(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static inline void iccoa_put32be(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline void iccoa_put64be(uint8_t *p, uint64_t v) {
    iccoa_put32be(p, (uint32_t)(v >> 32)); iccoa_put32be(p + 4, (uint32_t)v);
}
static inline uint16_t iccoa_get16le(const uint8_t *p) {
    return (uint16_t)(p[0] | (uint16_t)p[1] << 8);
}
static inline uint32_t iccoa_get32le(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static inline void iccoa_put16le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static inline void iccoa_put32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* ---- the logical ports ------------------------------------------------------
 * Wired (USB AOA): each is a channel of the 8-byte mux on the cable (iccoa_mux.h).
 * Wireless (Wi-Fi): the same numbers are TCP or UDP ports, and there is no mux.   */

enum {
    ICCOA_PORT_AUTH = 57209,      /* UCar; the car listens (TCP server) */
    ICCOA_PORT_CONTROL = 57219,   /* UCar; the car connects (client) */
    ICCOA_PORT_MEDIA = 57229,     /* UCar; AES-GCM audio down, microphone up */
    ICCOA_PORT_SENSOR = 57239,    /* UCar; the car sends gear, lights, lux */
    ICCOA_PORT_CERT = 57249,      /* UCar; the car's certificate (vivo needs it) */
    ICCOA_PORT_VIDEO_EXT = 57259, /* declared on the cable, unused */
    ICCOA_PORT_RTSP = 7236,       /* plain text RTSP */
    ICCOA_PORT_RTP = 15550,       /* RTP / MPEG-TS: UDP, or u16be+RTP over TCP */
    ICCOA_PORT_UIBC = 4321        /* JSON, optionally wrapped in GCM */
};

/* ---- what the car calls itself on the cable --------------------------------- */

#define ICCOA_AOA_MANUFACTURER  "ICCOA"
#define ICCOA_AOA_MODEL         "CarLink"
#define ICCOA_AOA_DESCRIPTION   "ICCOA CarLink"
#define ICCOA_AOA_VERSION       "1.0.0"
#define ICCOA_AOA_URI           "http://www.iccoa.cn/"

/* Android Open Accessory, the control requests the car makes on endpoint 0.
 * (Standard AOA 2.0; bRequestType is always 0x40 = vendor, recipient device.) */
enum {
    ICCOA_AOA_REQ_GET_PROTOCOL = 51,   /* IN, u16le */
    ICCOA_AOA_REQ_SEND_STRING = 52,    /* OUT, the string and its last NUL, wIndex = which */
    ICCOA_AOA_REQ_START = 53           /* OUT, nothing; wIndex = 0 */
};

/* After START the phone comes back as one of these (its maker's number is Google's,
 * ICCOA_USB_VID_GOOGLE, further down). */
enum {
    ICCOA_AOA_PID_2D00 = 0x2D00,
    ICCOA_AOA_PID_2D01 = 0x2D01,
    ICCOA_AOA_PID_2D04 = 0x2D04,
    ICCOA_AOA_PID_2D05 = 0x2D05
};

/* The interface the mux runs on: vendor specific, no class, no protocol.
 * Never 0xFF/0x42/0x01 (ADB) and never a USB audio interface. */
enum {
    ICCOA_AOA_IF_CLASS = 0xFF,
    ICCOA_AOA_IF_SUBCLASS = 0xFF,
    ICCOA_AOA_IF_PROTOCOL = 0x00
};

/* ---- the mux on the cable ---------------------------------------------------
 * Every frame is an 8-byte big endian head and its bytes:
 *     u32be channel_id   (1 = the control channel; 2..240 = a port that was opened)
 *     u32be payload_len  (at most ICCOA_MUX_MAX_PAYLOAD)
 *     payload, on the wire padded to 8 bytes when shorter, but only payload_len is handed up.
 * The head and the body go in two separate writes to the phone, never one (Android's
 * f_accessory.c reads 8 bytes first, then the body). */
enum {
    ICCOA_MUX_HEAD = 8,
    ICCOA_MUX_CH_CONTROL = 1,
    ICCOA_MUX_CH_FIRST = 2,
    ICCOA_MUX_CH_LAST = 240,
    ICCOA_MUX_MAX_PAYLOAD = 64u * 1024u * 1024u
};

/* What travels on the control channel (channel 1): which port to open, which channel
 * carries it. 10 bytes: i32be port, i32be channel (-1: let the other side pick),
 * u8 socket_type, u8 msg_type. */
enum {
    ICCOA_SOCK_SERVER = 1,
    ICCOA_SOCK_CLIENT = 2,
    ICCOA_SOCK_CLOSE = 3
};
enum {
    ICCOA_SOCKMSG_UCAR = 1,
    ICCOA_SOCKMSG_RAW = 2
};

/* ---- the version, and what the car does with the phone's pictures ----------- */

/* The protocol version goes in a message as (major << 8) | minor. */
enum {
    ICCOA_PROTO_VER_1_0 = 0x0101,
    ICCOA_PROTO_VER_1_5 = 0x0501,
    ICCOA_PROTO_VER_1_7 = 0x0701
};

enum {
    ICCOA_WORKMODE_NORMAL_CAST = 0x01,     /* the whole screen */
    ICCOA_WORKMODE_APP_FULLSCREEN = 0x04,
    ICCOA_WORKMODE_APP_WINDOW = 0x08
};

enum {
    ICCOA_DAYNIGHT_UNKNOWN = 0,
    ICCOA_DAYNIGHT_DAY = 1,
    ICCOA_DAYNIGHT_NIGHT = 2
};

/* The picture the car asks for, before the phone chooses its own. 16-aligned. */
enum {
    ICCOA_VIDEO_W = 1664,
    ICCOA_VIDEO_H = 736,
    ICCOA_VIDEO_DPI = 240,
    ICCOA_VIDEO_FPS_WIRED = 60,
    ICCOA_VIDEO_FPS_WIRELESS = 30
};

/* ---- what the phone is, by the number its maker gave it -------------------- */

enum {
    ICCOA_USB_VID_SAMSUNG = 0x04E8,
    ICCOA_USB_VID_GOOGLE = 0x18D1,
    ICCOA_USB_VID_OPPO = 0x22D9,
    ICCOA_USB_VID_ONEPLUS = 0x2A70,
    ICCOA_USB_VID_REALME = 0x2AE5,
    ICCOA_USB_VID_XIAOMI = 0x2717,
    ICCOA_USB_VID_VIVO = 0x2D95,
    ICCOA_USB_VID_MEIZU = 0x2A45,
    ICCOA_USB_VID_HTC = 0x0BB4,
    ICCOA_USB_VID_HONOR = 0x29A9,
    ICCOA_USB_VID_HONOR2 = 0x351D,
    ICCOA_USB_VID_ZTE = 0x19D2,
    ICCOA_USB_VID_LENOVO = 0x17EF,
    ICCOA_USB_VID_MOTOROLA = 0x22B8,
    ICCOA_USB_VID_SONY = 0x0FCE
};

/* Never touched: another receiver, another protocol, or a Bluetooth stick. */
enum {
    ICCOA_USB_VID_APPLE = 0x05AC,
    ICCOA_USB_VID_HUAWEI = 0x12D1,
    ICCOA_USB_VID_HONOR_HICAR = 0x339B,
    ICCOA_USB_VID_REALTEK = 0x0BDA
};

/* What the phone is, as far as the protocol cares: some phones take a different
 * road at AUTH and at CERT. */
typedef enum {
    ICCOA_BRAND_OTHER = 0,
    ICCOA_BRAND_SAMSUNG,
    ICCOA_BRAND_XIAOMI,
    ICCOA_BRAND_VIVO,
    ICCOA_BRAND_OPPO,
    ICCOA_BRAND_HONOR,
    ICCOA_BRAND_MEIZU
} iccoa_brand_t;

iccoa_brand_t iccoa_brand_from_vid(uint16_t vid);
iccoa_brand_t iccoa_brand_from_name(const char *model, const char *product);

/* Does the car let this phone be asked to become an accessory? */
bool iccoa_usb_vid_supported(uint16_t vid);
bool iccoa_usb_vid_ignored(uint16_t vid);

/* ---- the names of things, for the report ----------------------------------- */

const char *iccoa_brand_name(iccoa_brand_t b);
const char *iccoa_err_str(int err);

#ifdef __cplusplus
}
#endif

#endif /* ICCOA_COMMON_H */
