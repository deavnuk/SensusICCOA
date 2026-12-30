/* test_ts.c - the RTP and MPEG-TS demuxer, fed the stream the phone sends.
 *
 * The stream is built here by hand: a PAT that names the PMT, a PMT that names the
 * H.264 and the ADTS audio, then PES packets carried in 188-byte TS packets inside RTP. */
#include "iccoa_ts.h"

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

/* ---- the MPEG-TS CRC (MPEG-2, not the CRC-16 of the UCar head) --------------- */

static uint32_t mpeg_crc(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int b = 0; b < 8; b++) {
            c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

/* ---- a builder for the stream ----------------------------------------------- */

typedef struct {
    uint8_t b[8192];
    size_t  n;
} buf_t;

static void put(buf_t *b, uint8_t v) { if (b->n < sizeof b->b) b->b[b->n++] = v; }
static void putn(buf_t *b, const void *p, size_t n) { for (size_t i = 0; i < n; i++) put(b, ((const uint8_t *)p)[i]); }

/* a 188-byte TS packet with PUSI, a continuity counter, and its payload */
static void ts_packet(buf_t *out, uint16_t pid, int pusi, uint8_t cc, const uint8_t *pay, size_t n) {
    uint8_t p[188];
    memset(p, 0xFF, sizeof p);
    p[0] = 0x47;
    p[1] = (uint8_t)((pusi ? 0x40 : 0) | ((pid >> 8) & 0x1F));
    p[2] = (uint8_t)pid;
    p[3] = (uint8_t)(0x10 | (cc & 0x0F));
    if (n > 184) n = 184;
    memcpy(p + 4, pay, n);
    putn(out, p, 188);
}

/* a TS packet whose payload is n bytes; the rest of the 184 is an adaptation field (or 0xFF
 * stuffing when adapt == 0), so the payload length the demuxer sees is exactly n */
static void ts_payload(buf_t *out, uint16_t pid, int pusi, uint8_t cc, const uint8_t *pay, size_t n, int adapt) {
    uint8_t p[188];
    memset(p, 0xFF, sizeof p);
    p[0] = 0x47;
    p[1] = (uint8_t)((pusi ? 0x40 : 0) | ((pid >> 8) & 0x1F));
    p[2] = (uint8_t)pid;
    if (adapt > 0) {
        p[3] = (uint8_t)(0x30 | (cc & 0x0F));      /* adaptation field + payload */
        p[4] = (uint8_t)(adapt - 1);               /* length of what follows it */
        if (adapt > 1) {
            p[5] = 0x00;                           /* a flag byte */
            memset(p + 6, 0xFF, (size_t)adapt - 2);
        }
        memcpy(p + 4 + adapt, pay, n);
    } else {
        p[3] = (uint8_t)(0x10 | (cc & 0x0F));
        memcpy(p + 4, pay, n);
    }
    putn(out, p, 188);
}

/* a PSI section carried in one TS packet, behind its pointer field */
static void psi_packet(buf_t *out, uint16_t pid, uint8_t cc, const uint8_t *sec, size_t n) {
    uint8_t p[184];
    memset(p, 0xFF, sizeof p);
    p[0] = 0x00;                       /* pointer field: the section begins right here */
    memcpy(p + 1, sec, n);
    ts_packet(out, pid, 1, cc, p, 1 + n);
}

static void the_pat(buf_t *out, uint16_t pmt_pid) {
    uint8_t s[64];
    size_t n = 0;
    s[n++] = 0x00;                     /* table id: program association */
    s[n++] = 0xB0; s[n++] = 0x0D;      /* one program: 5 + 4 bytes, 12 bits of length 13 */
    s[n++] = 0x00; s[n++] = 0x01;      /* program 1 */
    s[n++] = 0xC1; s[n++] = 0x00; s[n++] = 0x00;
    s[n++] = 0x00; s[n++] = 0x01;
    s[n++] = (uint8_t)(0xE0 | (pmt_pid >> 8));
    s[n++] = (uint8_t)pmt_pid;
    uint32_t c = mpeg_crc(s, n);
    s[n++] = (uint8_t)(c >> 24); s[n++] = (uint8_t)(c >> 16); s[n++] = (uint8_t)(c >> 8); s[n++] = (uint8_t)c;
    psi_packet(out, ICCOA_TS_PID_PAT, 0, s, n);
}

static void the_pmt(buf_t *out, uint16_t pmt_pid, uint16_t video_pid, uint16_t audio_pid, uint8_t audio_type) {
    uint8_t s[64];
    size_t n = 0;
    s[n++] = 0x02;                     /* table id: program map */
    s[n++] = 0xB0; s[n++] = 0x00;      /* the length, filled in below */
    s[n++] = 0x00; s[n++] = 0x01;      /* program 1 */
    s[n++] = 0xC1; s[n++] = 0x00; s[n++] = 0x00;
    s[n++] = 0xE0; s[n++] = 0x00;      /* the clock's PID, not used here */
    s[n++] = 0xF0; s[n++] = 0x00;      /* no program wide descriptors */
    s[n++] = ICCOA_TS_TYPE_H264;
    s[n++] = (uint8_t)(0xE0 | (video_pid >> 8)); s[n++] = (uint8_t)video_pid;
    s[n++] = 0xF0; s[n++] = 0x00;
    s[n++] = audio_type;
    s[n++] = (uint8_t)(0xE0 | (audio_pid >> 8)); s[n++] = (uint8_t)audio_pid;
    s[n++] = 0xF0; s[n++] = 0x00;
    size_t len = n - 3 + 4;            /* what is behind the length field, and the CRC */
    s[1] = (uint8_t)(0xB0 | (len >> 8));
    s[2] = (uint8_t)len;
    uint32_t c = mpeg_crc(s, n);
    s[n++] = (uint8_t)(c >> 24); s[n++] = (uint8_t)(c >> 16); s[n++] = (uint8_t)(c >> 8); s[n++] = (uint8_t)c;
    psi_packet(out, pmt_pid, 0, s, n);
}

/* a PES packet: head with the PTS, then the bytes, cut into TS packets */
static void pes_packets(buf_t *out, uint16_t pid, uint8_t *cc, const uint8_t *es, size_t es_len, int64_t pts) {
    uint8_t hdr[32];
    size_t hn = 0;
    hdr[hn++] = 0x00; hdr[hn++] = 0x00; hdr[hn++] = 0x01;
    hdr[hn++] = (uint8_t)(pid == 0x0101 ? 0xC0 : 0xE0);
    hdr[hn++] = 0x00; hdr[hn++] = 0x00;          /* length 0: unbounded (fine for video) */
    hdr[hn++] = 0x80;                             /* marker */
    if (pts >= 0) {
        hdr[hn++] = 0x80; hdr[hn++] = 0x05;       /* only a PTS, 5 bytes */
        uint64_t v = (uint64_t)pts;
        hdr[hn++] = (uint8_t)(0x21 | ((v >> 29) & 0x0E));
        hdr[hn++] = (uint8_t)(v >> 22);
        hdr[hn++] = (uint8_t)(0x01 | ((v >> 14) & 0xFE));
        hdr[hn++] = (uint8_t)(v >> 7);
        hdr[hn++] = (uint8_t)(0x01 | ((v << 1) & 0xFE));
    } else {
        hdr[hn++] = 0x00; hdr[hn++] = 0x00;
    }
    uint8_t whole[2048];
    memcpy(whole, hdr, hn);
    memcpy(whole + hn, es, es_len);
    size_t total = hn + es_len;
    size_t at = 0;
    int first = 1;
    while (at < total) {
        size_t n = total - at;
        uint8_t p[184];
        if (n >= 184) {
            memcpy(p, whole + at, 184);
            ts_payload(out, pid, first, (*cc)++, p, 184, 0);
            at += 184;
        } else {
            /* the rest, with an adaptation field filling out the packet */
            memcpy(p, whole + at, n);
            ts_payload(out, pid, first, (*cc)++, p, n, (int)(184 - n));
            at += n;
        }
        first = 0;
    }
}

/* an RTP packet around some bytes, with the marker bit if asked */
static void rtp_packet(buf_t *out, const uint8_t *pay, size_t n, int marker, uint16_t seq) {
    uint8_t h[12];
    h[0] = 0x80; h[1] = (uint8_t)((marker ? 0x80 : 0) | 33);
    iccoa_put16be(h + 2, seq);
    iccoa_put32be(h + 4, seq * 3000u);
    iccoa_put32be(h + 8, 0x12345678);
    putn(out, h, 12);
    putn(out, pay, n);
}

/* the whole thing over TCP: [u16be len][RTP]... */
static void framed(buf_t *out, const buf_t *rtp) {
    uint8_t len[2];
    iccoa_put16be(len, (uint16_t)rtp->n);
    putn(out, len, 2);
    putn(out, rtp->b, rtp->n);
}

/* ---- what the demuxer says -------------------------------------------------- */

typedef struct {
    uint8_t video[65536];
    size_t  video_len;
    int     video_calls;
    int     aud_calls;
    uint8_t aud[8192];
    size_t  aud_len;
    size_t  aud_first;
    int64_t last_pts;
    int64_t first_pts;
    int     first_pts_set;
    int     pmt_calls;
    uint16_t pmt_video, pmt_audio;
    uint8_t pmt_video_type, pmt_audio_type;
    int     loss_calls;
    int     lpcm_calls;
    int     lpcm_rate, lpcm_ch;
    size_t  lpcm_samples;
} heard_t;

static void on_video(void *u, const uint8_t *d, size_t n, int64_t pts) {
    heard_t *h = u;
    h->video_calls++;
    h->last_pts = pts;
    if (pts >= 0 && !h->first_pts_set) { h->first_pts = pts; h->first_pts_set = 1; }
    if (h->video_len + n <= sizeof h->video) {
        memcpy(h->video + h->video_len, d, n);
        h->video_len += n;
    }
}

static void on_adts(void *u, const uint8_t *f, size_t n, int64_t pts) {
    heard_t *h = u;
    h->aud_calls++;
    if (!h->aud_first) h->aud_first = n;
    (void)pts;
    if (h->aud_len + n <= sizeof h->aud) {
        memcpy(h->aud + h->aud_len, f, n);
        h->aud_len += n;
    }
}

static void on_pmt(void *u, uint16_t v, uint8_t vt, uint16_t a, uint8_t at) {
    heard_t *h = u;
    h->pmt_calls++;
    h->pmt_video = v; h->pmt_video_type = vt;
    h->pmt_audio = a; h->pmt_audio_type = at;
}

static void on_loss(void *u, uint64_t a, uint64_t b) {
    heard_t *h = u;
    (void)a; (void)b;
    h->loss_calls++;
}

static void on_lpcm(void *u, int rate, int ch, const int16_t *pcm, size_t frames, int64_t pts) {
    heard_t *h = u;
    (void)pcm; (void)pts;
    h->lpcm_calls++;
    h->lpcm_rate = rate; h->lpcm_ch = ch;
    h->lpcm_samples += frames;
}

/* ---- the tests -------------------------------------------------------------- */

#define VIDEO_PID 0x0100
#define AUDIO_PID 0x0101
#define PMT_PID   0x00F0

static void whole_stream(void) {
    iccoa_ts_t t;
    heard_t h;
    memset(&h, 0, sizeof h);
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    c.on_video = on_video; c.on_adts = on_adts; c.on_pmt = on_pmt; c.on_loss = on_loss;
    c.user = &h;
    ok(iccoa_ts_init(&t, &c) == ICCOA_OK, "init");

    /* the PSI first */
    buf_t psi;
    memset(&psi, 0, sizeof psi);
    the_pat(&psi, PMT_PID);
    the_pmt(&psi, PMT_PID, VIDEO_PID, AUDIO_PID, ICCOA_TS_TYPE_AAC_ADTS);
    iccoa_ts_feed_ts(&t, psi.b, psi.n, 1);
    ok(h.pmt_calls == 1, "the PMT was read");
    ok(h.pmt_video == VIDEO_PID && h.pmt_video_type == ICCOA_TS_TYPE_H264, "the video PID and its kind");
    ok(h.pmt_audio == AUDIO_PID && h.pmt_audio_type == ICCOA_TS_TYPE_AAC_ADTS, "the audio PID and its kind");

    /* a frame of video: SPS, PPS, then a slice; then a second one behind its own AUD */
    uint8_t frame1[] = { 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E,
                         0x00, 0x00, 0x00, 0x01, 0x68, 0xCE,
                         0x00, 0x00, 0x00, 0x01, 0x65, 0x88, 0x84, 0x00 };
    buf_t rtp;
    memset(&rtp, 0, sizeof rtp);
    buf_t ts;
    memset(&ts, 0, sizeof ts);
    uint8_t cc_v = 0, cc_a = 0;
    pes_packets(&ts, VIDEO_PID, &cc_v, frame1, sizeof frame1, 90000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 1);
    buf_t wire;
    memset(&wire, 0, sizeof wire);
    framed(&wire, &rtp);
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 1000);
    /* the marker ends the unit, so the 6-byte AUD comes in the same packet */
    static const uint8_t aud[6] = { 0x00, 0x00, 0x00, 0x01, 0x09, 0xF0 };
    ok(h.video_len == sizeof frame1 + 6, "the picture and the AUD the marker adds");
    ok(memcmp(h.video, frame1, sizeof frame1) == 0, "the picture is the same bytes");
    ok(memcmp(h.video + sizeof frame1, aud, 6) == 0, "and the AUD is behind it");
    ok(h.first_pts == 90000, "the PTS came with the picture");

    /* a frame that already ends with an AUD does not get a second one */
    uint8_t frame2[] = { 0x00, 0x00, 0x00, 0x01, 0x41, 0x9A, 0x00, 0x00, 0x00, 0x01, 0x09, 0xF0 };
    memset(&ts, 0, sizeof ts);
    memset(&rtp, 0, sizeof rtp);
    pes_packets(&ts, VIDEO_PID, &cc_v, frame2, sizeof frame2, 93000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 2);
    memset(&wire, 0, sizeof wire);
    framed(&wire, &rtp);
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 2000);
    ok(h.video_len == sizeof frame1 + 6 + sizeof frame2, "one AUD per unit, not two");
    ok(h.video_len - (sizeof frame1 + 6) == sizeof frame2, "the second picture came whole");

    /* ADTS audio: two frames behind one another in the same PES */
    uint8_t a1[16], a2[20];
    memset(a1, 0, sizeof a1); memset(a2, 0, sizeof a2);
    a1[0] = 0xFF; a1[1] = 0xF9; a1[2] = 0x50; a1[3] = (uint8_t)((2 << 6) | (16 >> 11));
    a1[4] = (uint8_t)((16 >> 3) & 0xFF); a1[5] = (uint8_t)(((16 & 7) << 5) | 0x1F); a1[6] = 0xFC;
    a2[0] = 0xFF; a2[1] = 0xF9; a2[2] = 0x50; a2[3] = (uint8_t)((2 << 6) | (20 >> 11));
    a2[4] = (uint8_t)((20 >> 3) & 0xFF); a2[5] = (uint8_t)(((20 & 7) << 5) | 0x1F); a2[6] = 0xFC;
    uint8_t both[36];
    memcpy(both, a1, 16);
    memcpy(both + 16, a2, 20);
    memset(&ts, 0, sizeof ts);
    memset(&rtp, 0, sizeof rtp);
    pes_packets(&ts, AUDIO_PID, &cc_a, both, sizeof both, 90000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 3);          /* audio carries the marker bit too */
    memset(&wire, 0, sizeof wire);
    framed(&wire, &rtp);
    size_t video_before = h.video_len;
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 3000);
    ok(h.aud_calls == 2, "two ADTS frames, one at a time");
    ok(h.aud_first == 16 && h.aud_len == 36, "each whole, the right length");
    ok(h.video_len == video_before, "audio does not put an AUD into the video");

    iccoa_ts_stats_t st;
    iccoa_ts_stats(&t, &st);
    ok(st.pmt_locked == 1, "the PMT is locked");
    ok(st.video_pid == VIDEO_PID && st.audio_pid == AUDIO_PID, "the PIDs are remembered");
    ok(st.rtp_packets == 3, "three RTP packets");
    ok(st.rtp_gaps == 0, "none missing");
    ok(st.adts_frames == 2, "two ADTS frames counted");
}

static void idle_flush(void) {
    iccoa_ts_t t;
    heard_t h;
    memset(&h, 0, sizeof h);
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    c.on_video = on_video; c.on_adts = on_adts; c.on_pmt = on_pmt; c.user = &h;
    iccoa_ts_init(&t, &c);
    buf_t psi;
    memset(&psi, 0, sizeof psi);
    the_pat(&psi, PMT_PID);
    the_pmt(&psi, PMT_PID, VIDEO_PID, AUDIO_PID, ICCOA_TS_TYPE_AAC_ADTS);
    iccoa_ts_feed_ts(&t, psi.b, psi.n, 1);

    uint8_t frame[] = { 0x00, 0x00, 0x00, 0x01, 0x41, 0x9A, 0x11 };
    buf_t ts, rtp, wire;
    memset(&ts, 0, sizeof ts); memset(&rtp, 0, sizeof rtp); memset(&wire, 0, sizeof wire);
    uint8_t cc = 0;
    pes_packets(&ts, VIDEO_PID, &cc, frame, sizeof frame, 90000);
    rtp_packet(&rtp, ts.b, ts.n, 0, 1);          /* no marker: the tail may have been lost */
    framed(&wire, &rtp);
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 1000);
    ok(h.video_len == sizeof frame, "the video arrived");
    ok(iccoa_ts_idle(&t, 1050) == 0, "not yet: not 150 ms");
    ok(iccoa_ts_idle(&t, 1200) == 1, "150 ms quiet: the AUD is put in");
    ok(h.video_len == sizeof frame + 6, "and it is there");
    ok(iccoa_ts_idle(&t, 1400) == 0, "only once");
    iccoa_ts_stats_t st;
    iccoa_ts_stats(&t, &st);
    ok(st.aud_idle == 1, "counted as the quiet kind");
}

static void gaps(void) {
    iccoa_ts_t t;
    heard_t h;
    memset(&h, 0, sizeof h);
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    c.on_video = on_video; c.on_loss = on_loss; c.on_pmt = on_pmt; c.user = &h;
    iccoa_ts_init(&t, &c);
    buf_t psi;
    memset(&psi, 0, sizeof psi);
    the_pat(&psi, PMT_PID);
    the_pmt(&psi, PMT_PID, VIDEO_PID, AUDIO_PID, ICCOA_TS_TYPE_AAC_ADTS);
    iccoa_ts_feed_ts(&t, psi.b, psi.n, 1);

    uint8_t frame[] = { 0x00, 0x00, 0x00, 0x01, 0x41, 0x9A };
    buf_t ts, rtp, wire;
    uint8_t cc = 0;
    memset(&ts, 0, sizeof ts); memset(&rtp, 0, sizeof rtp); memset(&wire, 0, sizeof wire);
    pes_packets(&ts, VIDEO_PID, &cc, frame, sizeof frame, 90000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 10);
    framed(&wire, &rtp);
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 1000);

    /* the next one is numbered 14: 11, 12, 13 are gone */
    memset(&ts, 0, sizeof ts); memset(&rtp, 0, sizeof rtp); memset(&wire, 0, sizeof wire);
    pes_packets(&ts, VIDEO_PID, &cc, frame, sizeof frame, 93000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 14);
    framed(&wire, &rtp);
    iccoa_ts_feed_rtp_tcp(&t, wire.b, wire.n, 2000);
    iccoa_ts_stats_t st;
    iccoa_ts_stats(&t, &st);
    ok(st.rtp_gaps == 1, "one gap counted");
    ok(h.loss_calls == 1, "and told");
}

static void lpcm_audio(void) {
    iccoa_ts_t t;
    heard_t h;
    memset(&h, 0, sizeof h);
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    c.on_lpcm = on_lpcm; c.on_pmt = on_pmt; c.user = &h;
    iccoa_ts_init(&t, &c);
    buf_t psi;
    memset(&psi, 0, sizeof psi);
    the_pat(&psi, PMT_PID);
    the_pmt(&psi, PMT_PID, VIDEO_PID, AUDIO_PID, ICCOA_TS_TYPE_WFD_LPCM);
    iccoa_ts_feed_ts(&t, psi.b, psi.n, 1);
    ok(h.pmt_audio_type == ICCOA_TS_TYPE_WFD_LPCM, "the audio is LPCM");

    /* 16-bit big endian, 48 kHz, two channels */
    uint8_t es[4 + 8];
    es[0] = 0xA0; es[1] = 0; es[2] = 0;
    es[3] = (uint8_t)((0 << 6) | (2 << 3) | 1);      /* 16 bit, 48 kHz, 2 channels */
    int16_t want[4] = { 1000, -1000, 2000, -2000 };
    for (int i = 0; i < 4; i++) iccoa_put16be(es + 4 + i * 2, (uint16_t)want[i]);
    buf_t ts;
    uint8_t cc = 0;
    memset(&ts, 0, sizeof ts);
    pes_packets(&ts, AUDIO_PID, &cc, es, sizeof es, 90000);
    iccoa_ts_feed_ts(&t, ts.b, ts.n, 1000);
    ok(h.lpcm_calls >= 1, "the LPCM arrived");
    ok(h.lpcm_rate == 48000 && h.lpcm_ch == 2, "48 kHz, two channels");
    ok(h.lpcm_samples == 2, "two stereo frames");
}

static void bad_input(void) {
    iccoa_ts_t t;
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    iccoa_ts_init(&t, &c);
    uint8_t junk[64];
    memset(junk, 0x11, sizeof junk);
    ok(iccoa_ts_feed_rtp(&t, junk, sizeof junk, 1) == ICCOA_ERR_WIRE, "not RTP, refused");
    uint8_t shorty[4] = { 0x80, 0x21, 0, 1 };
    ok(iccoa_ts_feed_rtp(&t, shorty, sizeof shorty, 1) == ICCOA_ERR_WIRE, "too short, refused");
    uint8_t zero[3] = { 0, 0, 0 };
    ok(iccoa_ts_feed_rtp_tcp(&t, zero, sizeof zero, 1) == ICCOA_ERR_WIRE, "a length of 0 is refused");
    /* a TS packet whose sync byte is not 0x47 is dropped, and the next one is found */
    uint8_t bad_ts[188 * 2];
    memset(bad_ts, 0x00, sizeof bad_ts);
    memcpy(bad_ts + 188, "\x47\x40\x00\x10", 4);
    iccoa_ts_feed_ts(&t, bad_ts, sizeof bad_ts, 1);
    iccoa_ts_stats_t st;
    iccoa_ts_stats(&t, &st);
    ok(st.ts_packets == 1, "the one that has its sync byte was looked at");
    ok(st.ts_sync_drops == 1, "the one without its sync byte was dropped");
}

static void pieces(void) {
    heard_t h, h2;
    memset(&h, 0, sizeof h);
    memset(&h2, 0, sizeof h2);
    iccoa_ts_cfg_t c;
    memset(&c, 0, sizeof c);
    c.on_video = on_video; c.on_adts = on_adts; c.on_pmt = on_pmt; c.on_loss = on_loss;

    buf_t ts, rtp, wire, psi;
    memset(&ts, 0, sizeof ts); memset(&rtp, 0, sizeof rtp);
    memset(&wire, 0, sizeof wire); memset(&psi, 0, sizeof psi);
    the_pat(&psi, PMT_PID);
    the_pmt(&psi, PMT_PID, VIDEO_PID, AUDIO_PID, ICCOA_TS_TYPE_AAC_ADTS);
    uint8_t frame[] = { 0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0x00, 0x1E,
                        0x00, 0x00, 0x00, 0x01, 0x65, 0x88 };
    uint8_t cc = 0;
    pes_packets(&ts, VIDEO_PID, &cc, frame, sizeof frame, 90000);
    rtp_packet(&rtp, ts.b, ts.n, 1, 1);
    framed(&wire, &rtp);

    /* the whole thing in one go */
    iccoa_ts_t a;
    c.user = &h;
    iccoa_ts_init(&a, &c);
    iccoa_ts_feed_ts(&a, psi.b, psi.n, 1000);
    iccoa_ts_feed_rtp_tcp(&a, wire.b, wire.n, 1000);
    ok(h.video_len == sizeof frame + 6, "the frame and its AUD in one go");
    ok(memcmp(h.video, frame, sizeof frame) == 0, "and the picture is the same");

    /* the same, three bytes at a time */
    iccoa_ts_t b2;
    c.user = &h2;
    iccoa_ts_init(&b2, &c);
    iccoa_ts_feed_ts(&b2, psi.b, psi.n, 1000);
    for (size_t i = 0; i < wire.n; i += 3) {
        size_t n = wire.n - i < 3 ? wire.n - i : 3;
        iccoa_ts_feed_rtp_tcp(&b2, wire.b + i, n, 1000);
    }
    ok(h2.video_len == sizeof frame + 6, "the same bytes, fed three at a time");
    ok(memcmp(h2.video, frame, sizeof frame) == 0, "and the same picture");
}

int main(void) {
    whole_stream();
    idle_flush();
    gaps();
    lpcm_audio();
    bad_input();
    pieces();
    if (bad) {
        printf("%d of %d failed\n", bad, checks);
        return 1;
    }
    printf("ok   ts: %d checks\n", checks);
    return 0;
}
