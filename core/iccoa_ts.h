/* iccoa_ts.h - the RTP and MPEG-TS demuxer of ICCOA CarLink, platform free.
 *
 * What comes off the wire (port 15550, or the RTP channel of the mux on the cable):
 *
 *     [u16be rtp_len][RTP packet]...      over TCP or the cable
 *     [RTP packet]...                     one UDP datagram
 *
 * An RTP packet has 12 bytes of head and may have more (CSRC list, extension, padding);
 * the rest is 188-byte MPEG-TS packets that start with 0x47. In the TS there is a PAT
 * (PID 0) that names the PMT, and the PMT names which PID is the H.264 and which is the
 * audio. Nothing of that is taken for granted: both are read from the stream, because the
 * phone picks them.
 *
 * Three rules that were found the hard way and are kept here:
 *
 *   1. Video bytes go to the decoder as they arrive, packet by packet. Waiting for the
 *      next packet that starts a unit (PUSI) before handing the bytes over adds a frame
 *      of delay and, worse, holds a whole screen still.
 *   2. A 6-byte AUD (00 00 00 01 09 F0) is put in only when an RTP packet says it ends a
 *      unit (marker bit) and that packet carried video, or after a quiet spell of
 *      150 ms. Audio packets carry the marker bit too; injecting there cuts a slice.
 *   3. ADTS audio frames are cut apart and handed over one whole frame at a time. A PES
 *      that holds several frames makes a decoder that is given all of them at once drop
 *      the ones after the first. */
#ifndef ICCOA_TS_H
#define ICCOA_TS_H

#include "iccoa_common.h"

#ifdef __cplusplus
extern "C" {
#endif


#define ICCOA_TS_SIZE            188u
#define ICCOA_TS_SYNC            0x47u
#define ICCOA_TS_PID_PAT         0x0000u
#define ICCOA_TS_PID_VIDEO_FALLBACK 0x1011u
#define ICCOA_TS_PID_AUDIO_FALLBACK 0x1100u

#define ICCOA_TS_TYPE_H264       0x1Bu
#define ICCOA_TS_TYPE_AAC_ADTS   0x0Fu
#define ICCOA_TS_TYPE_WFD_LPCM   0x83u

#define ICCOA_TS_IDLE_MS         150u
#define ICCOA_TS_RTP_BUF         (65536u + 4u)
#define ICCOA_TS_RTP_MAX         65536u
#define ICCOA_TS_PSI_BUF         4096u
#define ICCOA_TS_AUDIO_BUF       32768u

/* one H.264 byte at a time, as it comes; pts_90k is -1 when the PES had none */
typedef void (*iccoa_ts_video_fn)(void *user, const uint8_t *data, size_t len, int64_t pts_90k);
/* one whole ADTS frame at a time */
typedef void (*iccoa_ts_adts_fn)(void *user, const uint8_t *frame, size_t len, int64_t pts_90k);
/* WFD LPCM (stream type 0x83), already changed to little endian */
typedef void (*iccoa_ts_lpcm_fn)(void *user, int rate, int channels, const int16_t *pcm, size_t frames, int64_t pts_90k);
/* the PMT was read, or changed */
typedef void (*iccoa_ts_pmt_fn)(void *user, uint16_t video_pid, uint8_t video_type, uint16_t audio_pid, uint8_t audio_type);
/* bytes went missing: an RTP number skipped, or a TS counter jumped */
typedef void (*iccoa_ts_loss_fn)(void *user, uint64_t rtp_gaps, uint64_t ts_gaps);

typedef struct {
    iccoa_ts_video_fn on_video;
    iccoa_ts_adts_fn  on_adts;
    iccoa_ts_lpcm_fn  on_lpcm;
    iccoa_ts_pmt_fn   on_pmt;
    iccoa_ts_loss_fn  on_loss;
    void *user;
    uint32_t idle_ms;          /* 0: ICCOA_TS_IDLE_MS */
    int expect_adts;           /* 1: hand audio over as ADTS frames; 0: leave it to on_adts too
                                *    only checked when no PMT named the audio yet */
} iccoa_ts_cfg_t;

typedef struct {
    uint64_t rtp_packets, rtp_bad, rtp_gaps;
    uint64_t ts_packets, ts_sync_drops, ts_tei_drops, ts_vid_gaps;
    uint64_t loss_events;
    uint64_t pat_read, pmt_read;
    uint64_t video_pes, video_bytes;
    uint64_t aud_marker, aud_idle, aud_already;
    uint64_t aud_pes, adts_frames, adts_resyncs, lpcm_frames;
    uint64_t last_video_cb_ms, max_video_cb_ms;
    uint16_t pmt_pid, video_pid, audio_pid;
    uint8_t  video_type, audio_type;
    int      pmt_locked;
    uint16_t last_rtp_seq;
    uint32_t last_rtp_ts;
    uint8_t  last_rtp_pt, last_rtp_marker;
} iccoa_ts_stats_t;

typedef struct {
    uint8_t buf[ICCOA_TS_PSI_BUF];
    size_t  len;
    size_t  want;
    int     taking;
} iccoa_ts_psi_t;

typedef struct {
    iccoa_ts_cfg_t   cfg;
    iccoa_ts_stats_t st;

    uint8_t rtp_buf[ICCOA_TS_RTP_BUF];
    size_t  rtp_len;
    uint8_t rtp_head[2];
    size_t  rtp_head_len;
    size_t  rtp_want;
    int     rtp_seq_there;

    uint8_t ts_buf[ICCOA_TS_SIZE];
    size_t  ts_len;

    iccoa_ts_psi_t pat, pmt;

    /* video: the PES head is read in pieces, the body is never held */
    uint8_t vid_hdr[32];
    size_t  vid_hdr_len, vid_hdr_want;
    int     vid_in_pes;
    int64_t vid_pts;

    /* the AUD already there? and when video was last seen */
    uint8_t  vid_tail[6];
    size_t   vid_tail_len;
    int      vid_unit_open;
    uint64_t vid_last_ms;
    int      vid_saw_in_rtp;
    int      vid_cc_there;
    uint8_t  vid_cc;
    int      in_rtp;
    int      vid_gap_in_rtp;

    /* audio: the PES head, then the frames */
    uint8_t aud_hdr[32];
    size_t  aud_hdr_len, aud_hdr_want;
    int     aud_in_pes, aud_bounded;
    size_t  aud_left;
    int64_t aud_pts;
    int     lpcm_hdr_pending;
    int     lpcm_rate, lpcm_ch;
    uint8_t aud_buf[ICCOA_TS_AUDIO_BUF];
    size_t  aud_buf_len;
} iccoa_ts_t;

int  iccoa_ts_init(iccoa_ts_t *t, const iccoa_ts_cfg_t *cfg);
void iccoa_ts_reset(iccoa_ts_t *t);

/* bytes as they come off the wire, framed [u16be len][rtp]... */
int iccoa_ts_feed_rtp_tcp(iccoa_ts_t *t, const uint8_t *data, size_t len, uint64_t now_ms);
/* one whole RTP packet (no length in front) */
int iccoa_ts_feed_rtp(iccoa_ts_t *t, const uint8_t *rtp, size_t len, uint64_t now_ms);
/* raw 188-byte TS packets, for tests */
int iccoa_ts_feed_ts(iccoa_ts_t *t, const uint8_t *ts, size_t len, uint64_t now_ms);

/* has the stream gone quiet with a unit half open? put the AUD in and say 1 */
int iccoa_ts_idle(iccoa_ts_t *t, uint64_t now_ms);

void iccoa_ts_stats(const iccoa_ts_t *t, iccoa_ts_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* ICCOA_TS_H */
