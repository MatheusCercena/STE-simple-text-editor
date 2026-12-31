#pragma once

class QApplication;
class QWidget;

namespace ste {

// Applies OS-native dark title bar chrome (Windows DWMWA_USE_IMMERSIVE_DARK_MODE) to a top-level
// widget so window frames match the pure-black theme (FR-04). No-op on non-Windows platforms.
void applyDarkTitleBar(QWidget* widget) noexcept;

// Installs an application-wide event filter that applies dark title bar styling to every
// top-level window and dialog (including QMessageBox and QFileDialog) on Windows. No-op on Linux.
void installDarkTitleBarFilter(QApplication& app);

} // namespace ste
