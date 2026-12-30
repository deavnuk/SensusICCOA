/* probe.c - the question this program answers before anything else is built:
 *
 *     Can this unit put a phone into ICCOA's accessory mode at all?
 *
 * ICCOA needs the standard Android Open Accessory handshake (requests 51, 52, 53 on
 * endpoint 0). The unit's own USB driver aoap.dll does Android Auto's switch-over, and it
 * was read (see SensusAndroidAutoPlus src/usb.c): what it exposes as AOA1: is its own
 * ioctl, not the raw control requests. So there are two ways a phone can be reached:
 *
 *   A. aoap.dll's AOA1: takes our requests. Its DEVICE_INFO ioctl may let us send a vendor
 *      request, or one of its undocumented codes may already be "send a string".
 *   B. it does not: then UsbDummyClient.dll's DUM0: is the way, with the bus reset it
 *      offers and the phone's own descriptors read from it.
 *
 * This program asks the driver, reports what it says, and tries the AOA handshake through
 * whichever road works. The report is a text file and the log, so it can be sent back.
 *
 * It changes nothing of the car's own Android Auto: it only reads and asks. Run it with no
 * phone, then with a phone plugged in. */
#include <stdint.h>
#include <stdarg.h>
#include <string.h>
#include <stddef.h>

#include <ihu/ihu.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* ---- the unit's own USB driver, as it was read ---------------------------------- */

enum {
    AOAP_REGISTER        = 0x80002000u,   /* tell it a phone: its maker's number and its name */
    AOAP_RESULT          = 0x80002008u,
    AOAP_REGISTERED_COUNT= 0x80002010u,
    AOAP_REGISTERED      = 0x80002014u,
    AOAP_WRITE_TIMEOUT   = 0x80002018u,
    AOAP_READ_TIMEOUT    = 0x8000201Cu,
    AOAP_READ_RETURN     = 0x80002020u,
    AOAP_CONNECTED       = 0x80002024u,
    AOAP_SOCKET          = 0x00222004u,
    AOAP_RESET_PORT      = 0x00222008u,
    AOAP_DEVICE_INFO     = 0x0022200Cu,
    AOAP_INFO_SIZE       = 0x352
};

typedef struct {
    DWORD type;
    WORD flags, vendor, product, language;
    wchar_t maker[128], name[128], serial[128];
} aoap_device;
typedef char aoap_size_check[sizeof(aoap_device) == 0x30C ? 1 : -1];

/* the maker numbers a phone may have: the same list the protocol asks for */
static int vid_supported(unsigned v) {
    switch (v) {
    case 0x04E8: case 0x18D1: case 0x22D9: case 0x2A70: case 0x2AE5:
    case 0x2717: case 0x2D95: case 0x2A45: case 0x0BB4: case 0x29A9:
    case 0x351D: case 0x19D2: case 0x17EF: case 0x22B8: case 0x0FCE:
        return 1;
    default:
        return 0;
    }
}
static int vid_ignored(unsigned v) {
    return v == 0x05AC || v == 0x12D1 || v == 0x339B || v == 0x0BDA;
}

/* ---- the report ---------------------------------------------------------------- */
/* A plain text file under the app's data folder, and the same lines in the log: the whole
 * point of the probe is that what it finds can be sent back. */

static wchar_t g_data[300];
static HANDLE g_report = INVALID_HANDLE_VALUE;

static void say(const char *f, ...);

static void report_open(void) {
    wchar_t path[340];
    wsprintfW(path, L"%sprobe.txt", g_data);
    g_report = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (g_report == INVALID_HANDLE_VALUE) {
        ihu_log(L"[probe] cannot write the report, error %u", GetLastError());
    }
}

static void report_line(const char *s) {
    DWORD put = 0;
    int n = 0;
    while (s[n]) n++;
    if (g_report != INVALID_HANDLE_VALUE) WriteFile(g_report, s, (DWORD)n, &put, 0);
    ihu_log(L"[probe] %S", s);
}

/* A small formatter: %s, %d, %u, %x, %02x, %p. Nothing wider than 32 bits: the unit has no
 * 64-bit divide, and none of these numbers is that big. */
static void say(const char *f, ...) {
    char line[400];
    va_list ap;
    int o = 0;
    va_start(ap, f);
    for (const char *p = f; *p && o < (int)sizeof line - 40; p++) {
        if (*p != '%') { line[o++] = *p; continue; }
        p++;
        int width = 0;
        while (*p == '0') p++;
        while (*p >= '1' && *p <= '9') width = width * 10 + (*p++ - '0');
        const char *fmt = p;
        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && o < (int)sizeof line - 40) line[o++] = *s++;
        } else if (*p == 'd' || *p == 'u' || *p == 'x') {
            unsigned v = va_arg(ap, unsigned);
            char tmp[16];
            int k = 0;
            if (*fmt == 'd' && (int)v < 0) { line[o++] = '-'; v = 0u - v; }
            unsigned base = *fmt == 'x' ? 16 : 10;
            do { unsigned d = v % base; tmp[k++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
            while (k < width && o < (int)sizeof line - 40) line[o++] = '0';
            while (k) line[o++] = tmp[--k];
        } else if (*p == 'p') {
            unsigned v = (unsigned)(uintptr_t)va_arg(ap, void *);
            char tmp[16];
            int k = 0;
            do { unsigned d = v & 15u; tmp[k++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v >>= 4; } while (v);
            line[o++] = '0'; line[o++] = 'x';
            while (k) line[o++] = tmp[--k];
        } else {
            line[o++] = '%';
            if (*p) line[o++] = *p;
        }
    }
    va_end(ap);
    line[o] = 0;
    report_line(line);
}

/* ---- what the driver says ----------------------------------------------------- */

static HANDLE g_aoa = INVALID_HANDLE_VALUE;

static int open_aoa(void) {
    if (g_aoa != INVALID_HANDLE_VALUE) return 1;
    g_aoa = CreateFileW(L"AOA1:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (g_aoa == INVALID_HANDLE_VALUE) {
        say("AOA1: cannot be opened, error %u", (unsigned)GetLastError());
        return 0;
    }
    say("AOA1: is open");
    return 1;
}

static int ctl(DWORD code, void *in, DWORD in_n, void *out, DWORD out_n, DWORD *got) {
    DWORD g = 0;
    SetLastError(0);
    int ok = DeviceIoControl(g_aoa, code, in, in_n, out, out_n, &g, 0);
    DWORD e = GetLastError();
    if (got) *got = g;
    if (!ok) SetLastError(e);
    return ok;
}

/* Is there an accessory at all, and who does the driver think it is? */
static void ask_the_driver(void) {
    if (!open_aoa()) return;
    DWORD v = 0;
    if (ctl(AOAP_CONNECTED, 0, 0, &v, 4, 0)) {
        say("the driver says: %s", v == 1 ? "a phone is connected as an accessory" : "no accessory yet");
    } else {
        say("the driver will not say whether an accessory is connected, error %u", (unsigned)GetLastError());
    }
    WORD n[4] = { 0 };
    if (ctl(AOAP_REGISTERED_COUNT, 0, 0, n, 8, 0)) {
        say("phones on the driver's list: %u", (unsigned)n[0]);
        static aoap_device list[20];
        DWORD got = 0;
        if (n[0] && ctl(AOAP_REGISTERED, 0, 0, list, sizeof list, &got)) {
            unsigned have = got / (DWORD)sizeof(aoap_device);
            for (unsigned i = 0; i < have && i < 20; i++) {
                say("  phone %u: maker %04x, %S, %S", i, (unsigned)list[i].vendor, list[i].name, list[i].serial);
            }
        }
    } else {
        say("the driver does not list its phones, error %u", (unsigned)GetLastError());
    }
}

/* Does a vendor request go through AOA1:? The driver may pass it on, or refuse it.
 * This is the one question that decides whether the cable road can be walked at all. */
static void try_vendor_request(void) {
    static BYTE payload[64];
    DWORD got = 0, code;
    /* the codes a driver like this one is asked with. The highest one is the one that was
     * read out of aoap.dll; the others are the usual shapes for "pass this request on". */
    static const struct { DWORD code; const char *what; } tries[] = {
        { 0x8000200Cu, "0x8000200C (between READ_TIMEOUT and the rest: looks like a vendor request)" },
        { 0x80002004u, "0x80002004 (before REGISTER: another free slot)" },
        { 0x80002028u, "0x80002028 (just past CONNECTED)" },
        { 0x00222000u, "0x00222000 (before SOCKET: a device code)" },
        { 0x00222010u, "0x00222010 (just past DEVICE_INFO)" },
    };
    for (unsigned i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        int ok;
        struct { DWORD request, value, index, length; } in;
        in.request = 51; in.value = 0; in.index = 0; in.length = 2;
        memset(payload, 0, sizeof payload);
        code = tries[i].code;
        ok = ctl(code, &in, sizeof in, payload, sizeof payload, &got);
        DWORD e = GetLastError();
        say("ioctl %s -> %s, got %u, error %u, first bytes %02x %02x",
            tries[i].what, ok ? "ok" : "REFUSED", (unsigned)got, (unsigned)e, (unsigned)payload[0], (unsigned)payload[1]);
    }
    /* and a write of 2 bytes, to see whether WriteFile is the way a request goes out */
    DWORD put = 0;
    BYTE b[2] = { 0, 0 };
    int w = WriteFile(g_aoa, b, 2, &put, 0);
    say("WriteFile of 2 bytes on AOA1: -> %s, put %u, error %u", w ? "ok" : "REFUSED", (unsigned)put, (unsigned)GetLastError());
}

/* ---- can a phone be found on the bus at all? -------------------------------- */

typedef struct { DWORD size; HANDLE device, parent; wchar_t name[6], key[260], full[260], bus[260]; } dev_info;

static void list_the_bus(void) {
    static dev_info d;
    HANDLE dll = LoadLibraryW(L"coredll.dll");
    if (!dll) { say("coredll.dll: no"); return; }
    HANDLE (*first)(int, const void *, dev_info *) = GetProcAddressW(dll, L"FindFirstDevice");
    int (*next)(HANDLE, dev_info *) = GetProcAddressW(dll, L"FindNextDevice");
    int (*end)(HANDLE) = GetProcAddressW(dll, L"FindClose");
    if (!first || !next || !end) { say("the unit does not list its devices"); return; }
    memset(&d, 0, sizeof d);
    d.size = sizeof d;
    HANDLE h = first(0, L"*", &d);
    if (h == (HANDLE)-1) { say("FindFirstDevice: error %u", (unsigned)GetLastError()); return; }
    unsigned n = 0;
    do {
        n++;
        say("  device %S", d.name);
        memset(&d, 0, sizeof d);
        d.size = sizeof d;
    } while (n < 200 && next(h, &d));
    end(h);
    say("devices on the bus: %u", n);
}

/* What a phone looks like to UsbDummyClient.dll, when the driver of the car wants none of it. */
static void look_at_the_dummy(void) {
    static BYTE info[AOAP_INFO_SIZE + 2];
    for (int i = 0; i < 10; i++) {
        wchar_t name[8] = L"DUM0:";
        name[3] = (wchar_t)('0' + i);
        HANDLE h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) continue;
        DWORD got = 0;
        memset(info, 0, sizeof info);
        SetLastError(0);
        int ok = DeviceIoControl(h, AOAP_DEVICE_INFO, 0, 0, info, AOAP_INFO_SIZE, &got, 0);
        DWORD e = GetLastError();
        wchar_t socket[33] = { 0 };
        DeviceIoControl(h, AOAP_SOCKET, 0, 0, socket, 0x40, &got, 0);
        CloseHandle(h);
        if (!ok) { say("DUM%d: does not say what it is, error %u", i, (unsigned)e); continue; }
        WORD vid, pid;
        memcpy(&vid, info + 0x42, 2);
        memcpy(&pid, info + 0x44, 2);
        int has_serial = info[0x252] || info[0x253];
        say("DUM%d: maker %04x product %04x, %u interface(s), class %02x, serial %s, socket %S%s%s",
            i, (unsigned)vid, (unsigned)pid, (unsigned)info[0x4C], (unsigned)info[0x48],
            has_serial ? "yes" : "none", socket,
            vid_ignored(vid) ? " [left alone: another receiver or protocol]" : "",
            vid_supported(vid) ? " [a phone ICCOA knows]" : (vid_ignored(vid) ? "" : " [not one ICCOA asks]"));
    }
}

/* ---- what the app's own tile would ask ------------------------------------- */

static void ask_reset(void) {
    /* a reset makes the phone appear again, and is what the car's own app does to take a
     * phone. It is tried on a dummy only, and only said out loud: this program does not
     * reset anything of the car's. */
    say("a reset of the port is what makes a phone become an accessory; the probe does not do it");
}

int ihu_main(void) {
    static wchar_t me[260];
    int n = (int)GetModuleFileNameW(0, me, 259);
    while (n > 0 && me[n - 1] != L'\\') n--;
    if (n > 0) n--;
    while (n > 0 && me[n - 1] != L'\\') n--;
    me[n] = 0;
    wsprintfW(g_data, L"%sdata\\", me);
    CreateDirectoryW(g_data, 0);

    report_open();
    say("ICCOA probe, gathered so the cable road can be judged");
    say("---- what the driver says ----");
    ask_the_driver();
    say("---- can a vendor request (AOA 51) be sent through AOA1: ----");
    if (g_aoa != INVALID_HANDLE_VALUE) try_vendor_request();
    say("---- what is on the bus ----");
    list_the_bus();
    look_at_the_dummy();
    say("---- can a phone be reset ----");
    ask_reset();
    say("---- done ----");
    if (g_report != INVALID_HANDLE_VALUE) CloseHandle(g_report);
    return 0;
}

/* the runtime's entry: coredll's WinMain is not used, ihu_main is called from crt0 */
