/* iccoa_ucar.h - the envelope every message of the protocol travels in, and the
 * small protobuf reader and writer the messages are made of. Platform free.
 *
 * A message is 20 bytes of head and then its body:
 *
 *     0..3   u32be  total_len    the head and the body together
 *     4..7   u32be  seq          a number, the answer carries the same one
 *     8..11  u32be  timestamp    seconds since 1970
 *     12     u8     flags        bit0     who it is from (0 car, 1 phone)
 *                                bit1..2  what the body is (0 raw, 1 protobuf)
 *                                bit3..4  what kind of message (0 send, 1 request,
 *                                         2 answer, 3 send and be told it arrived)
 *     13     u8     category     what family it belongs to (below)
 *     14..15 u16be  method       which message of that family
 *     16..17 u16be  reserved     0
 *     18..19 u16be  crc16        over the 18 bytes before it
 *
 * The CRC is CRC-16/ARC with its start at 0x0000, a reflected polynomial of 0xA001.
 * Not the 0xFFFF start of MODBUS: that is the mistake that makes everything fail. */
#ifndef ICCOA_UCAR_H
#define ICCOA_UCAR_H

#include "iccoa_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- CRC-16/ARC -------------------------------------------------------------- */

uint16_t iccoa_crc16_arc(const uint8_t *data, size_t len);

/* ---- the 20-byte head ------------------------------------------------------- */

#define ICCOA_UCAR_HEAD 20u
#define ICCOA_UCAR_MAX_MSG (8u * 1024u * 1024u)

enum {
    ICCOA_SRC_CAR = 0,
    ICCOA_SRC_PHONE = 1
};

enum {
    ICCOA_FMT_RAW = 0,
    ICCOA_FMT_PB3 = 1
};

enum {
    ICCOA_MSG_SEND = 0,
    ICCOA_MSG_REQ = 1,
    ICCOA_MSG_RES = 2,
    ICCOA_MSG_SEND_SYNC = 3
};

enum {
    ICCOA_CAT_NONE = 0,
    ICCOA_CAT_CONTROL = 1,
    ICCOA_CAT_SENSOR = 2,
    ICCOA_CAT_AUTH = 3,
    ICCOA_CAT_AUDIO = 4,
    ICCOA_CAT_VIDEO = 5,
    ICCOA_CAT_CERT = 6,
    ICCOA_CAT_ACK = 7
};

typedef struct iccoa_ucar_head {
    uint32_t total_len;
    uint32_t seq;
    uint32_t timestamp;
    uint8_t  source;
    uint8_t  data_format;
    uint8_t  msg_type;
    uint8_t  category;
    uint16_t method;
    uint16_t reserved;
    uint16_t crc16;            /* filled in by unpack, worked out by pack */
} iccoa_ucar_head_t;

int iccoa_ucar_pack_head(uint8_t out[ICCOA_UCAR_HEAD], const iccoa_ucar_head_t *h);
/* 0 and the head when the CRC is right, ICCOA_ERR_CRC otherwise (the head is still filled). */
int iccoa_ucar_unpack_head(const uint8_t in[ICCOA_UCAR_HEAD], iccoa_ucar_head_t *h);
/* Rewrites total_len and the CRC of a head that has just been given its body. */
int iccoa_ucar_set_len(uint8_t head[ICCOA_UCAR_HEAD], uint32_t total_len);

/* What every SEND_SYNC message must be answered with at once: 20 plain bytes, no body. */
int iccoa_ucar_build_ack(uint8_t out[ICCOA_UCAR_HEAD], uint32_t req_seq, uint32_t timestamp);

/* Head and body into one buffer. */
int iccoa_ucar_build(uint8_t *out, size_t cap, const iccoa_ucar_head_t *h,
                     const uint8_t *body, size_t body_len, size_t *out_len);

static inline bool iccoa_ucar_wants_ack(const iccoa_ucar_head_t *h) {
    return h != NULL && h->msg_type == ICCOA_MSG_SEND_SYNC;
}

/* ---- a small protobuf (the wire format of protobuf 3, and no more) ----------
 * Only what these messages use: varint, 64-bit, counted length, 32-bit. Everything
 * checks its bounds; a malformed message ends as an error and never reads past its end. */

enum {
    ICCOA_PB_VARINT = 0,
    ICCOA_PB_FIXED64 = 1,
    ICCOA_PB_LEN = 2,
    ICCOA_PB_FIXED32 = 5
};

typedef struct {
    uint8_t *buf;
    size_t   cap;
    size_t   pos;
    int      err;
} iccoa_pb_w_t;

typedef struct {
    const uint8_t *data;
    size_t         len;
    size_t         pos;
} iccoa_pb_r_t;

void iccoa_pb_w_init(iccoa_pb_w_t *w, uint8_t *buf, size_t cap);
int  iccoa_pb_w_varint(iccoa_pb_w_t *w, uint64_t v);
int  iccoa_pb_w_tag(iccoa_pb_w_t *w, uint32_t field, uint8_t wire);
int  iccoa_pb_w_u32(iccoa_pb_w_t *w, uint32_t field, uint32_t v);
int  iccoa_pb_w_u32_opt(iccoa_pb_w_t *w, uint32_t field, uint32_t v, bool there);
int  iccoa_pb_w_i32(iccoa_pb_w_t *w, uint32_t field, int32_t v);
int  iccoa_pb_w_i32_opt(iccoa_pb_w_t *w, uint32_t field, int32_t v, bool there);
int  iccoa_pb_w_u64(iccoa_pb_w_t *w, uint32_t field, uint64_t v);
int  iccoa_pb_w_i64(iccoa_pb_w_t *w, uint32_t field, int64_t v);
int  iccoa_pb_w_bool(iccoa_pb_w_t *w, uint32_t field, bool v);
int  iccoa_pb_w_bool_opt(iccoa_pb_w_t *w, uint32_t field, bool v, bool there);
int  iccoa_pb_w_bytes(iccoa_pb_w_t *w, uint32_t field, const uint8_t *data, size_t len);
int  iccoa_pb_w_str(iccoa_pb_w_t *w, uint32_t field, const char *s);
int  iccoa_pb_w_str_opt(iccoa_pb_w_t *w, uint32_t field, const char *s, bool there);

void iccoa_pb_r_init(iccoa_pb_r_t *r, const uint8_t *data, size_t len);
static inline bool iccoa_pb_r_end(const iccoa_pb_r_t *r) { return r == NULL || r->pos >= r->len; }
int  iccoa_pb_r_varint(iccoa_pb_r_t *r, uint64_t *out);
int  iccoa_pb_r_tag(iccoa_pb_r_t *r, uint32_t *field, uint8_t *wire);
int  iccoa_pb_r_bytes(iccoa_pb_r_t *r, const uint8_t **data, size_t *len);
int  iccoa_pb_r_str(iccoa_pb_r_t *r, char *dst, size_t cap);
int  iccoa_pb_r_skip(iccoa_pb_r_t *r, uint8_t wire);

#ifdef __cplusplus
}
#endif

#endif /* ICCOA_UCAR_H */
