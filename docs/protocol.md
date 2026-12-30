# ICCOA CarLink 协议，截至目前的记录

**中文** | [English](#english)

这些内容全部是标准协议：不依赖任何私有二进制，也没有逆向手机那一侧。下面的事实来自开源实现
[luanqibazao0123-bot/touareg-iccoa]（GPL-2.0）及其文档；本项目没有使用它的任何代码，
`core/` 下的 C 全部重写。详见 `NOTICE.txt`。

这一页是索引。容易踩的坑写在对应文件的注释里：`core/iccoa_ucar.h`（信封）、
`core/iccoa_ts.h`（码流）、`src/probe.c`（USB 那一段）。

## 有线：USB AOA 2.0

| 项 | 值 |
|---|---|
| 控制请求 | **51** GET_PROTOCOL、**52** SEND_STRING（**末尾必须带 NUL**）、**53** START |
| 6 个字符串 | `ICCOA` / `CarLink` / `ICCOA CarLink` / `1.0.0` / `http://www.iccoa.cn/` / **AOASerial** = `car_id;model_id;name;usb_pin;proto_ver;vendor_data` |
| 切换后的 VID:PID | `0x18D1 : 0x2D00/2D01/2D04/2D05` |
| 数据接口 | `0xFF/0xFF/0x00`（**绝不碰 `0xFF/0x42/0x01` = ADB**） |
| **严格忽略** | `0x05AC`（苹果）、`0x12D1`（华为）、`0x339B`（荣耀）、`0x0BDA`（Realtek 蓝牙棒） |
| 白名单 | 三星 `04E8`、Google `18D1`、OPPO `22D9`、一加 `2A70`、Realme `2AE5`、小米 `2717`、vivo `2D95`、魅族 `2A45`、HTC `0BB4`、荣耀 `29A9`/`351D`、中兴 `19D2`、联想 `17EF`、摩托罗拉 `22B8`、索尼 `0FCE` |

**Bulk 上的 8 字节大端复用头**：`u32be channel_id` + `u32be payload_len` + payload。三条必须遵守的规则：

1. payload 小于 8 字节时线上补零到 8 字节，但只交付 `payload_len` 字节；
2. **8 字节头和 body 必须分成两次 Bulk OUT**（安卓 `f_accessory.c` 先 `read(8)`）；
3. **通道号不能硬编码**（手机会给 2..240 的任意编号）；Ch1 的 10 字节 `CreateSocketMessage`：
   `>iiBB` = `port / channel_id / socket_type(1=SERVER,2=CLIENT,3=CLOSE) / msg_type`。

**延迟激活门（关键坑）**：手机常在 AUTH 之前就宣告 `7236`/`4321`。必须等
`AUTH 确认 + CONTROL 绑定` 之后再等 **800ms** 才能回 `CLIENT(2)`，否则实车在 M6 拿到 403。

## 消息层：20 字节 UCar 头

```
+0..3  u32be total_len | +4..7 u32be seq | +8..11 u32be timestamp
+12    u8 flags: bit0=source(0=CAR,1=PHONE), bit1..2=fmt(0=RAW,1=PB3), bit3..4=msg_type(0=SEND,1=REQ,2=RES,3=SEND_SYNC)
+13    u8 category: 1=CONTROL 2=SENSOR 3=AUTH 4=AUDIO 5=VIDEO 6=CERT 7=ACK
+14..15 u16be method | +16..17 u16be reserved | +18..19 u16be crc16
```

**CRC-16/ARC**：初值 `0x0000`、反射多项式 `0xA001`（**不是 MODBUS 的 0xFFFF**），只覆盖前 18 字节。
**SEND_SYNC 必须立刻回 20 字节明文 ACK**（`category=7, msg_type=2, fmt=0, method=0`）；
**0 字节 body 一律不加密**。

## 认证（P-256 + ECDH + HKDF + AES-128-GCM）

- 公钥是**裸 64 字节 `X‖Y`（没有 `0x04` 前缀）**；签名是 ECDSA-SHA256，**ASN.1 DER**
- 会话密钥：`HKDF-SHA256(ikm=ECDH_Z, salt=SHA256(Na‖Nb), info="session_key", L=16)`
- GCM 帧：循环 `u32be iv_len` + `iv` + `u32be enc_len` + `ct` + `tag[16]`，**AAD 恒为空**
- 签名串顺序：手机签 `agreementPk‖Na`；车机签 `car_eph_pub‖phone_eph_pk‖Nb‖Na`（192 字节）——**顺序错了必然验签失败**
- 三条报文（AUTH 端口 57209）：`AUTH_REQUEST`（`Na` + `authPk` + `PIN_HMAC` + `agreementPk` + 签名）→
  `AUTH_RESPONSE`（`version=0x0501`、`result` 0/1/2/3、`dayOrNightMode`、`screenInfo="1664_736_240"`）→
  `AUTH_CONFIRM`（GCM 密文 = 手机 IP）
- 快速回连：手机只发 `id` 时，去 `peers.bin` 里查持久化的公钥验签

## 端口与通道

| 端口 | 用途 | 车机角色 |
|---|---|---|
| **57209** | AUTH | TCP server |
| **57219** | CONTROL（心跳 / 配置 / 日夜 / 前后台 / 按键） | TCP client |
| **57229** | MEDIA（GCM 音频 + MIC 上行） | client |
| **57239** | SENSOR（Gear/Lights/Lux，1Hz） | client |
| **57249** | CERT（**vivo 必需**，缺了 10 秒后断连） | client |
| **7236** | RTSP 明文 M1–M7 + M13 | client |
| **15550** | RTP/MPEG-TS | UDP bind |
| **4321** | UIBC JSON（可选 GCM 包壳） | client |

## WFD RTSP / MPEG-TS / UIBC

- M3 body：`wfd_car_display_mode: mode=0;display=1664:736;dpi=240;fps=60`、`wfd_video_formats`
  （**字符串 ≥64 字节**）、`wfd_uibc_capability: ...port=4321;uibc_encrypted=false`；
  **绝不能出现 `ovm_control_capability` 这个 key**
- **M6 的 200 OK 必须含 `Session:`**，否则不发 M7；**M13** body = `"wfd_idr_request\r\n"`（17 字节），
  限速 ≥1 秒；遇 **461** 时在 UDP↔TCP 之间重试一次
- TS：188 字节 / `0x47`；PID 由 PAT→PMT **动态发现**；`0x1B`=H.264、`0x0F`=ADTS、`0x83`=WFD LPCM
- **视频 ES 逐 TS 包直通**（不能攒到下一个 PUSI，否则多 16.7ms）；AUD `00 00 00 01 09 F0`
  只在 RTP `M==1` 且本包确实带视频时才注入，另加 150ms 兜底
- **ADTS 必须拆成单帧**交付；`NotifyAudioPlayerState` 已配置过的流**不要再做 ADTS 嗅探**
  （裸 PCM 里的 `FF F9` 会被误判）
- **UIBC 双指 action 是 261/262**；`width/height` 要填**视频编码分辨率**；
  **媒体 / 电话 / 返回 / 自定义键走 CONTROL(12)，不走 UIBC**（vivo 会静默丢弃 UIBC 的 87 等键）

## 无线（可选，二期）

BLE 广播 `0xFCFB` + Service Data `0x0001`（`proto_minor/car_id/vendor_id/.../rssiThreshold=-60`）→
GATT `2abcc850-9935-4f8a-ba84-123456789100`（RX `...9101` / TX `...9102`）→ Server Info JSON
`{"ssid","psk","mac","ipAddress","freq","port":"57209","type":1002}`（**`port` 必须是字符串**、
`mac` 不能是全零）→ 之后**没有 8 字节复用**，直接走 TCP/UDP。**Notify 不等 CCCD**（三星不写 `0x2902`）。

---

# English

[中文](#iccoa-carlink-协议截至目前的记录) | **English**

Everything is standard: no proprietary binary is needed, and nothing of the phone's side is
reverse engineered here. The facts below were learnt from the open source Touareg ICCOA
implementation ([luanqibazao0123-bot/touareg-iccoa], GPL-2.0) and from its notes. No code of
that project is used in this one; the C in `core/` is written anew. See `NOTICE.txt`.

This page is the map. The details that are easy to get wrong are in the comments at the top
of the files they concern: `core/iccoa_ucar.h` (the envelope), `core/iccoa_ts.h` (the stream)
and `src/probe.c` (the cable).

## The cable

### AOA 2.0

The phone must be asked to become an *accessory*. That is the standard Android Open Accessory
handshake: three vendor requests on endpoint 0.

| Request | Direction | Payload |
|---|---|---|
| 51 | IN | 2 bytes, little endian: the protocol version. In the car's side this is where you learn the phone's version |
| 52 | OUT | a string and its last NUL, `wIndex` = which one (0..5) |
| 53 | OUT | nothing; the phone then comes back as `0x18D1:0x2D00`..`2D05` |

The six strings, in this order: `ICCOA`, `CarLink`, `ICCOA CarLink`, `1.0.0`,
`http://www.iccoa.cn/`, and a serial-like string the phone shows:

```
+0..5  car_id     12 hex characters
+6..7  model_id   8 characters
+8..23 short_name up to 16 bytes of UTF-8
+24..31 usb_pin   the 8-character pin
+32..   proto_ver names the protocol, e.g. "1.5"
+35..   vendor_data 4 hex characters
```

The phone's interface after the switch is `0xFF/0xFF/0x00`: vendor specific, no class, no
protocol. **Never** take `0xFF/0x42/0x01` (that is ADB) and never a USB audio interface.

Phones are told apart by the number their maker gave them. A phone on the list may be asked;
one that is not is left alone:

| Ask | Leave alone |
|---|---|
| Samsung `04E8`, Google `18D1`, OPPO `22D9`, OnePlus `2A70`, Realme `2AE5`, Xiaomi `2717`, vivo `2D95`, Meizu `2A45`, HTC `0BB4`, Honor `29A9`/`351D`, ZTE `19D2`, Lenovo `17EF`, Motorola `22B8`, Sony `0FCE` | Apple `05AC` (that is our own CarPlay's phone), Huawei `12D1`, Honor HiCar `339B`, Realtek `0BDA` (a Bluetooth stick) |

### The mux

On the two bulk endpoints there is no plain stream: everything is cut into frames of an 8-byte
big-endian head and its bytes.

```
u32be channel_id   1 = the control channel; 2..240 = an opened port
u32be payload_len  at most 64 MiB
payload..          on the wire padded to 8 bytes when shorter, but only payload_len is handed up
```

Three rules, each of which breaks the phone if it is missed:

1. a payload under 8 bytes is **padded on the wire** to 8 bytes, and only `payload_len` bytes are
   delivered;
2. the 8-byte head and the body go in **two separate writes**, never one: Android's
   `f_accessory.c` reads 8 bytes first and then the body;
3. channel numbers are never assumed. The car asks for a port with `channel_id = -1` and the phone
   answers with the number it picked.

Channel 1 is the control channel. What travels on it is 10 bytes: `i32be port`, `i32be channel`
(-1 asks the other side to pick), `u8 socket_type` (1 server, 2 client, 3 close), `u8 msg_type`
(1 UCar, 2 raw).

### The ports

| Port | What it carries | Who listens |
|---|---|---|
| 57209 | AUTH | the car (TCP server) |
| 57219 | CONTROL: heartbeat, the car's settings, day and night, foreground, keys | the car connects (client) |
| 57229 | MEDIA: encrypted audio down, the microphone up | the car connects |
| 57239 | SENSOR: gear, lights, light level | the car connects |
| 57249 | CERT: the car's certificate (vivo will not go on without it) | the car connects |
| 7236 | RTSP, plain text | the car connects |
| 15550 | RTP with MPEG-TS in it: UDP, or `u16be` + RTP over TCP | the car binds |
| 4321 | UIBC: touch, as JSON, sometimes wrapped in GCM | the car connects |

## The envelope

Every message of a port has a 20-byte head and then its body:

```
 0..3   u32be  total_len     the head and the body together
 4..7   u32be  seq           the answer carries the same number
 8..11  u32be  timestamp     seconds since 1970
 12     u8     flags         bit 0   from (0 the car, 1 the phone)
                             bit 1..2 what the body is (0 raw, 1 protobuf)
                             bit 3..4 kind (0 send, 1 request, 2 answer, 3 send and be told it arrived)
 13     u8     category      1 control, 2 sensor, 3 auth, 4 audio, 5 video, 6 cert, 7 ack
 14..15 u16be  method
 16..17 u16be  reserved      0
 18..19 u16be  crc16         CRC-16/ARC over the 18 bytes before it
```

The CRC starts at **`0x0000`** with a reflected polynomial of `0xA001`. It is not the `0xFFFF`
start of MODBUS — that one mistake makes every message fail. `core/iccoa_ucar.c` has the table
and `tests/test_ucar.c` checks it.

A message of kind 3 (`SEND_SYNC`) wants an answer **at once**: 20 plain bytes, no body, the same
`seq`:

```
total_len = 20, seq = the request's, source = car, format = raw, kind = answer,
category = ack (7), method = 0
```

A body of zero bytes is never encrypted, which is what makes that answer work.

## Authentication

Three messages on port 57209. `core/iccoa_crypto.c` (to be written) does the work.

| Message | Kind | What is in it |
|---|---|---|
| `AUTH_REQUEST` | 1 | the phone's `Na` (32 bytes), the phone's long-lived public key, a PIN-HMAC, the phone's one-time public key and a signature over it, the phone's id and model |
| `AUTH_RESPONSE` | 2 | the version (`0x0501`, that is 1.5), the car's public key and HMAC, the car's one-time public key and its signature, `Nb`, and a `result` |
| `AUTH_CONFIRM` | 3 | the phone's address, encrypted |

* The curve is **P-256**, and public keys are 64 raw bytes, `X ‖ Y`: no `0x04` in front.
* The car's signature covers `car_eph_pub ‖ phone_eph_pk ‖ Nb ‖ Na` — **in that order**, 192 bytes.
* `result` is 0 when all is well, 1 asks for the normal procedure, 2 for the user to confirm, 3 is
  an error.
* The session key is `HKDF-SHA256(ikm = ECDH shared secret, salt = SHA256(Na ‖ Nb), info = "session_key", 16)`.
* Bodies after that are AES-128-GCM with **no AAD**. The frame repeats: `u32be iv_len`, the IV,
  `u32be enc_len`, the ciphertext of that many bytes, a 16-byte tag.

## The stream

The phone's picture comes as WFD RTSP (M1 to M7, and M13 to ask for a key frame), then as RTP with
MPEG-TS in it.

An RTP packet has 12 bytes of head and possibly more; the rest is 188-byte MPEG-TS packets that
start with `0x47`. In the TS a PAT (`PID 0`) names the PMT, and the PMT names the PID of the H.264
and the PID of the audio: read both, **never assume them**.

`core/iccoa_ts.c` does the demuxing, and three of its rules were found the hard way:

1. **The video bytes go to the decoder as they arrive**, packet by packet. Waiting for the next
   packet that begins a unit (PUSI) before handing them over adds a frame of delay and, worse,
   holds a whole screen still.
2. **A 6-byte AUD** (`00 00 00 01 09 F0`) is put in only when an RTP packet says it ends a unit (the
   marker bit) and that packet carried video, or after 150 ms of quiet. Audio packets carry the
   marker bit too; putting one in there cuts a slice.
3. **ADTS audio frames are cut apart** and handed over one whole frame at a time. A PES that holds
   several frames makes a decoder given all of them at once drop the rest.

## The touch

UIBC, port 4321, is JSON:

```json
{"type":1,"action":2,"width":1664,"height":736,"count":1,"trackID0":0,"x0":812,"y0":300}
{"type":1,"action":2,"width":1664,"height":736,"count":2,"trackID0":0,"x0":812,"y0":300,"trackID1":1,"x1":900,"y1":420}
{"type":2,"action":0,"keycode":4,"metaState":0}
```

* a second finger down is action **261** (`5 | (1 << 8)`), a second finger up **262** (`6 | (1 << 8)`);
* `width` and `height` are the **picture's** size, not the screen's;
* the media, telephone, back and the car's own keys go to CONTROL (method 12, `CUSTOM_KEY_EVENT`),
  not to UIBC: some phones drop a UIBC key silently.

[luanqibazao0123-bot/touareg-iccoa]: https://github.com/luanqibazao0123-bot/touareg-iccoa
