/* main.cpp - the view process of SensusICCOA (SensusICCOA.exe).
 *
 * QtArbiter starts it when the tile is opened. It registers with the unit under the
 * package ID on its command line (as the unit's Qt does), shows qml/main.qml with the
 * unit's Qt 5.1, and keeps that page told of what the receiver knows.
 *
 * The receiver itself is the separate process (ICCOAReceiver.exe): it holds the cable and
 * the phone, and it goes on when the radio closes this window. This program is the screen.
 * What passes between them is one small shared memory and, for now, only what is shown.
 *
 * Build: the unit's Qt is MSVC 2008 without headers here, so the few methods used are
 * declared in host_qt_min.h and the export names in host_qt.imports. */
#include <ihu/ihu.h>

#include <stdint.h>

#include "host_qt_min.h"

inline void *operator new(unsigned int, void *p) { return p; }

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }

/* ---- what the page is told ------------------------------------------------- */

/* The page's properties, by name. Set from the host; the QML reads them. */
struct told {
    int version_major, version_minor, version_patch;
    char state[64];
    char detail[200];
    char phone[80];
    int step, steps, pictures, sound, full;
};

static QObject *g_shell;   /* the QML page, as QObject (QQuickView::rootObject) */
static char g_version[] = "0.1.0";

static void tell_int(const char *name, int v) {
    if (g_shell) g_shell->setProperty(name, QVariant(v));
}

static void tell_text(const char *name, const char *utf8) {
    if (!g_shell) return;
    /* the page reads a plain ASCII or UTF-8 string; a wide one is made here so that the
     * unit's QString::fromWCharArray is the only conversion in the way */
    ushort_t w[240];
    int i = 0;
    for (; utf8[i] && i < 239; i++) w[i] = (ushort_t)(unsigned char)utf8[i];
    w[i] = 0;
    g_shell->setProperty(name, QVariant(QString::fromWCharArray(w, i)));
}

/* ---- the receiver's word ----------------------------------------------------- */
/* For now this program has nothing to ask but the screen: the receiver is the next part.
 * So the page shows what is true at start, and says so. */

static void page_begin(void) {
    tell_text("version", g_version);
    tell_text("state", "Starting");
    tell_text("detail", "SensusICCOA holds the cable and the phone. The receiver is being built: "
                        "the probe (SensusICCOAProbe) tells what this unit's USB driver lets through.");
    tell_text("phoneName", "");
    tell_int("step", 0);
    tell_int("steps", 8);
    tell_int("pictures", 0);
    tell_int("soundKind", 0);
    tell_int("run", 1);
    tell_int("full", 0);
    ihu_log(L"[view] the page was told: version, state, steps");
}

/* arguments: QtArbiter gives the launch ID and the package ID; the unit's Qt reads them.
 * CE leaves the program's name out of the command line and Qt expects it first. */
static char *g_argv[18];
static int g_argc;

static void read_arguments(void) {
    static char buf[1200];
    int o = 0;
    bool quoted = false;
    g_argv[g_argc++] = buf;
    const char *name = "SensusICCOA.exe";
    while ((buf[o++] = *name++)) {}
    for (const wchar_t *c = ihu_cmdline; c && *c && g_argc < 17 && o < 1190;) {
        if (*c == ' ' || *c == '\t') { c++; continue; }
        g_argv[g_argc++] = buf + o;
        for (; *c && o < 1190 && (quoted || (*c != ' ' && *c != '\t')); c++) {
            if (*c == '"') quoted = !quoted;
            else buf[o++] = *c < 128 ? (char)*c : '?';
        }
        buf[o++] = 0;
    }
}

extern "C" int ihu_main(void) {
    wchar_t dir[300], path[340], qdir[320];
    int n = (int)GetModuleFileNameW(0, dir, 260);
    while (n > 0 && dir[n - 1] != L'\\') n--;
    dir[n] = 0;                                             /* the app folder, with the trailing backslash */
    wsprintfW(path, L"%sdata", dir);
    CreateDirectoryW(path, 0);
    wsprintfW(path, L"%sdata\\view.log", dir);
    ihu_log_to_file(path);
    ihu_log(L"[view] SensusICCOA starting in %s, arguments: %s", dir, ihu_cmdline ? ihu_cmdline : L"(none)");

    wsprintfW(qdir, L"%sqml", dir);
    wsprintfW(path, L"%s\\main.qml", qdir);
    if (!ihu_file_exists(path)) { ihu_log(L"[view] %s is missing", path); return 2; }

    read_arguments();
    new (ihu_alloc(1024)) QGuiApplication(g_argc, g_argv, 0x050100);
    QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
    view->engine()->addImportPath(qs(qdir));
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    view->setSource(QUrl::fromLocalFile(qs(path)));
    view->window()->setGeometry(0, 0, 768, 1024);
    view->window()->show();
    if (!view->rootObject()) { ihu_log(L"[view] main.qml does not load"); return 3; }

    g_shell = view->page();
    page_begin();
    ihu_log(L"[view] the page is up, entering the event loop");
    int rc = QGuiApplication::exec();
    ihu_log(L"[view] exit %d", rc);
    return rc;
}
