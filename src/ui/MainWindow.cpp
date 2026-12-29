#include "ui/MainWindow.h"

#include "models/NodeTreeModel.h"

#include <QAbstractItemView>
#include <QCloseEvent>
#include <QColor>
#include <QEvent>
#include <QPalette>
#include <QSplitter>
#include <QString>
#include <QTreeView>
#include <QWidget>

namespace ste {

namespace {
constexpr int kDefaultWindowWidth = 1024;
constexpr int kDefaultWindowHeight = 640;
constexpr int kDefaultSidebarWidth = 260;
constexpr int kMinimumSidebarWidth = 180;
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("Simple Text Editor"));
    resize(kDefaultWindowWidth, kDefaultWindowHeight);

    // Fixed pure-black theme (#000000) with high-contrast foreground text (FR-04).
    QPalette darkPalette = palette();
    darkPalette.setColor(QPalette::Window, QColor(Qt::black));
    darkPalette.setColor(QPalette::Base, QColor(Qt::black));
    darkPalette.setColor(QPalette::AlternateBase, QColor(0x0D, 0x0D, 0x0D));
    darkPalette.setColor(QPalette::WindowText, QColor(Qt::white));
    darkPalette.setColor(QPalette::Text, QColor(Qt::white));
    darkPalette.setColor(QPalette::Highlight, QColor(0x22, 0x22, 0x22));
    darkPalette.setColor(QPalette::HighlightedText, QColor(Qt::white));
    setPalette(darkPalette);
    setAutoFillBackground(true);

    setStyleSheet(QStringLiteral(
        "QMainWindow, QWidget#editorPlaceholder { background-color: #000000; color: #FFFFFF; }"
        "QSplitter::handle { background-color: #1F1F1F; width: 2px; }"
        "QTreeView#sidebarTreeView {"
        "  background-color: #000000;"
        "  color: #FFFFFF;"
        "  border: none;"
        "  outline: 0;"
        "}"
        "QTreeView#sidebarTreeView::item { padding: 3px 6px; }"
        "QTreeView#sidebarTreeView::item:selected {"
        "  background-color: #222222;"
        "  color: #FFFFFF;"
        "}"
        "QTreeView#sidebarTreeView::item:hover {"
        "  background-color: #141414;"
        "}"));

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->setChildrenCollapsible(false);

    m_nodeTreeModel = new NodeTreeModel(this);

    m_sidebarTreeView = new QTreeView(m_splitter);
    m_sidebarTreeView->setObjectName(QStringLiteral("sidebarTreeView"));
    m_sidebarTreeView->setModel(m_nodeTreeModel);
    m_sidebarTreeView->setHeaderHidden(true);
    m_sidebarTreeView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_sidebarTreeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_sidebarTreeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sidebarTreeView->setUniformRowHeights(true);
    m_sidebarTreeView->setMinimumWidth(kMinimumSidebarWidth);
    m_sidebarTreeView->setPalette(darkPalette);

    m_editorPlaceholder = new QWidget(m_splitter);
    m_editorPlaceholder->setObjectName(QStringLiteral("editorPlaceholder"));
    m_editorPlaceholder->setPalette(darkPalette);
    m_editorPlaceholder->setAutoFillBackground(true);

    m_splitter->addWidget(m_sidebarTreeView);
    m_splitter->addWidget(m_editorPlaceholder);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({kDefaultSidebarWidth, kDefaultWindowWidth - kDefaultSidebarWidth});

    setCentralWidget(m_splitter);
}

NodeTreeModel* MainWindow::nodeTreeModel() const noexcept {
    return m_nodeTreeModel;
}

QTreeView* MainWindow::sidebarTreeView() const noexcept {
    return m_sidebarTreeView;
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
}

} // namespace ste
