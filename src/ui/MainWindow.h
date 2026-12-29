#pragma once

#include <QMainWindow>

class QCloseEvent;
class QEvent;
class QSplitter;
class QTreeView;
class QWidget;

namespace ste {

class NodeTreeModel;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    NodeTreeModel* nodeTreeModel() const noexcept;
    QTreeView* sidebarTreeView() const noexcept;

protected:
    void changeEvent(QEvent* event) override; // NFR-17: light hibernation on minimize
    void closeEvent(QCloseEvent* event) override;

private:
    QSplitter* m_splitter = nullptr;
    NodeTreeModel* m_nodeTreeModel = nullptr;
    QTreeView* m_sidebarTreeView = nullptr;
    QWidget* m_editorPlaceholder = nullptr;
};

} // namespace ste
