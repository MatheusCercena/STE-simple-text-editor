#include <QApplication>
#include <QColor>
#include <QMainWindow>
#include <QPalette>
#include <QString>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("Simple Text Editor"));
    window.resize(1024, 640);

    // Fixed pure-black theme (#000000) with high-contrast foreground text (FR-04).
    QPalette palette = window.palette();
    palette.setColor(QPalette::Window, QColor(Qt::black));
    palette.setColor(QPalette::Base, QColor(Qt::black));
    palette.setColor(QPalette::WindowText, QColor(Qt::white));
    palette.setColor(QPalette::Text, QColor(Qt::white));
    window.setPalette(palette);
    window.setAutoFillBackground(true);

    window.show();
    return app.exec();
}
