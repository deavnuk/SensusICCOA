/* iccoa_ts.c - the RTP and MPEG-TS demuxer. */

#include "iccoa_ts.h"

#include <string.h>

static const uint8_t k_aud[6] = { 0x00, 0x00, 0x00, 0x01, 0x09, 0xF0 };

/* ---- the PTS of a PES head, in 90 kHz ticks ---------------------------------- */

static int64_t pts_of(const uint8_t *p) {
    return ((int64_t)(p[0] >> 1 & 0x07) << 30) |
           ((int64_t)((p[1] << 7) | (p[2] >> 1 & 0x7F)) << 15) |
           ((int64_t)((p[3] << 7) | (p[4] >> 1 & 0x7F)));
}

/* ---- init and reset --------------------------------------------------------- */

int iccoa_ts_init(iccoa_ts_t *t, const iccoa_ts_cfg_t *cfg) {
    if (t == NULL) {
        return ICCOA_ERR_ARG;
    }
    memset(t, 0, sizeof *t);
    if (cfg) {
        t->cfg = *cfg;
    }
    if (t->cfg.idle_ms == 0) {
        t->cfg.idle_ms = ICCOA_TS_IDLE_MS;
    }
    iccoa_ts_reset(t);
    return ICCOA_OK;
}

void iccoa_ts_reset(iccoa_ts_t *t) {
    if (t == NULL) {
        return;
    }
    t->st.pmt_pid = 0;
    t->st.video_pid = ICCOA_TS_PID_VIDEO_FALLBACK;
    t->st.audio_pid = ICCOA_TS_PID_AUDIO_FALLBACK;
    t->st.video_type = 0;
    t->st.audio_type = 0;
    t->st.pmt_locked = 0;
    t->st.last_rtp_seq = 0;
    t->rtp_seq_there = 0;
    t->rtp_len = 0;
    t->rtp_head_len = 0;
    t->rtp_want = 0;
    t->ts_len = 0;
    memset(&t->pat, 0, sizeof t->pat);
    memset(&t->pmt, 0, sizeof t->pmt);
    t->vid_hdr_len = t->vid_hdr_want = 0;
    t->vid_in_pes = 0;
    t->vid_pts = -1;
    t->vid_tail_len = 0;
    t->vid_unit_open = 0;
    t->vid_last_ms = 0;
    t->vid_cc_there = 0;
    t->in_rtp = 0;
    t->vid_gap_in_rtp = 0;
    t->aud_hdr_len = t->aud_hdr_want = 0;
    t->aud_in_pes = 0;
    t->aud_bounded = 0;
    t->aud_left = 0;
    t->aud_pts = -1;
    t->lpcm_hdr_pending = 0;
    t->aud_buf_len = 0;
}

void iccoa_ts_stats(const iccoa_ts_t *t, iccoa_ts_stats_t *out) {
    if (t == NULL || out == NULL) {
        return;
    }
    *out = t->st;
}

/* ---- video ------------------------------------------------------------------ */

/* Does the tail of what was handed over already end a unit (an AUD)? */
static int tail_has_aud(const uint8_t *s, size_t n) {
    for (size_t i = 0; i + 5 <= n; i++) {
        if (s[i] == 0x00 && s[i + 1] == 0x00 && (s[i + 2] == 0x01 || (s[i + 2] == 0x00 && i + 6 <= n && s[i + 3] == 0x01))) {
            size_t at = (s[i + 2] == 0x01) ? i + 3 : i + 4;
            if (at < n && s[at] == 0x09) {
                return 1;
            }
        }
    }
    return 0;
}

static void put_aud(iccoa_ts_t *t, int by_idle) {
    if (t->cfg.on_video) {
        t->cfg.on_video(t->cfg.user, k_aud, sizeof k_aud, -1);
    }
    t->vid_unit_open = 0;
    t->vid_tail_len = 0;
    if (by_idle) {
        t->st.aud_idle++;
    } else {
        t->st.aud_marker++;
    }
}

static void hand_video(iccoa_ts_t *t, const uint8_t *p, size_t n) {
    if (n == 0) {
        return;
    }
    if (t->cfg.on_video) {
        uint64_t t0 = t->vid_last_ms;      /* not a clock: the caller's now is kept by feed */
        (void)t0;
        t->cfg.on_video(t->cfg.user, p, n, t->vid_pts);
    }
    t->st.video_bytes += n;
    t->vid_unit_open = 1;
    /* keep the last 6 bytes handed over */
    if (n >= sizeof t->vid_tail) {
        memcpy(t->vid_tail, p + n - sizeof t->vid_tail, sizeof t->vid_tail);
        t->vid_tail_len = sizeof t->vid_tail;
    } else {
        size_t keep = sizeof t->vid_tail - n;
        if (t->vid_tail_len > keep) {
            t->vid_tail_len = keep;
        }
        memmove(t->vid_tail, t->vid_tail + n, t->vid_tail_len);
        memcpy(t->vid_tail + t->vid_tail_len, p, n);
        t->vid_tail_len += n;
    }
}

/* The PES head: 00 00 01 E0..EF, then its length, then the flags that carry the PTS.
 * It can be cut in two by the TS packets, so it is taken a byte at a time; the picture
 * behind it never waits for anything. Only the first 14 bytes are worth keeping (the
 * fixed part and the PTS); anything longer is counted and dropped.
 * Gives back how many bytes of p it used. */
static size_t vid_skip_pes_head(iccoa_ts_t *t, const uint8_t *p, size_t n) {
    static const uint8_t lead[4] = { 0x00, 0x00, 0x01, 0xE0 };
    size_t at = 0;
    while (at < n) {
        if (t->vid_hdr_want && t->vid_hdr_len >= t->vid_hdr_want) {
            break;                                  /* the head is all in */
        }
        uint8_t b = p[at];
        size_t k = t->vid_hdr_len;
        if (k < 4) {
            int fits = (k == 3) ? ((b & 0xF0) == (lead[3] & 0xF0)) : (b == lead[k]);
            if (!fits) {                            /* not a PES: hand the bytes on as they are */
                t->vid_hdr_len = 0;
                t->vid_hdr_want = 0;
                return at;                          /* what was eaten of a cut short head is lost */
            }
        }
        if (k < sizeof t->vid_hdr) {
            t->vid_hdr[k] = b;
        }
        t->vid_hdr_len++;
        at++;
        if (t->vid_hdr_len == 9) {
            t->vid_hdr_want = (size_t)(9 + t->vid_hdr[8]);
        }
        if (t->vid_hdr_want && t->vid_hdr_len >= t->vid_hdr_want) {
            uint8_t flags = (uint8_t)((t->vid_hdr[7] >> 6) & 3u);
            if ((flags == 2 || flags == 3) && t->vid_hdr_want >= 14) {
                t->vid_pts = pts_of(t->vid_hdr + 9);
            }
            t->st.video_pes++;
            t->vid_hdr_len = 0;
            t->vid_hdr_want = 0;
            break;
        }
    }
    return at;
}

static void video_payload(iccoa_ts_t *t, const uint8_t *p, size_t n, int pusi, uint64_t now_ms) {
    if (pusi) {
        t->vid_pts = -1;
        t->vid_hdr_len = 0;
        t->vid_hdr_want = 0;
    }
    if (pusi || t->vid_hdr_want) {                  /* the head of the PES, here or left over */
        size_t at = vid_skip_pes_head(t, p, n);
        p += at;
        n -= at;
    }
    if (n && t->vid_unit_open && t->vid_tail_len && tail_has_aud(t->vid_tail, t->vid_tail_len)) {
        t->st.aud_already++;
        t->vid_unit_open = 0;
    }
    if (n) {
        hand_video(t, p, n);
        t->vid_last_ms = now_ms;
    }
}

/* ---- audio ------------------------------------------------------------------ */

/* One whole ADTS frame at a time: sync word 0xFFF, layer 0, a 13-bit length.
 * A PES may hold several, and a decoder given all of them at once drops the rest. */
static void drain_adts(iccoa_ts_t *t) {
    size_t pos = 0;
    while (pos + 7 <= t->aud_buf_len) {
        const uint8_t *p = t->aud_buf + pos;
        if (!(p[0] == 0xFF && (p[1] & 0xF6) == 0xF0)) {
            pos++;
            t->st.adts_resyncs++;
            continue;
        }
        size_t hdr = (p[1] & 1) ? 7u : 9u;
        if (pos + hdr > t->aud_buf_len) {
            break;
        }
        size_t flen = ((size_t)(p[3] & 0x03) << 11) | ((size_t)p[4] << 3) | (size_t)((p[5] >> 5) & 0x07);
        unsigned sf = (unsigned)((p[2] >> 2) & 0x0F);
        if (sf > 12 || flen < hdr || flen > 8192) {
            pos++;
            t->st.adts_resyncs++;
            continue;
        }
        if (pos + flen > t->aud_buf_len) {
            break;
        }
        if (t->cfg.on_adts) {
            t->cfg.on_adts(t->cfg.user, p, flen, t->aud_pts);
        }
        t->st.adts_frames++;
        pos += flen;
    }
    if (pos) {
        memmove(t->aud_buf, t->aud_buf + pos, t->aud_buf_len - pos);
        t->aud_buf_len -= pos;
    }
}

/* WFD LPCM: 16-bit big endian, an optional 4-byte sub head with rate and channels. */
static void drain_lpcm(iccoa_ts_t *t, const uint8_t *p, size_t n) {
    if (t->lpcm_hdr_pending) {
        if (n < 4) {
            return;
        }
        if (p[0] == 0xA0) {
            unsigned q = (unsigned)((p[3] >> 6) & 3u);
            unsigned sr = (unsigned)((p[3] >> 3) & 7u);
            unsigned ch = (unsigned)(p[3] & 7u);
            t->lpcm_rate = sr == 1 ? 44100 : sr == 2 ? 48000 : 0;
            t->lpcm_ch = ch == 0 ? 1 : ch == 1 ? 2 : 0;
            (void)q;
            p += 4;
            n -= 4;
        }
        t->lpcm_hdr_pending = 0;
    }
    if (n < 2 || t->cfg.on_lpcm == NULL || t->lpcm_ch <= 0) {
        return;
    }
    int16_t tmp[512];
    size_t i = 0, put = 0;
    for (; i + 1 < n && put < sizeof tmp / sizeof tmp[0]; i += 2) {
        tmp[put++] = (int16_t)iccoa_get16be(p + i);
    }
    t->cfg.on_lpcm(t->cfg.user, t->lpcm_rate, t->lpcm_ch, tmp, put / (size_t)t->lpcm_ch, t->aud_pts);
    t->st.lpcm_frames += put;
}

static void audio_payload(iccoa_ts_t *t, const uint8_t *p, size_t n, int pusi) {
    if (pusi) {
        t->aud_in_pes = 1;
        t->aud_pts = -1;
        t->aud_hdr_len = 0;
        t->aud_hdr_want = 0;
        t->aud_bounded = 0;
        t->aud_left = 0;
        if (n < 9) {
            return;
        }
        t->aud_hdr_want = (size_t)(9 + p[8]);
        if (t->aud_hdr_want > 32) {
            t->aud_hdr_want = 32;
        }
        size_t plen = iccoa_get16be(p + 4);
        if (plen >= t->aud_hdr_want - 6) {          /* the length counts from after itself */
            t->aud_bounded = 1;
            t->aud_left = plen - (t->aud_hdr_want - 6);
        }
        uint8_t flags = (uint8_t)((p[7] >> 6) & 3u);
        if ((flags == 2 || flags == 3) && t->aud_hdr_want >= 14) {
            t->aud_pts = pts_of(p + 9);
        }
        p += t->aud_hdr_want;
        n -= t->aud_hdr_want;
        t->st.aud_pes++;
        t->lpcm_hdr_pending = 1;      /* an LPCM frame may begin with its 4-byte sub head */
    } else if (t->aud_hdr_len) {
        return;
    }
    if (t->aud_bounded) {
        if (n > t->aud_left) {
            n = t->aud_left;
        }
        t->aud_left -= n;
    }
    if (n == 0) {
        return;
    }
    if (t->st.audio_type == ICCOA_TS_TYPE_AAC_ADTS || t->cfg.expect_adts) {
        if (t->aud_buf_len + n > sizeof t->aud_buf) {
            t->aud_buf_len = 0;
        }
        memcpy(t->aud_buf + t->aud_buf_len, p, n);
        t->aud_buf_len += n;
        drain_adts(t);
    } else if (t->st.audio_type == ICCOA_TS_TYPE_WFD_LPCM) {
        drain_lpcm(t, p, n);
    }
}

/* ---- PAT and PMT ------------------------------------------------------------ */

static void read_pat(iccoa_ts_t *t, const uint8_t *sec, size_t n) {
    if (n < 8 || sec[0] != 0x00) {
        return;
    }
    size_t at = 8;                                    /* past the header, at the program loop */
    size_t end = n >= 4 ? n - 4 : 0;                  /* past the CRC */
    while (at + 4 <= end) {
        uint16_t prog = iccoa_get16be(sec + at);
        uint16_t pid = (uint16_t)(iccoa_get16be(sec + at + 2) & 0x1FFF);
        if (prog != 0 && pid != 0) {
            t->st.pmt_pid = pid;
            t->st.pat_read++;
            return;
        }
        at += 4;
    }
}

static void read_pmt(iccoa_ts_t *t, const uint8_t *sec, size_t n) {
    if (n < 12 || sec[0] != 0x02) {
        return;
    }
    size_t at = 12 + 4u * ((size_t)(iccoa_get16be(sec + 10) & 0x0FFF));
    size_t end = n >= 4 ? n - 4 : 0;
    uint16_t vid = 0, aud = 0;
    uint8_t vtype = 0, atype = 0;
    while (at + 5 <= end) {
        uint8_t type = sec[at];
        uint16_t pid = (uint16_t)(iccoa_get16be(sec + at + 1) & 0x1FFF);
        size_t es = (size_t)iccoa_get16be(sec + at + 3) & 0x0FFFu;
        if (vid == 0 && type == ICCOA_TS_TYPE_H264) {
            vid = pid; vtype = type;
        } else if (aud == 0 && (type == ICCOA_TS_TYPE_AAC_ADTS || type == ICCOA_TS_TYPE_WFD_LPCM)) {
            aud = pid; atype = type;
        }
        at += 5 + es;
    }
    if (vid == 0 && aud == 0) {
        return;
    }
    int changed = (vid && vid != t->st.video_pid) || (aud && aud != t->st.audio_pid) ||
                  (atype && atype != t->st.audio_type);
    if (vid) { t->st.video_pid = vid; t->st.video_type = vtype; }
    if (aud) { t->st.audio_pid = aud; t->st.audio_type = atype; }
    t->st.pmt_read++;
    t->st.pmt_locked = 1;
    if (changed) {
        t->vid_hdr_len = t->vid_hdr_want = 0;
        t->aud_hdr_len = t->aud_hdr_want = 0;
        t->aud_buf_len = 0;
        if (t->cfg.on_pmt) {
            t->cfg.on_pmt(t->cfg.user, t->st.video_pid, t->st.video_type, t->st.audio_pid, t->st.audio_type);
        }
    }
}

static void psi_byte(iccoa_ts_t *t, iccoa_ts_psi_t *a, int is_pmt, const uint8_t *p, size_t n, int pusi) {
    if (pusi) {
        if (n == 0) {
            return;
        }
        size_t at = 1u + p[0];                      /* the pointer field, then the section */
        if (at >= n) {
            a->taking = 0;
            a->len = 0;
            return;
        }
        a->len = 0;
        a->taking = 1;
        p += at;
        n -= at;
    } else if (!a->taking) {
        return;
    }
    if (n == 0) {
        return;
    }
    if (a->want == 0) {                             /* the section length needs 3 bytes in */
        if (a->len + n < 3) {
            memcpy(a->buf + a->len, p, n);
            a->len += n;
            return;
        }
        size_t take = 3 - a->len;
        memcpy(a->buf + a->len, p, take);
        a->len += take;
        p += take;
        n -= take;
        a->want = ((size_t)(iccoa_get16be(a->buf + 1) & 0x0FFFu) + 3u);
        if (a->want > sizeof a->buf) {
            a->taking = 0;
            a->len = 0;
            return;
        }
        if (a->len == a->want) {
            if (is_pmt) read_pmt(t, a->buf, a->len); else read_pat(t, a->buf, a->len);
            a->taking = 0;
            a->len = 0;
            a->want = 0;
            return;
        }
    }
    if (n) {
        size_t put = n < a->want - a->len ? n : a->want - a->len;
        memcpy(a->buf + a->len, p, put);
        a->len += put;
    }
    if (a->want && a->len >= a->want) {
        if (is_pmt) {
            read_pmt(t, a->buf, a->len);
        } else {
            read_pat(t, a->buf, a->len);
        }
        a->taking = 0;
        a->len = 0;
        a->want = 0;
    }
}

/* ---- one TS packet ---------------------------------------------------------- */

static void one_ts(iccoa_ts_t *t, const uint8_t *p, uint64_t now_ms) {
    if (p[0] != ICCOA_TS_SYNC) {
        t->st.ts_sync_drops++;
        return;
    }
    t->st.ts_packets++;
    if (p[1] & 0x80u) {
        t->st.ts_tei_drops++;
        return;
    }
    int pusi = (p[1] & 0x40u) != 0;
    uint16_t pid = (uint16_t)(iccoa_get16be(p + 1) & 0x1FFF);
    int afc = (p[3] >> 4) & 3;
    if (!(afc & 1)) {
        return;
    }
    size_t at = 4;
    if (afc & 2) {
        at += 1u + p[4];
    }
    if (at >= ICCOA_TS_SIZE) {
        return;
    }
    const uint8_t *body = p + at;
    size_t n = ICCOA_TS_SIZE - at;

    if (pid == ICCOA_TS_PID_PAT) {
        psi_byte(t, &t->pat, 0, body, n, pusi);
        return;
    }
    if (t->st.pmt_pid && pid == t->st.pmt_pid) {
        psi_byte(t, &t->pmt, 1, body, n, pusi);
        return;
    }
    if (pid == t->st.video_pid) {
        uint8_t cc = (uint8_t)(p[3] & 0x0Fu);
        if (t->vid_cc_there && ((t->vid_cc + 1u) & 0x0Fu) != cc) {
            t->st.ts_vid_gaps++;
            t->vid_gap_in_rtp = 1;
        }
        t->vid_cc = cc;
        t->vid_cc_there = 1;
        video_payload(t, body, n, pusi, now_ms);
        t->vid_saw_in_rtp = 1;
        return;
    }
    if (pid == t->st.audio_pid) {
        audio_payload(t, body, n, pusi);
        return;
    }
}

/* ---- one RTP packet --------------------------------------------------------- */

static int one_rtp(iccoa_ts_t *t, const uint8_t *rtp, size_t len, uint64_t now_ms) {
    if (len < 12 || (rtp[0] >> 6) != 2) {
        t->st.rtp_bad++;
        return ICCOA_ERR_WIRE;
    }
    t->st.rtp_packets++;
    t->st.last_rtp_marker = (uint8_t)(rtp[1] & 0x80u);
    t->st.last_rtp_pt = (uint8_t)(rtp[1] & 0x7Fu);
    uint16_t seq = iccoa_get16be(rtp + 2);
    int gap = 0;
    if (t->rtp_seq_there && seq != (uint16_t)(t->st.last_rtp_seq + 1u)) {
        if (seq != t->st.last_rtp_seq) {
            t->st.rtp_gaps++;
            gap = 1;
        }
    }
    t->st.last_rtp_seq = seq;
    t->rtp_seq_there = 1;
    t->st.last_rtp_ts = iccoa_get32be(rtp + 4);

    size_t at = 12u + 4u * (size_t)(rtp[0] & 0x0Fu);
    if (rtp[0] & 0x10u) {                            /* extension */
        if (at + 4 > len) {
            t->st.rtp_bad++;
            return ICCOA_ERR_SHORT;
        }
        at += 4u + 4u * (size_t)iccoa_get16be(rtp + at + 2);
    }
    if (at > len) {
        t->st.rtp_bad++;
        return ICCOA_ERR_SHORT;
    }
    size_t end = len;
    if (rtp[0] & 0x20u) {                            /* padding */
        size_t pad = rtp[len - 1];
        if (pad == 0 || pad > end - at) {
            t->st.rtp_bad++;
            return ICCOA_ERR_WIRE;
        }
        end -= pad;
    }

    t->in_rtp = 1;
    t->vid_saw_in_rtp = 0;
    t->vid_gap_in_rtp = 0;
    const uint8_t *p = rtp + at;
    size_t n = end - at;
    while (n >= ICCOA_TS_SIZE) {
        if (t->ts_len) {
            size_t need = ICCOA_TS_SIZE - t->ts_len;
            if (need > n) {
                need = n;
            }
            memcpy(t->ts_buf + t->ts_len, p, need);
            t->ts_len += need;
            p += need;
            n -= need;
            if (t->ts_len == ICCOA_TS_SIZE) {
                one_ts(t, t->ts_buf, now_ms);
                t->ts_len = 0;
            }
            continue;
        }
        if (p[0] == ICCOA_TS_SYNC) {
            one_ts(t, p, now_ms);
            p += ICCOA_TS_SIZE;
            n -= ICCOA_TS_SIZE;
            continue;
        }
        /* find the sync again */
        size_t skip = 1;
        while (skip < n && p[skip] != ICCOA_TS_SYNC) {
            skip++;
        }
        t->st.ts_sync_drops++;
        p += skip;
        n -= skip;
    }
    if (n) {
        if (t->ts_len + n <= ICCOA_TS_SIZE) {
            memcpy(t->ts_buf + t->ts_len, p, n);
            t->ts_len += n;
        } else {
            t->ts_len = 0;
        }
    }
    t->in_rtp = 0;
    if (gap || t->vid_gap_in_rtp) {
        t->st.loss_events++;
        if (t->cfg.on_loss) {
            t->cfg.on_loss(t->cfg.user, t->st.rtp_gaps, t->st.ts_vid_gaps);
        }
    }
    /* the marker bit ends a unit, but only when this packet did carry video */
    if (t->st.last_rtp_marker && t->vid_saw_in_rtp && t->vid_unit_open &&
        !(t->vid_tail_len && tail_has_aud(t->vid_tail, t->vid_tail_len))) {
        put_aud(t, 0);
    }
    return ICCOA_OK;
}

int iccoa_ts_feed_rtp(iccoa_ts_t *t, const uint8_t *rtp, size_t len, uint64_t now_ms) {
    if (t == NULL || rtp == NULL) {
        return ICCOA_ERR_ARG;
    }
    return one_rtp(t, rtp, len, now_ms);
}

int iccoa_ts_feed_rtp_tcp(iccoa_ts_t *t, const uint8_t *data, size_t len, uint64_t now_ms) {
    if (t == NULL || data == NULL) {
        return ICCOA_ERR_ARG;
    }
    while (len) {
        if (t->rtp_head_len < 2) {                  /* the 2-byte length in front of the packet */
            size_t need = 2 - t->rtp_head_len;
            if (need > len) {
                need = len;
            }
            memcpy(t->rtp_head + t->rtp_head_len, data, need);
            t->rtp_head_len += need;
            data += need;
            len -= need;
            if (t->rtp_head_len < 2) {
                break;
            }
            size_t want = iccoa_get16be(t->rtp_head);
            if (want == 0 || want > ICCOA_TS_RTP_MAX) {
                t->st.rtp_bad++;
                t->rtp_head_len = 0;
                t->rtp_len = 0;
                return ICCOA_ERR_WIRE;
            }
            t->rtp_want = want;
            t->rtp_len = 0;
        }
        size_t need = t->rtp_want - t->rtp_len;
        if (need > len) {
            need = len;
        }
        memcpy(t->rtp_buf + t->rtp_len, data, need);
        t->rtp_len += need;
        data += need;
        len -= need;
        if (t->rtp_len == t->rtp_want) {
            one_rtp(t, t->rtp_buf, t->rtp_want, now_ms);
            t->rtp_len = 0;
            t->rtp_head_len = 0;
            t->rtp_want = 0;
        }
    }
    return ICCOA_OK;
}

int iccoa_ts_feed_ts(iccoa_ts_t *t, const uint8_t *ts, size_t len, uint64_t now_ms) {
    if (t == NULL || ts == NULL) {
        return ICCOA_ERR_ARG;
    }
    while (len >= ICCOA_TS_SIZE) {
        one_ts(t, ts, now_ms);
        ts += ICCOA_TS_SIZE;
        len -= ICCOA_TS_SIZE;
    }
    return ICCOA_OK;
}

int iccoa_ts_idle(iccoa_ts_t *t, uint64_t now_ms) {
    if (t == NULL) {
        return 0;
    }
    if (!t->vid_unit_open) {
        return 0;
    }
    if (t->vid_last_ms && now_ms >= t->vid_last_ms && (now_ms - t->vid_last_ms) < t->cfg.idle_ms) {
        return 0;
    }
    if (t->vid_tail_len && tail_has_aud(t->vid_tail, t->vid_tail_len)) {
        t->vid_unit_open = 0;
        return 0;
    }
    put_aud(t, 1);
    return 1;
}
