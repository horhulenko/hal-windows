#include "dot_viewer/dot_viewer.h"

#include "gui/gui_utils/graphics.h"
#include "gui/toolbar/toolbar.h"
#include <QGraphicsView>
#include <QVBoxLayout>
#include <QInputDialog>
#include <QString>
#include <QAction>
#include <QFileDialog>
#include "QGVCore/QGVScene.h"
#include "QGVCore/QGVEdge.h"
#include "dot_viewer/dot_graphics_view.h"
#include <QShortcut>
#include "gui/graph_tab_widget/graph_tab_widget.h"
#include "gui/settings/settings_items/settings_item_keybind.h"
#include "gui/main_window/main_window.h"
#include "gui/settings/settings_items/settings_item_dropdown.h"
#include <QMessageBox>
#include <QDir>
#include <QFileInfoList>
#include <QHash>
#include "hal_core/netlist/project_manager.h"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSvgGenerator>
#include <QTimer>
#include "gui/style/theme.h"
#include "hal_core/plugin_system/plugin_manager.h"

namespace hal
{
        DotViewer::DotViewer(const QString& pluginName, QObject *parent)
            : ExternalContentWidget(pluginName, "DotViewer")
        {
            mOpenInputfileAction = new QAction(this);
            mOpenInputfileAction->setToolTip("Open a DOT file of the project");
            connect(mOpenInputfileAction, &QAction::triggered, this, &DotViewer::handleOpenInputFileDialog);

            mToggleGridAction = new QAction(this);
            mToggleGridAction->setToolTip("Toggle grid");
            connect(mToggleGridAction, &QAction::triggered, this, &DotViewer::handleToggleGrid);

            mColorSelectAction = new Action(this);
            mColorSelectAction->setToolTip("Select color style");
            connect(mColorSelectAction, &QAction::triggered, this, &DotViewer::handleColorSelect);

            mFitAction = new QAction(this);
            mFitAction->setToolTip("Show the whole graph (double click on the canvas)");

            mExportAction = new QAction(this);
            mExportAction->setToolTip("Export the graph as SVG or PNG");
            connect(mExportAction, &QAction::triggered, this, &DotViewer::handleExport);

            connect(MainWindow::sSettingStyle, &SettingsItemDropdown::intChanged, this, &DotViewer::handleStyleChanged);

            mDotGraphicsView = new DotGraphicsView(this);

            // The zoom keys of the netlist graph view zoom this view as well while it has the focus. The view handles
            // them itself, as shortcuts of the window they would clash with those of the graph view.
            auto updateZoomKeys = [this]() {
                mDotGraphicsView->setZoomKeys(QKeySequence(GraphTabWidget::sSettingZoomIn->value().toString()), QKeySequence(GraphTabWidget::sSettingZoomOut->value().toString()));
            };
            updateZoomKeys();
            connect(GraphTabWidget::sSettingZoomIn, &SettingsItemKeybind::keySequenceChanged, this, updateZoomKeys);
            connect(GraphTabWidget::sSettingZoomOut, &SettingsItemKeybind::keySequenceChanged, this, updateZoomKeys);

            connect(mFitAction, &QAction::triggered, mDotGraphicsView, &DotGraphicsView::fitGraph);

            mDotScene = new QGVScene(this);
            mDotGraphicsView->setScene(mDotScene);
            mContentLayout->addWidget(mDotGraphicsView);
            handleStyleChanged(MainWindow::sSettingStyle->value().toInt());
        }

        void DotViewer::applyTheme()
        {
            // the viewer draws with the tokens of the HAL theme, so it matches the rest of the user interface
            auto alpha = [](QColor color, int a) {
                color.setAlpha(a);
                return color;
            };
            for (QGVStyle::StyleType type : {QGVStyle::Dark, QGVStyle::Light})
            {
                const style::Theme& theme = style::Theme::forMode(type == QGVStyle::Dark ? style::Theme::Mode::Dark : style::Theme::Mode::Light);
                QGVStyle::Palette pal;
                pal.background       = theme.color("surface-canvas");
                pal.grid             = alpha(theme.color("text"), type == QGVStyle::Dark ? 24 : 34);
                pal.nodeFill         = theme.color("surface-overlay");
                pal.nodeFillHover    = theme.color("border");
                pal.nodeFillSelected = theme.color("selection");
                pal.nodeBorder       = theme.color("border-strong");
                pal.nodeBorderActive = theme.color("accent");
                pal.text             = theme.color("text");
                pal.edge             = alpha(theme.color("text-muted"), type == QGVStyle::Dark ? 95 : 120);
                pal.edgeOutgoing     = theme.color("accent");
                pal.edgeIncoming     = theme.color("success");
                pal.fontFamily       = "Segoe UI";
                QGVStyle::instance()->setPalette(type, pal);
            }

            const QString iconStyle = "all->" + style::Theme::current().value("icon");
            mOpenInputfileAction->setIcon(gui_utility::getStyledSvgIcon(iconStyle, ":/icons/folder"));
            mToggleGridAction->setIcon(gui_utility::getStyledSvgIcon(iconStyle, ":/icons/toggle-grid"));
            mColorSelectAction->setIcon(gui_utility::getStyledSvgIcon(iconStyle, ":/icons/color_select"));
            mFitAction->setIcon(gui_utility::getStyledSvgIcon(iconStyle, ":/icons/fit-view"));
            mExportAction->setIcon(gui_utility::getStyledSvgIcon(iconStyle, ":/icons/save-as"));
        }

        void DotViewer::setupToolbar(Toolbar* toolbar)
        {
            toolbar->addAction(mOpenInputfileAction);
            toolbar->addAction(mFitAction);
            toolbar->addAction(mExportAction);
            toolbar->addAction(mToggleGridAction);
            toolbar->addAction(mColorSelectAction);
        }

        DotViewer::~DotViewer()
        {;}

        DotViewer* DotViewer::getDotviewerInstance()
        {
            QMap<QString,ExternalContentWidget*> owMap = ExternalContent::instance()->openWidgets;
            auto jt = owMap.find("dot_viewer");
            if (jt == owMap.end()) return nullptr;
            return dynamic_cast<DotViewer*>(jt.value());
        }

        DotViewer* DotViewer::acquireInstance()
        {
            if (DotViewer* dv = getDotviewerInstance())
                return dv;

            // loading the plugin creates its panel if a netlist is open
            if (!plugin_manager::load("dot_viewer"))
                return nullptr;
            return getDotviewerInstance();
        }

        void DotViewer::handleStyleChanged(int istyle)
        {
            applyTheme();
            switch (istyle)
            {
                case MainWindow::StyleSheetOption::Dark:
                    QGVStyle::instance()->changeHalStyle(QGVStyle::Dark);
                    break;
                case MainWindow::StyleSheetOption::Light:
                    QGVStyle::instance()->changeHalStyle(QGVStyle::Light);
                    break;
                default:
                    return;
            }
            mDotScene->update();
        }

        void DotViewer::handleToggleGrid()
        {
            mDotScene->toggleDrawGrid();
        }

        QString DotViewer::dotFileDirectory() const
        {
            const std::string project = ProjectManager::instance()->get_project_directory().string();
            if (!project.empty() && QDir(QString::fromStdString(project)).exists())
                return QDir(QString::fromStdString(project)).absolutePath();
            if (!mFilename.isEmpty())
                return QFileInfo(mFilename).absolutePath();
            return QDir::currentPath();
        }

        void DotViewer::handleOpenInputFileDialog()
        {
            // The DOT files of the project folder are offered directly: a graph that a script wrote earlier can be
            // shown again without running the script once more.
            const QDir directory(dotFileDirectory());
            const QFileInfoList files = directory.entryInfoList({"*.dot", "*.gv"}, QDir::Files, QDir::Time);

            QMenu menu;
            QHash<QAction*, QString> pathOfAction;
            for (const QFileInfo& file : files)
            {
                QAction* action = menu.addAction(file.fileName());
                action->setToolTip(file.absoluteFilePath());
                if (QFileInfo(mFilename) == file)
                {
                    action->setCheckable(true);
                    action->setChecked(true);
                }
                pathOfAction[action] = file.absoluteFilePath();
            }
            if (files.isEmpty())
            {
                QAction* none = menu.addAction("No DOT files in the project folder");
                none->setEnabled(false);
            }
            menu.addSeparator();
            QAction* reload = menu.addAction("Reload");
            reload->setEnabled(!mFilename.isEmpty());
            QAction* browse = menu.addAction("Browse...");

            QAction* chosen = menu.exec(QCursor::pos());
            if (!chosen)
                return;
            if (chosen == browse)
            {
                const QString filename = QFileDialog::getOpenFileName(this, "Open DOT file", directory.absolutePath(), "DOT files (*.dot *.gv);;All files (*)");
                if (!filename.isEmpty())
                    loadDotFile(filename);
            }
            else if (chosen == reload)
                loadDotFile(mFilename, mCreatorPlugin);
            else if (pathOfAction.contains(chosen))
                loadDotFile(pathOfAction.value(chosen));
        }

        void DotViewer::handleOpenInputFileByName(const QString& fileName, const QString &creator)
        {
            loadDotFile(fileName,creator);
        }

        bool DotViewer::loadDotFile(const QString& fileName, const QString &creator)
        {
            if (dynamic_cast<PythonThread*>(QThread::currentThread()))
            {
                // call from differnt thread, we cannot create GUI objects directly
                DotViewerCallFromThread* dvcft = new DotViewerCallFromThread;
                bool retval = dvcft->openInputFileByName(this, fileName, creator);
                delete dvcft;
                return retval;
            }

            mCreatorPlugin = creator;

            const char* halComment = "\"created by HAL plugin ";

            QObject* toDispose = mDotScene;
            mDotScene = new QGVScene(this);
            mDotGraphicsView->setScene(mDotScene);
            toDispose->deleteLater();

            if (fileName.isEmpty()) {
                log_warning("dot_viewer", "Cannot load dot file, no file name provided");
                return false;
            }
            QFile ff(fileName);
            if (!ff.open(QIODevice::ReadOnly)) {
                log_warning("dot_viewer", "An error occurred loading dot file '{}'", fileName.toStdString());
                return false;
            }

            mFilename = fileName;
            QByteArray dotfileContent = ff.readAll();

            // Determine plugin name to construct correct interaction class

            // 1.Try : plugin name from parameter in function call
            QGVInteraction* interact = (mCreatorPlugin.isEmpty() || mCreatorPlugin.toLower() == "(none)")
                ? nullptr
                : QGVInteraction::construct(mCreatorPlugin,mDotScene);

            // 2.Try : plugin name from comment in .dot file
            if (!interact && mCreatorPlugin.toLower() != "(none)")
            {
                int pos0;
                if ((pos0 = dotfileContent.indexOf(halComment)) >= 0)
                {
                    pos0 += strlen(halComment);
                    int pos1 = dotfileContent.indexOf('"', pos0);
                    Q_ASSERT(pos1 > pos0);
                    mCreatorPlugin = dotfileContent.mid(pos0, pos1-pos0);
                }

                interact = QGVInteraction::construct(mCreatorPlugin,mDotScene);

                // 3.Try : plugin name selected by user
                if (!interact)
                {
                    QStringList choices = QGVInteraction::getPlugins();
                    choices.prepend("(none)");
                    mCreatorPlugin = QInputDialog::getItem(this, "Creator of File",
                                                "Select plugin which created the .dot file to enable\n"
                                                "interactions between HAL GUI and Graphviz viewer.",
                                                choices, 0, false);
                    interact = QGVInteraction::construct(mCreatorPlugin,mDotScene);
                    if (!interact) mCreatorPlugin.clear();
                }
            }

            // interact might be nullptr but that is OK (no interactions in this case)
            mDotScene->loadLayout(dotfileContent, interact);
            if (interact)
                interact->graphLoaded();

            // show the whole graph once the panel has its size
            QTimer::singleShot(0, mDotGraphicsView, &DotGraphicsView::fitGraph);

            // show the panel, a graph that was loaded into a closed tab looks like nothing happened
            open();
            return true;
        }

        void DotViewer::handleExport()
        {
            QMenu menu;
            QAction* svg = menu.addAction("Export as SVG...");
            QAction* png = menu.addAction("Export as PNG...");
            const bool hasGraph = !mDotScene->items().isEmpty();
            svg->setEnabled(hasGraph);
            png->setEnabled(hasGraph);
            QAction* chosen = menu.exec(QCursor::pos());
            if (chosen == svg)
                exportSvg();
            else if (chosen == png)
                exportPng();
        }

        void DotViewer::exportSvg()
        {
            const QString suggestion = mFilename.isEmpty() ? QString("graph.svg") : QFileInfo(mFilename).absolutePath() + "/" + QFileInfo(mFilename).completeBaseName() + ".svg";
            QString fileName         = QFileDialog::getSaveFileName(this, "Export graph as SVG", suggestion, "Scalable vector graphics (*.svg)");
            if (fileName.isEmpty())
                return;
            if (!fileName.endsWith(".svg", Qt::CaseInsensitive))
                fileName += ".svg";

            const QRectF graph = mDotScene->graphRect();
            QSvgGenerator generator;
            generator.setFileName(fileName);
            generator.setSize(graph.size().toSize());
            generator.setViewBox(QRectF(QPointF(0, 0), graph.size()));
            generator.setTitle(QFileInfo(mFilename).completeBaseName());
            generator.setDescription("Graph exported from the HAL dot viewer");

            QPainter painter;
            if (!painter.begin(&generator))
            {
                log_warning("dot_viewer", "Cannot write SVG file '{}'", fileName.toStdString());
                QMessageBox::warning(this, "Export failed", "The file could not be written:\n" + fileName);
                return;
            }
            mDotScene->paintGraph(&painter, QRectF(QPointF(0, 0), graph.size()));
            painter.end();
            log_info("dot_viewer", "Graph exported to '{}'", fileName.toStdString());
        }

        void DotViewer::exportPng()
        {
            const QRectF graph  = mDotScene->graphRect();
            const qreal aspect  = graph.height() > 0 ? graph.width() / graph.height() : 1.0;
            const int maxSide   = 16384;    // more is not a picture anymore, and Qt refuses very large images
            const int natWidth  = qMax(1, qRound(graph.width()));
            const int natHeight = qMax(1, qRound(graph.height()));

            // ---- the dialog: final resolution and where the picture goes
            QDialog dialog(this);
            dialog.setWindowTitle("Export graph as PNG");
            dialog.setModal(true);

            auto* width  = new QSpinBox(&dialog);
            auto* height = new QSpinBox(&dialog);
            for (QSpinBox* box : {width, height})
            {
                box->setRange(16, maxSide);
                box->setSuffix(" px");
                box->setAccelerated(true);
                box->setMinimumWidth(120);
            }
            // twice the size on screen is sharp on every display and in print, unless the graph is huge already
            const qreal initialScale = qMin<qreal>(2.0, qMin(maxSide / qreal(natWidth), maxSide / qreal(natHeight)));
            width->setValue(qRound(natWidth * initialScale));
            height->setValue(qRound(natHeight * initialScale));

            auto* info = new QLabel(&dialog);
            auto updateInfo = [&]() {
                info->setText(QString("Size of the graph on screen: %1 x %2 px. Scale of the picture: %3 %")
                                  .arg(natWidth)
                                  .arg(natHeight)
                                  .arg(qRound(100.0 * width->value() / natWidth)));
            };
            updateInfo();

            // the sides keep the proportion of the graph: changing one sets the other
            connect(width, QOverload<int>::of(&QSpinBox::valueChanged), &dialog, [&](int value) {
                QSignalBlocker blocker(height);
                height->setValue(qBound(16, qRound(value / aspect), maxSide));
                updateInfo();
            });
            connect(height, QOverload<int>::of(&QSpinBox::valueChanged), &dialog, [&](int value) {
                QSignalBlocker blocker(width);
                width->setValue(qBound(16, qRound(value * aspect), maxSide));
                updateInfo();
            });

            auto* toFile      = new QRadioButton("Save to a file", &dialog);
            auto* toClipboard = new QRadioButton("Copy to the clipboard", &dialog);
            toFile->setChecked(true);

            auto* form = new QFormLayout;
            form->setHorizontalSpacing(16);
            form->setVerticalSpacing(10);
            form->addRow("Width", width);
            form->addRow("Height", height);

            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            buttons->button(QDialogButtonBox::Ok)->setText("Export");
            buttons->button(QDialogButtonBox::Ok)->setProperty("primary", true);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

            auto* layout = new QVBoxLayout(&dialog);
            layout->setContentsMargins(24, 20, 24, 20);
            layout->setSpacing(12);
            layout->addLayout(form);
            layout->addWidget(info);
            layout->addSpacing(4);
            layout->addWidget(toFile);
            layout->addWidget(toClipboard);
            layout->addSpacing(8);
            layout->addWidget(buttons);

            if (dialog.exec() != QDialog::Accepted)
                return;

            // ---- render
            const QSize size(width->value(), height->value());
            QImage image(size, QImage::Format_ARGB32_Premultiplied);
            if (image.isNull())
            {
                QMessageBox::warning(this, "Export failed", QString("A picture of %1 x %2 px does not fit into memory.").arg(size.width()).arg(size.height()));
                return;
            }
            image.fill(Qt::transparent);
            {
                QPainter painter(&image);
                mDotScene->paintGraph(&painter, QRectF(QPointF(0, 0), size));
            }

            if (toClipboard->isChecked())
            {
                QApplication::clipboard()->setImage(image);
                log_info("dot_viewer", "Graph copied to the clipboard as a picture of {} x {} px", size.width(), size.height());
                return;
            }

            const QString suggestion = mFilename.isEmpty() ? QString("graph.png") : QFileInfo(mFilename).absolutePath() + "/" + QFileInfo(mFilename).completeBaseName() + ".png";
            QString fileName         = QFileDialog::getSaveFileName(this, "Export graph as PNG", suggestion, "PNG pictures (*.png)");
            if (fileName.isEmpty())
                return;
            if (!fileName.endsWith(".png", Qt::CaseInsensitive))
                fileName += ".png";
            if (!image.save(fileName, "PNG"))
            {
                log_warning("dot_viewer", "Cannot write PNG file '{}'", fileName.toStdString());
                QMessageBox::warning(this, "Export failed", "The file could not be written:\n" + fileName);
                return;
            }
            log_info("dot_viewer", "Graph exported to '{}'", fileName.toStdString());
        }

        void DotViewer::handleColorSelect()
        {
            QMenu menu;
            const char* target[] = {"node", "edge", nullptr };
            for (int i=0; target[i]; i++)
            {
                QAction* act = menu.addAction(QString("HAL color style overwrites %1 attribute").arg(target[i]));
                act->setCheckable(true);
                act->setChecked(QGVStyle::instance()->getStyle((QGVStyle::StyleTarget)i) != QGVStyle::Graphviz);
                connect (act, &QAction::triggered, this, [target,i,this](bool checked){
                    if (checked)
                        QGVStyle::instance()->setStyle((QGVStyle::StyleTarget)i, (QGVStyle::StyleType) MainWindow::sSettingStyle->value().toInt());
                    else
                        QGVStyle::instance()->setStyle((QGVStyle::StyleTarget)i, QGVStyle::Graphviz);
                    this->mDotScene->update();
                });
            }
            menu.exec(QCursor::pos());
        }

        void DotViewer::disableInteractions()
        {
            for (QObject* obj : mDotScene->children())
            {
                QGVInteraction* interact = dynamic_cast<QGVInteraction*>(obj);
                if (interact) interact->disableHandler();
            }
        }

        bool DotViewerCallFromThread::openInputFileByName(DotViewer* callee, QString filename, QString plugin)
        {
            if (!callee) return false;
            connect(this, &DotViewerCallFromThread::callOpenInputFileByName, callee, &DotViewer::handleOpenInputFileByName, Qt::BlockingQueuedConnection);
            Q_EMIT callOpenInputFileByName(filename, plugin);
            disconnect(this, &DotViewerCallFromThread::callOpenInputFileByName, callee, &DotViewer::handleOpenInputFileByName);
            return (callee->filename() == filename); // callee will not store filename upon load error
        }
}  // namespace hal
