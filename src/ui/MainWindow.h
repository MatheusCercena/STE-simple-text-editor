#pragma once

#include <QMainWindow>

class QCloseEvent;
class QEvent;

namespace ste {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;
};

} // namespace ste
