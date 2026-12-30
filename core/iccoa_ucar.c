/* iccoa_ucar.c - the envelope and the protobuf reader and writer. */

#include "iccoa_ucar.h"

#include <string.h>

/* ---- CRC-16/ARC --------------------------------------------------------------
 * The table is worked out from the polynomial the first time it is wanted, so the
 * file carries no 512 bytes of it. Start 0x0000, reflected polynomial 0xA001. */

static uint16_t s_crc_table[256];
static bool s_crc_ready;

static void crc_make(void) {
    for (unsigned i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)i;
        for (unsigned b = 0; b < 8; b++) {
            c = (uint16_t)((c & 1u) ? ((c >> 1) ^ 0xA001u) : (c >> 1));
        }
        s_crc_table[i] = c;
    }
    s_crc_ready = true;
}

uint16_t iccoa_crc16_arc(const uint8_t *data, size_t len) {
    if (!s_crc_ready) {
        crc_make();
    }
    uint16_t crc = 0x0000u;
    if (data == NULL) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)((crc >> 8) ^ s_crc_table[(crc ^ data[i]) & 0xFFu]);
    }
    return crc;
}

/* ---- the head ---------------------------------------------------------------- */

int iccoa_ucar_pack_head(uint8_t out[ICCOA_UCAR_HEAD], const iccoa_ucar_head_t *h) {
    if (out == NULL || h == NULL) {
        return ICCOA_ERR_ARG;
    }
    iccoa_put32be(out + 0, h->total_len);
    iccoa_put32be(out + 4, h->seq);
    iccoa_put32be(out + 8, h->timestamp);
    out[12] = (uint8_t)((h->source & 0x01u) | ((h->data_format & 0x03u) << 1) | ((h->msg_type & 0x03u) << 3));
    out[13] = h->category;
    iccoa_put16be(out + 14, h->method);
    iccoa_put16be(out + 16, h->reserved);
    iccoa_put16be(out + 18, iccoa_crc16_arc(out, 18));
    return ICCOA_OK;
}

int iccoa_ucar_unpack_head(const uint8_t in[ICCOA_UCAR_HEAD], iccoa_ucar_head_t *h) {
    if (in == NULL || h == NULL) {
        return ICCOA_ERR_ARG;
    }
    h->total_len = iccoa_get32be(in + 0);
    h->seq = iccoa_get32be(in + 4);
    h->timestamp = iccoa_get32be(in + 8);
    h->source = (uint8_t)(in[12] & 0x01u);
    h->data_format = (uint8_t)((in[12] >> 1) & 0x03u);
    h->msg_type = (uint8_t)((in[12] >> 3) & 0x03u);
    h->category = in[13];
    h->method = iccoa_get16be(in + 14);
    h->reserved = iccoa_get16be(in + 16);
    h->crc16 = iccoa_get16be(in + 18);
    if (h->crc16 != iccoa_crc16_arc(in, 18)) {
        return ICCOA_ERR_CRC;
    }
    return ICCOA_OK;
}

int iccoa_ucar_set_len(uint8_t head[ICCOA_UCAR_HEAD], uint32_t total_len) {
    if (head == NULL) {
        return ICCOA_ERR_ARG;
    }
    iccoa_put32be(head + 0, total_len);
    iccoa_put16be(head + 18, iccoa_crc16_arc(head, 18));
    return ICCOA_OK;
}

int iccoa_ucar_build_ack(uint8_t out[ICCOA_UCAR_HEAD], uint32_t req_seq, uint32_t timestamp) {
    iccoa_ucar_head_t h;
    memset(&h, 0, sizeof h);
    h.total_len = ICCOA_UCAR_HEAD;
    h.seq = req_seq;
    h.timestamp = timestamp;
    h.source = ICCOA_SRC_CAR;
    h.data_format = ICCOA_FMT_RAW;
    h.msg_type = ICCOA_MSG_RES;
    h.category = ICCOA_CAT_ACK;
    h.method = 0;
    return iccoa_ucar_pack_head(out, &h);
}

int iccoa_ucar_build(uint8_t *out, size_t cap, const iccoa_ucar_head_t *h,
                     const uint8_t *body, size_t body_len, size_t *out_len) {
    if (out == NULL || h == NULL || out_len == NULL) {
        return ICCOA_ERR_ARG;
    }
    if (body == NULL && body_len > 0) {
        return ICCOA_ERR_ARG;
    }
    if (body_len > ICCOA_UCAR_MAX_MSG - ICCOA_UCAR_HEAD) {
        return ICCOA_ERR_ROOM;
    }
    uint32_t total = (uint32_t)(ICCOA_UCAR_HEAD + body_len);
    if (cap < total) {
        return ICCOA_ERR_ROOM;
    }
    iccoa_ucar_head_t copy = *h;
    copy.total_len = total;
    iccoa_ucar_pack_head(out, &copy);
    if (body_len) {
        memcpy(out + ICCOA_UCAR_HEAD, body, body_len);
    }
    *out_len = total;
    return ICCOA_OK;
}

/* ---- the protobuf writer ----------------------------------------------------- */

static int w_need(iccoa_pb_w_t *w, size_t n) {
    if (w->err) {
        return w->err;
    }
    if (w->pos + n > w->cap) {
        w->err = ICCOA_ERR_ROOM;
        return w->err;
    }
    return ICCOA_OK;
}

void iccoa_pb_w_init(iccoa_pb_w_t *w, uint8_t *buf, size_t cap) {
    w->buf = buf;
    w->cap = cap;
    w->pos = 0;
    w->err = ICCOA_OK;
}

int iccoa_pb_w_varint(iccoa_pb_w_t *w, uint64_t v) {
    if (w_need(w, 10) != ICCOA_OK) {
        return w->err;
    }
    do {
        uint8_t b = (uint8_t)(v & 0x7Fu);
        v >>= 7;
        if (v) {
            b |= 0x80u;
        }
        w->buf[w->pos++] = b;
    } while (v);
    return ICCOA_OK;
}

int iccoa_pb_w_tag(iccoa_pb_w_t *w, uint32_t field, uint8_t wire) {
    return iccoa_pb_w_varint(w, ((uint64_t)field << 3) | (wire & 7u));
}

int iccoa_pb_w_u32(iccoa_pb_w_t *w, uint32_t field, uint32_t v) {
    iccoa_pb_w_tag(w, field, ICCOA_PB_VARINT);
    return iccoa_pb_w_varint(w, v);
}

int iccoa_pb_w_u32_opt(iccoa_pb_w_t *w, uint32_t field, uint32_t v, bool there) {
    if (!there) {
        return w->err;
    }
    return iccoa_pb_w_u32(w, field, v);
}

int iccoa_pb_w_i32(iccoa_pb_w_t *w, uint32_t field, int32_t v) {
    /* a negative int32 is ten bytes, as the two's complement of a 64-bit number */
    iccoa_pb_w_tag(w, field, ICCOA_PB_VARINT);
    return iccoa_pb_w_varint(w, (uint64_t)(int64_t)v);
}

int iccoa_pb_w_i32_opt(iccoa_pb_w_t *w, uint32_t field, int32_t v, bool there) {
    if (!there) {
        return w->err;
    }
    return iccoa_pb_w_i32(w, field, v);
}

int iccoa_pb_w_u64(iccoa_pb_w_t *w, uint32_t field, uint64_t v) {
    iccoa_pb_w_tag(w, field, ICCOA_PB_VARINT);
    return iccoa_pb_w_varint(w, v);
}

int iccoa_pb_w_i64(iccoa_pb_w_t *w, uint32_t field, int64_t v) {
    iccoa_pb_w_tag(w, field, ICCOA_PB_VARINT);
    return iccoa_pb_w_varint(w, (uint64_t)v);
}

int iccoa_pb_w_bool(iccoa_pb_w_t *w, uint32_t field, bool v) {
    return iccoa_pb_w_u32(w, field, v ? 1u : 0u);
}

int iccoa_pb_w_bool_opt(iccoa_pb_w_t *w, uint32_t field, bool v, bool there) {
    if (!there) {
        return w->err;
    }
    return iccoa_pb_w_bool(w, field, v);
}

int iccoa_pb_w_bytes(iccoa_pb_w_t *w, uint32_t field, const uint8_t *data, size_t len) {
    iccoa_pb_w_tag(w, field, ICCOA_PB_LEN);
    iccoa_pb_w_varint(w, (uint64_t)len);
    if (w_need(w, len) != ICCOA_OK) {
        return w->err;
    }
    if (len && data) {
        memcpy(w->buf + w->pos, data, len);
        w->pos += len;
    }
    return ICCOA_OK;
}

int iccoa_pb_w_str(iccoa_pb_w_t *w, uint32_t field, const char *s) {
    if (s == NULL) {
        s = "";
    }
    return iccoa_pb_w_bytes(w, field, (const uint8_t *)s, strlen(s));
}

int iccoa_pb_w_str_opt(iccoa_pb_w_t *w, uint32_t field, const char *s, bool there) {
    if (!there) {
        return w->err;
    }
    return iccoa_pb_w_str(w, field, s);
}

/* ---- the protobuf reader ----------------------------------------------------- */

void iccoa_pb_r_init(iccoa_pb_r_t *r, const uint8_t *data, size_t len) {
    r->data = data;
    r->len = len;
    r->pos = 0;
}

int iccoa_pb_r_varint(iccoa_pb_r_t *r, uint64_t *out) {
    uint64_t v = 0;
    unsigned shift = 0;
    for (unsigned i = 0; i < 10; i++) {
        if (r->pos >= r->len) {
            return ICCOA_ERR_SHORT;
        }
        uint8_t b = r->data[r->pos++];
        v |= (uint64_t)(b & 0x7Fu) << shift;
        if (!(b & 0x80u)) {
            *out = v;
            return ICCOA_OK;
        }
        shift += 7;
    }
    return ICCOA_ERR_WIRE;
}

int iccoa_pb_r_tag(iccoa_pb_r_t *r, uint32_t *field, uint8_t *wire) {
    uint64_t v = 0;
    int err = iccoa_pb_r_varint(r, &v);
    if (err != ICCOA_OK) {
        return err;
    }
    /* the field number must be there in full: a varint that stopped at its first byte
     * without its high bit set is a field of 0, which no message has */
    if ((v >> 3) == 0 || (v >> 3) > 0x1FFFFFFFu) {
        return ICCOA_ERR_WIRE;
    }
    *field = (uint32_t)(v >> 3);
    *wire = (uint8_t)(v & 7u);
    return ICCOA_OK;
}

int iccoa_pb_r_bytes(iccoa_pb_r_t *r, const uint8_t **data, size_t *len) {
    uint64_t n = 0;
    int err = iccoa_pb_r_varint(r, &n);
    if (err != ICCOA_OK) {
        return err;
    }
    if (n > (uint64_t)(r->len - r->pos)) {
        return ICCOA_ERR_SHORT;
    }
    *data = r->data + r->pos;
    *len = (size_t)n;
    r->pos += (size_t)n;
    return ICCOA_OK;
}

int iccoa_pb_r_str(iccoa_pb_r_t *r, char *dst, size_t cap) {
    const uint8_t *p = NULL;
    size_t n = 0;
    int err = iccoa_pb_r_bytes(r, &p, &n);
    if (err != ICCOA_OK) {
        return err;
    }
    if (cap == 0) {
        return ICCOA_ERR_ARG;
    }
    size_t put = n < cap - 1 ? n : cap - 1;
    if (put && p) {
        memcpy(dst, p, put);
    }
    dst[put] = 0;
    return ICCOA_OK;
}

int iccoa_pb_r_skip(iccoa_pb_r_t *r, uint8_t wire) {
    uint64_t v = 0;
    switch (wire) {
    case ICCOA_PB_VARINT:
        return iccoa_pb_r_varint(r, &v);
    case ICCOA_PB_FIXED64:
        if (r->len - r->pos < 8) {
            return ICCOA_ERR_SHORT;
        }
        r->pos += 8;
        return ICCOA_OK;
    case ICCOA_PB_LEN: {
        const uint8_t *p = NULL;
        size_t n = 0;
        return iccoa_pb_r_bytes(r, &p, &n);
    }
    case ICCOA_PB_FIXED32:
        if (r->len - r->pos < 4) {
            return ICCOA_ERR_SHORT;
        }
        r->pos += 4;
        return ICCOA_OK;
    default:
        return ICCOA_ERR_WIRE;
    }
}
