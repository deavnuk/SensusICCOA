# 探针：它问什么，报告怎么读

**中文** | [English](#english)

`SensusICCOAProbe.exe` 只回答一个问题：**这台车机能不能把手机切到 ICCOA 的配件模式？**

它不改动车机自带 Android Auto 的任何东西，只读取、询问，并把结果写到应用目录下的
`data/probe.txt`（同样的行也会进日志）。

## 运行

1. 在 Homebrew 里安装 **SensusICCOA Probe**（安装步骤见 [README](../README.md)），
   先**不插手机**，打开一次；
2. 保留这一次的 `data/probe.txt`；
3. 插上一台支持 ICCOA 的手机（小米 CarWith、OPPO Car+、vivo Jovi InCar）；
4. 再打开一次，保留第二次的 `data/probe.txt`，把两份都发回来。

## 报告里每一行的含义

```
AOA1: is open
the driver says: a phone is connected as an accessory    <- AOAP_CONNECTED = 1
phones on the driver's list: 1
  phone 0: maker 2717, MI 14, 3c4f8b2e                   <- AOAP_REGISTERED
```

然后是关键的一问：

```
ioctl 0x8000200C ... -> REFUSED, got 0, error 87
```

`error 87`（ERROR_INVALID_PARAMETER）表示驱动不认识这个编号。返回 `error 0` 且有字节回来，
或返回 `error 2`（文件未找到）但带回了值，就表示这个编号能用，或请求已经发出并且手机回了话。
**这一行决定走哪条路。**

然后是总线上的设备，这是兜底驱动看到的：

```
devices on the bus: 3
  device AOA1:
  device DUM0:
  device COM1:
DUM0: maker 2717 product 6860, 1 interface(s), class 00, serial yes, socket 02&01 [a phone ICCOA knows]
```

`[a phone ICCOA knows]` 表示厂商号在协议要求的名单里；标着
`[left alone: another receiver or protocol]` 的是苹果或 HiCar 手机，ICCOA 永不碰它。

## 每种答案对应哪条路

| 报告里看到什么 | 走哪条路 |
|---|---|
| 某个 ioctl 有字节返回，或 `WriteFile` 的 2 字节被接受 | **Road A**：协议走 `aoap.dll`，与 Android Auto 同一条路 |
| 所有 ioctl 都 `REFUSED`，也没有出现 accessory | **Road B**：走 `UsbDummyClient.dll` 的 `DUM0:` 和它的端口复位，AOA 握手要自己发 |
| `DUM0:` 认得这台手机，但拿不到厂商号 | 总线读不出来：手机得另找办法，这是该停下来重新想的点 |
| `AOA1:` 根本打不开 | 驱动不在：有线这条路走不通 |

---

## English

[中文](#探针它问什么报告怎么读) | **English**

`SensusICCOAProbe.exe` answers one question: **can this unit put a phone into ICCOA's accessory
mode?**

It changes nothing of the car's own Android Auto. It reads, asks, and writes `data/probe.txt` next
to itself (the same lines go to the log).

### Running it

1. install **SensusICCOA Probe** from Homebrew (see the [README](../README.md)), and open it once
   with **no phone** plugged in;
2. keep that `data/probe.txt`;
3. plug in a phone that speaks ICCOA (Xiaomi CarWith, OPPO Car+, vivo Jovi InCar);
4. open it again, keep that second `data/probe.txt`, and send both back.

### What the lines mean

```
AOA1: is open
the driver says: a phone is connected as an accessory    <- AOAP_CONNECTED = 1
phones on the driver's list: 1
  phone 0: maker 2717, MI 14, 3c4f8b2e                   <- AOAP_REGISTERED
```

Then the question itself:

```
ioctl 0x8000200C ... -> REFUSED, got 0, error 87
```

`error 87` (ERROR_INVALID_PARAMETER) means the driver does not know that code. `error 0` with
bytes back, or `error 2` (file not found) with a value, means the code works, or a request went
out and the phone answered. **This is the line that decides the road.**

Then the bus, as the catch-all driver sees it:

```
devices on the bus: 3
  device AOA1:
  device DUM0:
  device COM1:
DUM0: maker 2717 product 6860, 1 interface(s), class 00, serial yes, socket 02&01 [a phone ICCOA knows]
```

`[a phone ICCOA knows]` means the maker's number is on the list the protocol asks for; a phone
marked `[left alone: another receiver or protocol]` is an Apple or a HiCar phone, which ICCOA
never touches.

### What each answer means for the next step

| What the probe shows | The road |
|---|---|
| an ioctl answers with bytes, or `WriteFile` of 2 bytes is accepted | **Road A**: the protocol goes through `aoap.dll`, the way Android Auto does |
| every ioctl `REFUSED` and no accessory appears | **Road B**: `UsbDummyClient.dll`'s `DUM0:` and its port reset; the AOA handshake has to be sent by hand |
| `DUM0:` reports the phone but no maker's number | the bus cannot be read: the phone would have to be found another way, and this is the point to stop and think again |
| `AOA1:` cannot be opened at all | the driver is not there: nothing of the cable road can be walked |
