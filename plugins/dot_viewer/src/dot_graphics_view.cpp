#include "dot_viewer/dot_graphics_view.h"
#include "gui/gui_globals.h"
#include "gui/settings/settings_items/settings_item_checkbox.h"
#include <qmath.h>
#include <QScrollBar>
#include "QGVCore/QGVScene.h"

namespace hal {
    DotGraphicsView::DotGraphicsView(QWidget* parent)
        : QGraphicsView(parent), mPanning(false), mPanModifier(Qt::KeyboardModifier::ShiftModifier)
    {
        setMouseTracking(true);

        // smooth lines and text; without these hints the graph is drawn with hard pixel edges
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        // emphasis changes the look of the whole graph at once
        setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
        // zoom towards the mouse pointer
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setResizeAnchor(QGraphicsView::AnchorViewCenter);
        setFrameShape(QFrame::NoFrame);
        // the canvas is moved by dragging it; scroll bars over a canvas that is many times larger than the graph would
        // only be two tiny handles
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }

    void DotGraphicsView::fitGraph()
    {
        if (!scene() || scene()->items().isEmpty())
            return;

        const QRectF graph = scene()->itemsBoundingRect().adjusted(-24, -24, 24, 24);
        fitInView(graph, Qt::KeepAspectRatio);

        // a graph of a few nodes stays at its natural size instead of filling the panel
        const qreal factor = transform().mapRect(QRectF(0, 0, 1, 1)).width();
        if (factor > 1.25)
        {
            resetTransform();
            scale(1.25, 1.25);
            centerOn(graph.center());
        }
    }

    void DotGraphicsView::wheelEvent(QWheelEvent* event)
    {
        // whoever scrolls the graph works with it: the zoom keys go to the view from now on
        if (!hasFocus())
            setFocus(Qt::MouseFocusReason);

        qreal scaleFactor = qPow(2.0, event->angleDelta().y() / 240.0); //How fast we zoom
        scaleWithinLimits(scaleFactor);
        event->accept();
    }

    void DotGraphicsView::setZoomKeys(const QKeySequence& zoomIn, const QKeySequence& zoomOut)
    {
        mZoomInKeys  = zoomIn;
        mZoomOutKeys = zoomOut;
    }

    int DotGraphicsView::zoomCommand(const QKeyEvent* event) const
    {
        const QKeySequence pressed(event->keyCombination());
        if (!mZoomInKeys.isEmpty() && pressed == mZoomInKeys)
            return 1;
        if (!mZoomOutKeys.isEmpty() && pressed == mZoomOutKeys)
            return -1;

        // R renames what the node under the mouse (or the selected node) stands for
        if (event->key() == Qt::Key_R && event->modifiers() == Qt::NoModifier)
        {
            const QGVScene* graph = qobject_cast<QGVScene*>(scene());
            return (graph && graph->targetNode()) ? 3 : 0;
        }

        // the usual keys work as well, whatever is configured: Ctrl with plus (also the key it shares with "="), minus, 0
        if (event->modifiers() & Qt::ControlModifier)
        {
            switch (event->key())
            {
                case Qt::Key_Plus:
                case Qt::Key_Equal:
                    return 1;
                case Qt::Key_Minus:
                case Qt::Key_Underscore:
                    return -1;
                case Qt::Key_0:
                    return 2;
                default:
                    break;
            }
        }
        return 0;
    }

    bool DotGraphicsView::event(QEvent* event)
    {
        // claiming the key here keeps Qt from treating it as a window-wide shortcut, it arrives in keyPressEvent instead
        if (event->type() == QEvent::ShortcutOverride && zoomCommand(static_cast<QKeyEvent*>(event)) != 0)
        {
            event->accept();
            return true;
        }
        return QGraphicsView::event(event);
    }

    void DotGraphicsView::keyPressEvent(QKeyEvent* event)
    {
        switch (zoomCommand(event))
        {
            case 1:
                handleZoomInShortcut();
                break;
            case -1:
                handleZoomOutShortcut();
                break;
            case 2:
                fitGraph();
                break;
            case 3:
                if (QGVScene* graph = qobject_cast<QGVScene*>(scene()))
                    graph->requestRename();
                break;
            default:
                QGraphicsView::keyPressEvent(event);
                return;
        }
        event->accept();
    }

    void DotGraphicsView::handleZoomInShortcut()
    {
        scaleWithinLimits(1.2);
    }

    void DotGraphicsView::handleZoomOutShortcut()
    {
        scaleWithinLimits(0.8);
    }

    void DotGraphicsView::scaleWithinLimits(qreal scaleFactor)
    {
        qreal factor = transform().scale(scaleFactor, scaleFactor).mapRect(QRectF(0, 0, 1, 1)).width();
        if(0.1 < factor && factor < 100) scale(scaleFactor, scaleFactor);
    }

    void DotGraphicsView::mousePressEvent(QMouseEvent* event)
    {
        const bool modifierPan = (event->modifiers() == mPanModifier && event->button() == Qt::LeftButton);
        const bool middlePan   = (event->button() == Qt::MiddleButton && gGraphContextManager->sSettingPanOnMiddleButton->value().toBool());
        // dragging the empty canvas moves the graph as well
        const bool canvasPan   = (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier && !itemAt(event->pos()));

        if (modifierPan || middlePan || canvasPan)
        {
            mPanning      = true;
            mMovePosition = event->pos();
            setCursor(Qt::ClosedHandCursor);
            if (canvasPan && scene())
                scene()->clearSelection();
            return;
        }
        QGraphicsView::mousePressEvent(event);
    }

    void DotGraphicsView::mouseMoveEvent(QMouseEvent* event)
    {
        if (!scene())
            return;

        if (mPanning)
        {
            QScrollBar* hBar  = horizontalScrollBar();
            QScrollBar* vBar  = verticalScrollBar();
            QPoint delta_move = event->pos() - mMovePosition;
            mMovePosition   = event->pos();
            if (hBar) hBar->setValue(hBar->value() + (isRightToLeft() ? delta_move.x() : -delta_move.x()));
            if (vBar) vBar->setValue(vBar->value() - delta_move.y());
        }
        else
            QGraphicsView::mouseMoveEvent(event);
    }

    void DotGraphicsView::mouseReleaseEvent(QMouseEvent* event)
    {
        if (mPanning)
        {
            mPanning = false;
            unsetCursor();
            return;
        }
        QGraphicsView::mouseReleaseEvent(event);
    }

    void DotGraphicsView::mouseDoubleClickEvent(QMouseEvent* event)
    {
        // a double click on the empty canvas shows the whole graph again
        if (event->button() == Qt::LeftButton && !itemAt(event->pos()))
        {
            fitGraph();
            return;
        }
        QGraphicsView::mouseDoubleClickEvent(event);
    }
}
