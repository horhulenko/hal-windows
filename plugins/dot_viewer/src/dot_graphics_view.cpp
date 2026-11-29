#include "dot_viewer/dot_graphics_view.h"
#include "gui/gui_globals.h"
#include "gui/settings/settings_items/settings_item_checkbox.h"
#include <qmath.h>
#include <QScrollBar>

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
        qreal scaleFactor = qPow(2.0, event->angleDelta().y() / 240.0); //How fast we zoom
        scaleWithinLimits(scaleFactor);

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
