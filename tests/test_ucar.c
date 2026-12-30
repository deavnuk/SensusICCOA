/* test_ucar.c - what the envelope and the protobuf reader get right. */
#include "../core/iccoa_ucar.h"

#include <stdio.h>
#include <string.h>

static int bad;
static int checks;

static void ok(int cond, const char *what) {
    checks++;
    if (!cond) {
        bad++;
        printf("FAIL %s\n", what);
    }
}

/* the CRC the way the phone's own table has it: worked out bit by bit, not with a table */
static uint16_t crc_ref(const uint8_t *p, size_t n) {
    uint16_t c = 0;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int b = 0; b < 8; b++) {
            c = (uint16_t)((c & 1) ? ((c >> 1) ^ 0xA001) : (c >> 1));
        }
    }
    return c;
}

static void the_crc(void) {
    /* CRC-16/ARC start 0x0000: "123456789" is 0xBB3D */
    ok(iccoa_crc16_arc((const uint8_t *)"123456789", 9) == 0xBB3D, "crc of 123456789 is BB3D");
    /* not MODBUS: that one starts at 0xFFFF and gives 0x4B37 */
    ok(iccoa_crc16_arc((const uint8_t *)"123456789", 9) != 0x4B37, "crc is not the MODBUS one");
    ok(iccoa_crc16_arc(NULL, 0) == 0, "crc of nothing");
    uint8_t d[40];
    for (int i = 0; i < 40; i++) d[i] = (uint8_t)(i * 37 + 11);
    for (size_t n = 0; n <= 40; n++) {
        ok(iccoa_crc16_arc(d, n) == crc_ref(d, n), "crc over a run of bytes");
    }
}

static void the_head(void) {
    iccoa_ucar_head_t h = {0};
    h.total_len = 20 + 7;
    h.seq = 0x01020304;
    h.timestamp = 1700000000;
    h.source = ICCOA_SRC_CAR;
    h.data_format = ICCOA_FMT_PB3;
    h.msg_type = ICCOA_MSG_SEND_SYNC;
    h.category = ICCOA_CAT_CONTROL;
    h.method = 12;
    uint8_t buf[ICCOA_UCAR_HEAD];
    ok(iccoa_ucar_pack_head(buf, &h) == ICCOA_OK, "pack a head");
    ok(iccoa_get32be(buf) == 27, "total_len is first, big endian");
    ok(iccoa_get32be(buf + 4) == 0x01020304, "seq");
    ok(iccoa_get32be(buf + 8) == 1700000000u, "timestamp");
    ok(buf[12] == (uint8_t)(0 | (1 << 1) | (3 << 3)), "flags: car, protobuf, send_sync");
    ok(buf[13] == ICCOA_CAT_CONTROL, "category");
    ok(iccoa_get16be(buf + 14) == 12, "method");
    ok(iccoa_get16be(buf + 16) == 0, "reserved");
    ok(iccoa_get16be(buf + 18) == crc_ref(buf, 18), "crc over the first 18");

    iccoa_ucar_head_t back = {0};
    ok(iccoa_ucar_unpack_head(buf, &back) == ICCOA_OK, "unpack it again");
    ok(back.seq == h.seq && back.method == h.method && back.msg_type == h.msg_type, "the same fields");
    ok(back.data_format == ICCOA_FMT_PB3, "data_format is bits 1..2");
    ok(iccoa_ucar_wants_ack(&back), "SEND_SYNC wants an answer");

    /* one bit flipped: the crc says so */
    buf[7] ^= 0x10;
    ok(iccoa_ucar_unpack_head(buf, &back) == ICCOA_ERR_CRC, "a changed byte fails the crc");

    /* the length can be set again after the body is written */
    buf[7] ^= 0x10;
    ok(iccoa_ucar_set_len(buf, 99) == ICCOA_OK, "set the length again");
    ok(iccoa_get32be(buf) == 99, "the new length is there");
    ok(iccoa_ucar_unpack_head(buf, &back) == ICCOA_OK, "and the crc follows it");
}

static void the_ack(void) {
    uint8_t ack[ICCOA_UCAR_HEAD];
    ok(iccoa_ucar_build_ack(ack, 0xAABBCCDD, 1700000001) == ICCOA_OK, "build an ack");
    iccoa_ucar_head_t h;
    ok(iccoa_ucar_unpack_head(ack, &h) == ICCOA_OK, "the ack is a good head");
    ok(h.total_len == 20, "an ack has no body");
    ok(h.seq == 0xAABBCCDD, "the ack carries the request's number");
    ok(h.msg_type == ICCOA_MSG_RES, "the ack is an answer");
    ok(h.category == ICCOA_CAT_ACK, "its family is ACK");
    ok(h.data_format == ICCOA_FMT_RAW, "and it is not protobuf");
    ok(h.method == 0, "no method");
    ok(h.source == ICCOA_SRC_CAR, "from the car");
}

static void the_packet(void) {
    iccoa_ucar_head_t h = {0};
    h.seq = 7; h.timestamp = 5; h.source = ICCOA_SRC_CAR; h.data_format = ICCOA_FMT_PB3;
    h.msg_type = ICCOA_MSG_SEND; h.category = ICCOA_CAT_CONTROL; h.method = 1;
    const uint8_t body[] = { 1, 2, 3 };
    uint8_t out[64];
    size_t n = 0;
    ok(iccoa_ucar_build(out, sizeof out, &h, body, sizeof body, &n) == ICCOA_OK, "build a packet");
    ok(n == 23, "the head and the body");
    iccoa_ucar_head_t back;
    ok(iccoa_ucar_unpack_head(out, &back) == ICCOA_OK, "the head in it is good");
    ok(back.total_len == 23, "the length was worked out");
    ok(memcmp(out + 20, body, 3) == 0, "the body is behind the head");
    ok(iccoa_ucar_build(out, 22, &h, body, sizeof body, &n) == ICCOA_ERR_ROOM, "no room, no packet");
}

static void the_protobuf(void) {
    uint8_t buf[128];
    iccoa_pb_w_t w;
    iccoa_pb_w_init(&w, buf, sizeof buf);
    iccoa_pb_w_u32(&w, 1, 1281);
    iccoa_pb_w_str(&w, 2, "1664_736_240");
    iccoa_pb_w_bool(&w, 3, true);
    iccoa_pb_w_i32(&w, 4, -1);
    iccoa_pb_w_u64(&w, 5, 123456789012345ull);
    ok(w.err == ICCOA_OK, "write the fields");

    iccoa_pb_r_t r;
    iccoa_pb_r_init(&r, buf, w.pos);
    uint32_t field;
    uint8_t wire;
    uint64_t v;
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && field == 1 && wire == ICCOA_PB_VARINT, "field 1 is a varint");
    ok(iccoa_pb_r_varint(&r, &v) == ICCOA_OK && v == 1281, "version 1281");
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && field == 2 && wire == ICCOA_PB_LEN, "field 2 is a string");
    char s[32];
    ok(iccoa_pb_r_str(&r, s, sizeof s) == ICCOA_OK && strcmp(s, "1664_736_240") == 0, "the screen info");
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && field == 3, "field 3");
    ok(iccoa_pb_r_varint(&r, &v) == ICCOA_OK && v == 1, "true is 1");
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && field == 4, "field 4");
    ok(iccoa_pb_r_varint(&r, &v) == ICCOA_OK && (int64_t)v == -1, "a negative is ten bytes");
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && field == 5, "field 5");
    ok(iccoa_pb_r_varint(&r, &v) == ICCOA_OK && v == 123456789012345ull, "a 64-bit number");
    ok(iccoa_pb_r_end(&r), "all of it read");

    /* a string longer than the room is cut, and the read goes on */
    iccoa_pb_w_init(&w, buf, sizeof buf);
    iccoa_pb_w_str(&w, 1, "a very long string that will not fit in four bytes");
    iccoa_pb_r_init(&r, buf, w.pos);
    iccoa_pb_r_tag(&r, &field, &wire);
    char tiny[4];
    ok(iccoa_pb_r_str(&r, tiny, sizeof tiny) == ICCOA_OK && strcmp(tiny, "a v") == 0, "a long string is cut");

    /* a message that stops in the middle is refused, and nothing is read past its end */
    iccoa_pb_r_t cut;
    uint8_t half[] = { (uint8_t)((1 << 3) | ICCOA_PB_VARINT), 0x80 };   /* a varint that never ends */
    iccoa_pb_r_init(&cut, half, sizeof half);
    ok(iccoa_pb_r_tag(&cut, &field, &wire) == ICCOA_OK && field == 1, "the tag is there");
    ok(iccoa_pb_r_varint(&cut, &v) == ICCOA_ERR_SHORT, "a cut varint is an error");
    iccoa_pb_r_init(&cut, half, 1);
    ok(iccoa_pb_r_tag(&cut, &field, &wire) == ICCOA_OK, "a tag alone is fine");
    ok(iccoa_pb_r_varint(&cut, &v) == ICCOA_ERR_SHORT, "but there is nothing behind it");
    /* a tag of field 0 is not a field */
    uint8_t zero[] = { 0x00, 0x00 };
    iccoa_pb_r_init(&cut, zero, sizeof zero);
    ok(iccoa_pb_r_tag(&cut, &field, &wire) == ICCOA_ERR_WIRE, "field 0 is no field");
    /* a counted length that says more than there is */
    uint8_t lying[] = { (uint8_t)((1 << 3) | ICCOA_PB_LEN), 0x7F, 'a' };
    iccoa_pb_r_init(&cut, lying, sizeof lying);
    iccoa_pb_r_tag(&cut, &field, &wire);
    const uint8_t *pp = NULL;
    size_t nn = 0;
    ok(iccoa_pb_r_bytes(&cut, &pp, &nn) == ICCOA_ERR_SHORT, "a length longer than the message");
    ok(pp == NULL, "and no pointer out of it");

    /* the writer stops when it runs out of room instead of writing past it */
    iccoa_pb_w_init(&w, buf, 4);
    iccoa_pb_w_u32(&w, 1, 1281);
    iccoa_pb_w_u32(&w, 2, 3);
    ok(w.err == ICCOA_ERR_ROOM && w.pos <= 4, "no room, no write");

    /* a wire type that is not one of the four */
    iccoa_pb_r_init(&r, buf, sizeof buf);
    uint8_t odd[] = { (uint8_t)((1 << 3) | 3), 0 };
    iccoa_pb_r_init(&r, odd, sizeof odd);
    ok(iccoa_pb_r_tag(&r, &field, &wire) == ICCOA_OK && wire == 3, "wire type 3 reads from the tag");
    ok(iccoa_pb_r_skip(&r, wire) == ICCOA_ERR_WIRE, "but cannot be skipped");
}

static void the_brands(void) {
    ok(iccoa_usb_vid_supported(0x04E8), "a Samsung may be asked");
    ok(iccoa_usb_vid_supported(0x2D95), "so may a vivo");
    ok(!iccoa_usb_vid_supported(0x05AC), "an iPhone is never asked");
    ok(!iccoa_usb_vid_supported(0x12D1), "nor a Huawei");
    ok(!iccoa_usb_vid_supported(0x1234), "nor something nobody knows");
    ok(iccoa_usb_vid_ignored(0x05AC), "Apple is left alone");
    ok(iccoa_usb_vid_ignored(0x0BDA), "and the Bluetooth stick");
    ok(iccoa_brand_from_name("SM-S928B", "") == ICCOA_BRAND_SAMSUNG, "a Samsung by its name");
    ok(iccoa_brand_from_name("Xiaomi 14", "") == ICCOA_BRAND_XIAOMI, "a Xiaomi");
    ok(iccoa_brand_from_name("", "vivo X200 Pro mini") == ICCOA_BRAND_VIVO, "a vivo in the product name");
    ok(iccoa_brand_from_name("CPH2581", "") == ICCOA_BRAND_OPPO, "an OPPO");
    ok(iccoa_brand_from_name("Pixel 9", "Google") == ICCOA_BRAND_OTHER, "a Pixel is none of the named ones");
    ok(iccoa_brand_from_vid(0x2D95) == ICCOA_BRAND_VIVO, "vivo by vid");
    ok(iccoa_brand_from_vid(0x22D9) == ICCOA_BRAND_OPPO, "OPPO by vid");
}

int main(void) {
    the_crc();
    the_head();
    the_ack();
    the_packet();
    the_protobuf();
    the_brands();
    if (bad) {
        printf("%d of %d failed\n", bad, checks);
        return 1;
    }
    printf("ok   ucar: %d checks\n", checks);
    return 0;
}
