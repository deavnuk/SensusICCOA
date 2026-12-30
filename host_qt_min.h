/* host_qt_min.h - the hand-kept declarations of the unit's Qt 5.1 that the app's host uses.
 * From OpenIHU's qmlhost (qmlhost.cpp / qt_min.h, MIT, X119), with what this app adds:
 * setProperty and the string form of QVariant, so the host can tell the QML page what it
 * knows. Nothing here passes a float by value: the unit's Qt is softfp and a float argument
 * would go in the wrong register. */
#pragma once
typedef unsigned short ushort_t;

class QString {
public:
  ~QString();
  static QString fromWCharArray(const ushort_t *s, int size);
  void *d;
};
class QUrl {
public:
  ~QUrl();
  static QUrl fromLocalFile(const QString &file);
  void *d;
};
class QVariant {
public:
  QVariant(int v);
  QVariant(const QString &v);
  ~QVariant();
  alignas(8) char d[16];
};
/* the real QObject is bigger than this; only the two methods used are named */
/* QQuickItem is a QObject: the page's properties are set through QObject */
class QQuickItem;
class QObject {
public:
  bool setProperty(const char *name, const QVariant &value);
};
class QWindow {
public:
  void show();
  void showFullScreen();
  void setGeometry(int x, int y, int w, int h);
};
class QQmlEngine {
public:
  void addImportPath(const QString &dir);
};
class QQuickView {
public:
  enum ResizeMode { SizeViewToRootObject, SizeRootObjectToView };
  explicit QQuickView(QWindow *parent);
  void setSource(const QUrl &url);
  void setResizeMode(ResizeMode mode);
  QQmlEngine *engine() const;
  QWindow *window() { return reinterpret_cast<QWindow *>(this); }
  QQuickItem *rootObject() const;
  QObject *page() const { return reinterpret_cast<QObject *>(rootObject()); }
};
class QGuiApplication {
public:
  QGuiApplication(int &argc, char **argv, int flags);
  static int exec();
};
