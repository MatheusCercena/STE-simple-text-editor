#include "ui/WindowAppearance.h"

#include <QApplication>
#include <QEvent>
#include <QObject>
#include <QWidget>

#if defined(Q_OS_WIN)
#include <dwmapi.h>
#include <windows.h>
#endif

namespace ste {

namespace {

#if defined(Q_OS_WIN)
// DWMWA_USE_IMMERSIVE_DARK_MODE = 20 on Windows 10 20H1+ / Windows 11, 19 on Windows 10 1809–1909.
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaUseImmersiveDarkModeLegacy = 19;

class DarkTitleBarFilter final : public QObject {
public:
    explicit DarkTitleBarFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        const QEvent::Type type = event->type();
        if (type == QEvent::Show || type == QEvent::WinIdChange || type == QEvent::Polish) {
            if (auto* widget = qobject_cast<QWidget*>(watched);
                widget != nullptr && widget->isWindow()) {
                applyDarkTitleBar(widget);
            }
        }
        return QObject::eventFilter(watched, event);
    }
};
#endif

} // namespace

void applyDarkTitleBar(QWidget* widget) noexcept {
#if defined(Q_OS_WIN)
    if (widget == nullptr || !widget->isWindow() || !widget->testAttribute(Qt::WA_WState_Created)) {
        return;
    }
    const WId wid = widget->internalWinId();
    if (wid == 0) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(wid);
    const BOOL enabled = TRUE;
    if (FAILED(
            ::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &enabled, sizeof(enabled)))) {
        (void)::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeLegacy, &enabled,
                                      sizeof(enabled));
    }
#else
    Q_UNUSED(widget);
#endif
}

void installDarkTitleBarFilter(QApplication& app) {
#if defined(Q_OS_WIN)
    auto* filter = new DarkTitleBarFilter(&app);
    app.installEventFilter(filter);
#else
    Q_UNUSED(app);
#endif
}

} // namespace ste
