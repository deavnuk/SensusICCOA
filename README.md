# SensusICCOA

**中文** | [English](#english)

沃尔沃 Sensus 车机（IHU 3.2，Windows CE 7）上的 ICCOA CarLink 接收端：把支持 ICCOA CarLink 的安卓手机
（小米 CarWith、OPPO Car+、vivo Jovi InCar）投到中控屏上，走车机自带的 USB 口。

这是一个独立的应用，不改动车机系统里的任何东西。**它还在开发中，尚未完成**：现在仓库里是协议核心，以及一个
用来问清楚"车机的 USB 驱动到底允许发什么"的探针。

> [!CAUTION]
> **安装非官方软件可能会永久损坏你的车机。** 本软件按"现状"提供，不作任何担保。使用风险完全由你自己承担，
> 作者不对任何损坏负责。
>
> 应用对车机拥有完全访问权限。请只添加你信任的人发布的软件仓库。

> [!IMPORTANT]
> **与沃尔沃、苹果、谷歌、小米、OPPO、vivo 及 ICCOA 联盟均无关联。** 仓库中不含任何车机固件、密钥、证书或
> 其它属于车厂的文件。"CarPlay"、"Android Auto"、"CarWith"、"Car+"、"Jovi InCar" 均为其各自所有者的商标。

## 安装

本应用通过 [Homebrew](https://github.com/aaayd/SPAppstore)（Sensus 车机的应用商店）安装。
这个仓库本身就是一个 Homebrew 仓库：里面既有安装包，也有 Homebrew 读取的索引。

1. 如果车上还没有 Homebrew，先安装它：见 [SPAppstore](https://github.com/aaayd/SPAppstore)。
2. 在 Homebrew 中打开 **Repositories**，按 **Add repository**，输入 `deavnuk/SensusICCOA`
   （如果你把仓库放在别处，就输入那个文件夹的完整地址）。
3. 仓库里有两个应用：

   | 应用 | 说明 |
   |---|---|
   | **SensusICCOA** | 接收端本体：中控屏上的 ICCOA CarLink（开发中） |
   | **SensusICCOA Probe** | 探针：查明车机的 USB 驱动允许向手机发送什么，并写出报告 |

4. 在想要的应用旁边按 **Install**。两个应用都只支持 **IHU 3.2**，在其它 IHU 版本上会显示为灰色。

升级会保留应用的数据目录。要回退到旧版本，打开 **Installed**，按 **Versions**。

### 运行探针

探针是首先要跑的东西：它回答"这台车的 USB 驱动能不能做到协议需要的事"，这个答案决定接收端下一步怎么写。

1. 从 Homebrew 安装 **SensusICCOA Probe**，**先不插手机**，打开一次。
2. 插上一台支持 ICCOA CarLink 的安卓手机，再打开一次。
3. 把应用目录下的 `data/probe.txt` 拷出来（或保存日志），把两份报告通过
   [issue](../../issues) 发回来。

[如何看报告](docs/probe.md) 里说明了每一行的含义，以及每种答案对应哪条路。

## 已完成的部分

| | |
|---|---|
| 协议核心：信封、protobuf 消息、解复用 | 已完成，有电脑上的测试 |
| 探针：车机 USB 驱动允许发什么 | 已完成 |
| 屏幕（第一版页面） | 已完成 |
| 接收端本体：会话、认证、视频、触控、声音 | **尚未编写** |

## 自己构建

需要 Python 3.9 或更高版本；给车机编译程序还需要 `pip install ziglang`。

```sh
pip install -r requirements.txt
python build.py test        # 在电脑上跑协议核心的测试
python build.py package     # 打出两个安装包，以及 Homebrew 仓库
```

`build.py package` 会生成：

| 位置 | 内容 |
|---|---|
| `out/package-app/` | SensusICCOA，与车机上的应用目录一致 |
| `out/package-probe/` | SensusICCOA Probe，同上 |
| `spappstore.json`、`packages/` | Homebrew 仓库，就在本文件夹顶层 |

仓库就是这个文件夹本身：`spappstore.json` 和 `packages/` 直接发布在这里，`packages/0x....zip` 就是两个安装包。
`tools/repo-tool.py`（来自 SPAppstore）用来生成和检查它：

```sh
python tools/repo-tool.py check .        # 按 Homebrew 的标准检查
python tools/repo-tool.py list .         # 列出仓库里的应用
```

发布新版本：改 `app.conf` 里的 `Version` 和 `VersionName`（即 manifest 里的 `ApplicationVersion`），
跑 `python build.py package`，提交 `spappstore.json` 和 `packages/`，然后推送。
只要这个数字比车机上已有的高，Homebrew 就会提示升级。

### 测试

```sh
python build.py test
```

在电脑上跑 `tests/test_*.c` 中的每一个文件，用的是车机上同一份 C 代码。覆盖 CRC 与 20 字节信封、protobuf 读写、
以及用手工构造的码流去测 RTP 与 MPEG-TS 解复用。

| 目录 | 内容 |
|---|---|
| `core/` | 协议部分，与平台无关；车机和电脑上跑的是同一份 C |
| `src/probe.c` | 探针：查明车机 USB 驱动允许发什么 |
| `src/main.cpp` | 应用的视图进程：中控屏上的 Qt 页面 |
| `qml/main.qml` | 那个页面 |
| `tests/` | 协议核心在电脑上的测试 |
| `tools/` | 图标、从 `app.conf` 生成 manifest、Homebrew 仓库工具 |
| `ihu/`、`third_party/` | 编译车机程序需要的东西 |

## 结构说明

* **协议**是 ICCOA CarLink：USB AOA 2.0、有线上的分帧复用、带 CRC-16 的 20 字节信封、protobuf 消息、
  P-256 认证 + AES-128-GCM、WFD RTSP，以及 MPEG-TS 里的 H.264 与 AAC。
  [docs/protocol.md](docs/protocol.md) 记录了查明的协议细节以及出处。
* **车机**是沃尔沃 Sensus IHU 3.2，ARM 上的 Windows CE 7：中控屏上是 Qt 5.1 页面，用车上自带的 H.264 解码器，
  声音走 waveOut，USB 用车上自带的驱动 `aoap.dll`（它负责把手机切换到配件模式）。
* **两个程序**：视图进程负责画屏幕，旁边还应该有一个接收端进程负责占住 USB 线和手机。接收端还没写，
  目前由探针暂代。

## 许可

[GNU 通用公共许可证 v3.0 或更高版本](LICENSE.txt)。你可以使用、修改并按同样许可连同源码再分发，不提供任何担保。

有部分代码使用各自的许可，均与本许可兼容：见 [NOTICE.txt](NOTICE.txt)。

| 部分 | 来源 | 许可 |
|---|---|---|
| 协议事实、USB 驱动的 ioctl 编号 | [SensusAndroidAutoPlus](https://github.com/aaayd/SensusAndroidAutoPlus)（aaayd）；协议部分参考开源项目 [touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa) | GPL-3.0 / GPL-2.0，未复制其代码 |
| `ihu/openihu/` | [OpenIHU](https://github.com/x119/OpenIHU)，X119 | MIT |
| `third_party/bearssl/` | [BearSSL](https://bearssl.org)，Thomas Pornin | MIT |
| `tools/repo-tool.py` | [SPAppstore](https://github.com/aaayd/SPAppstore)，aaayd | PolyForm Noncommercial 1.0.0 |

## Credits

感谢这些作者把工作开源出来：

* **[aaayd](https://github.com/aaayd)** —— [SensusAndroidAutoPlus](https://github.com/aaayd/SensusAndroidAutoPlus)
  和 [SPAppstore](https://github.com/aaayd/SPAppstore)：`ihu/` 下的构建工具、除法运行库、运行时与 manifest 生成器
  （`tools/ihu-manifest.py`），`tools/repo-tool.py`，以及 `aoap.dll` / `UsbDummyClient.dll` 的 ioctl 行为
  （`src/probe.c` 里的 USB 事实全部来自 `SensusAndroidAutoPlus/src/usb.c`）。没有这些，这个项目起不来。
* **[luanqibazao0123-bot](https://github.com/luanqibazao0123-bot)** ——
  [touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa)：第一个在大众途锐（同样是原厂主机、
  ARM、非安卓）上把 ICCOA 有线/无线双模跑通的纯 C 实现。本项目的协议事实全部来自它和它的文档；`core/` 下的代码
  全部按 MIT 思路重写，没有复制它的任何一行。
* **[X119](https://github.com/x119)** —— [OpenIHU](https://github.com/x119/OpenIHU)：`ihu/openihu/`（MIT），
  以及 `host_qt_min.h` / `host_qt.imports` 的来源（qmlhost）。
* **[Thomas Pornin](https://bearssl.org)** —— [BearSSL](https://bearssl.org)：`third_party/bearssl/`（MIT）。
* **[FFmpeg](https://ffmpeg.org)** —— `third_party/ffmpeg/`（LGPL 2.1+）：后续解码 H.264 用。
* **[klusekP](https://github.com/klusekP)** —— [SensusCarPlay-Source](https://github.com/klusekP/SensusCarPlay-Source)：
  `ihu/` 工具链与 `tools/ihu-manifest.py` 的出处（`ihu/` 与 GPL-3.0 工具链承自该项目的体系）。

本项目是独立的，不属于、也不被上述任何一方认可。

---

## English

[中文](#sensusiccoa) | **English**

An ICCOA CarLink receiver for the Volvo Sensus head unit (IHU 3.2, Windows CE 7): an Android phone
that speaks ICCOA CarLink (Xiaomi CarWith, OPPO Car+, vivo Jovi InCar) on the centre screen, over
the car's own USB socket.

It is an app of its own and changes nothing in the car's system. **It is being built and it is not
ready yet**: what is here now is the protocol core and a probe that asks what the unit's USB driver
lets be sent.

> [!CAUTION]
> **Installing unofficial software can permanently damage your car's head unit.** This software is
> provided as is, with no warranty. You use it entirely at your own risk, and the authors accept no
> responsibility for any damage.
>
> Apps have full access to the head unit. Only install apps from people you trust.

> [!IMPORTANT]
> **Not affiliated with Volvo, Apple, Google, Xiaomi, OPPO, vivo or the ICCOA alliance.** No
> firmware, key, certificate or other file of the car is in here. "CarPlay", "Android Auto",
> "CarWith", "Car+" and "Jovi InCar" are trademarks of their owners.

## Install it

The app is installed by [Homebrew](https://github.com/aaayd/SPAppstore), the app store for Sensus
head units. This repository is a Homebrew repository: it holds both packages and the index Homebrew
reads.

1. Install Homebrew on the unit, if it is not there yet: see
   [SPAppstore](https://github.com/aaayd/SPAppstore).
2. In Homebrew open **Repositories**, press **Add repository**, and type `deavnuk/SensusICCOA`
   (or the full address of this folder, if you host it elsewhere).
3. The repository lists two apps:

   | App | What it is |
   |---|---|
   | **SensusICCOA** | the receiver: ICCOA CarLink on the centre screen (being built) |
   | **SensusICCOA Probe** | asks what the unit's USB driver lets be sent to a phone, and writes a report |

4. Press **Install** next to the one you want. Both are for **IHU 3.2 only** and are offered on
   another IHU version greyed out.

An update keeps the app's data folder. To go back to an older version, open **Installed** and
**Versions**.

### Running the probe

The probe is the first thing to run: it answers whether this car's USB driver can do what the
protocol needs, before the receiver is finished.

1. Install **SensusICCOA Probe** from Homebrew and open it once with **no phone** plugged in.
2. Plug in an Android phone that speaks ICCOA CarLink, and open the probe again.
3. Copy `data/probe.txt` out of the app's folder (or save the log). Send both reports back in an
   [issue](../../issues).

[How to read the report](docs/probe.md) says what each line means and which road each answer opens.

## What works

| | |
|---|---|
| The protocol core: the envelope, the protobuf messages, the demuxer | in place, tested on a computer |
| The probe: what the unit's USB driver lets through | in place |
| The screen (a first page) | in place |
| The receiver itself: session, authentication, video, touch, sound | **not written yet** |

## Build it yourself

You need Python 3.9 or newer, and `pip install ziglang` for the unit's programs.

```sh
pip install -r requirements.txt
python build.py test        # the protocol core on this computer
python build.py package     # both packages, and the Homebrew repository with them
```

`build.py package` writes:

| Where | What |
|---|---|
| `out/package-app/` | SensusICCOA, the folder as it sits on the unit |
| `out/package-probe/` | SensusICCOA Probe, the same |
| `spappstore.json`, `packages/` | the Homebrew repository, at the top of this folder |

The repository is this folder itself: `spappstore.json` and `packages/` are published here, and
`packages/0x....zip` are the two packages. `tools/repo-tool.py` (from SPAppstore) makes and checks
it:

```sh
python tools/repo-tool.py check .        # as Homebrew judges it
python tools/repo-tool.py list .         # what the repository holds
```

To publish a new version, raise `Version` and `VersionName` in `app.conf` (the manifest's
`ApplicationVersion`), `python build.py package`, commit `spappstore.json` and `packages/`, and
push. Homebrew offers the update when the number is higher than the one it has.

### The tests

```sh
python build.py test
```

runs every `tests/test_*.c` on this computer, against the same C the unit runs. They cover the CRC
and the 20-byte envelope, the protobuf reader and writer, and the RTP and MPEG-TS demuxer against a
stream built by hand.

| Folder | |
|---|---|
| `core/` | the protocol, platform free; the same C runs on the unit and on this computer |
| `src/probe.c` | the probe: what the unit's USB driver lets be sent |
| `src/main.cpp` | the view process of the app: the Qt page on the centre screen |
| `qml/main.qml` | that page |
| `tests/` | the tests of the core on this computer |
| `tools/` | the icons, the manifest from `app.conf`, the Homebrew repository tool |
| `ihu/`, `third_party/` | what is needed to build for the head unit |

## How it is put together

* **The protocol** is ICCOA CarLink: USB AOA 2.0, a framed multiplexer on the cable, a 20-byte
  envelope with a CRC-16, protobuf messages, P-256 authentication with AES-128-GCM, WFD RTSP, and
  H.264 and AAC in MPEG-TS. [docs/protocol.md](docs/protocol.md) has what was found out about it
  and where it is written down.
* **The unit** is a Volvo Sensus IHU 3.2, Windows CE 7 on an ARM: a Qt 5.1 page on the centre
  screen, the car's own H.264 decoder, waveOut for sound, and its own USB driver, `aoap.dll`, which
  puts a phone into accessory mode.
* **Two programs**: the view process draws the screen, and a receiver beside it would hold the
  cable and the phone. The receiver is not written yet; the probe stands in for it until then.

## Licence

[GNU General Public License v3.0 or later](LICENSE.txt). You may use, change and pass it on, also
changed, under the same licence and with its source code. There is no warranty.

Some parts have licences of their own, all of them compatible: see [NOTICE.txt](NOTICE.txt).

| Part | From | Licence |
|---|---|---|
| Protocol facts, the USB driver's ioctl codes | [SensusAndroidAutoPlus](https://github.com/aaayd/SensusAndroidAutoPlus), aaayd; and the open source [touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa) for the protocol | GPL-3.0 / GPL-2.0, no code of theirs is copied |
| `ihu/openihu/` | [OpenIHU](https://github.com/x119/OpenIHU), X119 | MIT |
| `third_party/bearssl/` | [BearSSL](https://bearssl.org), Thomas Pornin | MIT |
| `tools/repo-tool.py` | [SPAppstore](https://github.com/aaayd/SPAppstore), aaayd | PolyForm Noncommercial 1.0.0 |

## Credits

Thank you to the people who shared their work:

* **[aaayd](https://github.com/aaayd)** — [SensusAndroidAutoPlus](https://github.com/aaayd/SensusAndroidAutoPlus)
  and [SPAppstore](https://github.com/aaayd/SPAppstore): the build tools, the division runtime and
  the runtime under `ihu/`, the manifest writer (`tools/ihu-manifest.py`), `tools/repo-tool.py`, and
  the ioctl behaviour of `aoap.dll` / `UsbDummyClient.dll` (every USB fact in `src/probe.c` comes
  from `SensusAndroidAutoPlus/src/usb.c`). Without this the project would not start.
* **[luanqibazao0123-bot](https://github.com/luanqibazao0123-bot)** —
  [touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa): the first pure C
  implementation that got ICCOA working, wired and wireless, on a factory head unit that is not
  Android (a VW Touareg MH2p). Every protocol fact here comes from it and its notes; the C in
  `core/` is written anew and copies no line of it.
* **[X119](https://github.com/x119)** — [OpenIHU](https://github.com/x119/OpenIHU): `ihu/openihu/`
  (MIT) and the source of `host_qt_min.h` / `host_qt.imports` (qmlhost).
* **[Thomas Pornin](https://bearssl.org)** — [BearSSL](https://bearssl.org): `third_party/bearssl/`
  (MIT).
* **[FFmpeg](https://ffmpeg.org)** — `third_party/ffmpeg/` (LGPL 2.1+): for the H.264 decoding to
  come.
* **[klusekP](https://github.com/klusekP)** — [SensusCarPlay-Source](https://github.com/klusekP/SensusCarPlay-Source):
  where the `ihu/` toolchain and `tools/ihu-manifest.py` come from (the `ihu/` and GPL-3.0 tooling
  follow that project's layout).

An independent project, not part of or endorsed by any of them.
