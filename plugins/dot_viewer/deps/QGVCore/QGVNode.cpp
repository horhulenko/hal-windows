/***************************************************************
QGVCore
Copyright (c) 2014, Bergont Nicolas, All rights reserved.

This library is free software; you can redistribute it and/or
modify it under the terms of the GNU Lesser General Public
License as published by the Free Software Foundation; either
version 3.0 of the License, or (at your option) any later version.

This library is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
Lesser General Public License for more details.

You should have received a copy of the GNU Lesser General Public
License along with this library.
***************************************************************/
#include <QGVNode.h>
#include <QGVCore.h>
#include <QGVScene.h>
#include <QGVGraphPrivate.h>
#include <QGVNodePrivate.h>
#include <QDebug>
#include <QPainter>

QGVNode::QGVNode(QGVNodePrivate *node, QGVScene *scene): mBoxShape(true), _scene(scene), _node(node), mHover(false)
{
    setAcceptHoverEvents(true);
    setFlag(QGraphicsItem::ItemIsSelectable, true);
}

QGVNode::~QGVNode()
{
    _scene->removeItem(this);
    delete _node;
}

QString QGVNode::label() const
{
    QString retval = getAttribute("label");
    if (!retval.isEmpty() && retval != "\\N") return retval;
    retval = getAttribute("xlabel");
    if (!retval.isEmpty() && retval != "\\N") return retval;
    const char* name  = agnameof(_node->node());
    if (name) return QString(name);
    return QString();
}

QString QGVNode::displayLabel() const
{
    /* The DOT format encodes line breaks within a label as the escape sequences \n, \l and \r, which are kept
     * verbatim in the attribute and would be drawn as literal characters. */
    QString retval = label();
    retval.replace("\\n", "\n");
    retval.replace("\\l", "\n");
    retval.replace("\\r", "\n");
    return retval;
}

void QGVNode::setLabel(const QString &label)
{
    setAttribute("label", label);
}

QRectF QGVNode::boundingRect() const
{
    // room for the outline, which is wider when the node is hovered or selected
    return _path.boundingRect().adjusted(-2, -2, 2, 2);
}

QVariant QGVNode::itemChange(GraphicsItemChange change, const QVariant& value)
{
    // the selection changes the emphasis of the edges and neighbors as well, which the scene repaints
    if (change == ItemSelectedHasChanged && _scene)
        _scene->update();
    return QGraphicsItem::itemChange(change, value);
}

void QGVNode::hoverEnterEvent(QGraphicsSceneHoverEvent* event)
{
    Q_UNUSED(event);
    mHover = true;
    _scene->hoverEnterEdges(this);
    update();
}

void QGVNode::hoverLeaveEvent(QGraphicsSceneHoverEvent* event)
{
    Q_UNUSED(event);
    mHover = false;
    _scene->hoverLeaveEdges();
    update();
}

void QGVNode::paint(QPainter * painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    const QGVStyle* style        = QGVStyle::instance();
    const QGVStyle::Palette& pal = style->palette();
    const bool halColors         = style->getStyle(QGVStyle::NodeStyle) != QGVStyle::Graphviz;
    const bool active            = mHover || isSelected();

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    // nodes that have nothing to do with the emphasized one step back
    if (!_scene->isEmphasized(this))
        painter->setOpacity(0.3);

    QColor fill;
    QColor outline;
    QColor textColor;
    if (halColors)
    {
        fill      = isSelected() ? pal.nodeFillSelected : (mHover ? pal.nodeFillHover : pal.nodeFill);
        outline   = active ? pal.nodeBorderActive : pal.nodeBorder;
        textColor = pal.text;
    }
    else
    {
        // colors of the DOT file
        fill      = style->nodeBrush(isSelected(), mHover, _brush).color();
        outline   = _pen.color();
        textColor = QGVCore::toColor(getAttribute("labelfontcolor"));
        if (!textColor.isValid())
            textColor = Qt::black;
    }

    QPen pen(outline);
    pen.setWidthF(active ? 1.75 : 1.0);
    painter->setPen(pen);
    painter->setBrush(fill);

    const QRectF box = _path.boundingRect();
    if (mBoxShape)
    {
        const qreal radius = qMin<qreal>(6.0, box.height() / 2);
        painter->drawRoundedRect(box, radius, radius);
    }
    else
        painter->drawPath(_path);

    painter->setPen(textColor);
    painter->setFont(_font);

    const QRectF rect = box.adjusted(6, 2, -6, -2);
    // every label is drawn in the same size; one that does not fit is shortened instead of being scaled down
    const QFontMetricsF fm(_font);
    QStringList lines = displayLabel().split('\n');
    for (QString& line : lines)
        line = fm.elidedText(line, Qt::ElideRight, rect.width());
    const QString text = lines.join('\n');

    if(_icon.isNull())
    {
        painter->drawText(rect, Qt::AlignCenter, text);
    }
    else
    {
        painter->drawText(rect.adjusted(0,0,0, -rect.height()*2/3), Qt::AlignCenter, text);

        const QRectF img_rect = rect.adjusted(0, rect.height()/3,0, 0);
        QImage img = _icon.scaled(img_rect.size().toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter->drawImage(img_rect.topLeft() + QPointF((img_rect.width() - img.rect().width())/2, 0), img);
    }
    painter->restore();
}

void QGVNode::setAttribute(const QString &name, const QString &value)
{
    char empty[] = "";
    agsafeset(_node->node(), name.toLocal8Bit().data(), value.toLocal8Bit().data(), empty);
}

QString QGVNode::getAttribute(const QString &name) const
{
    char* value = agget(_node->node(), name.toLocal8Bit().data());
    if(value)
        return value;
    return QString();
}

void QGVNode::setIcon(const QImage &icon)
{
    _icon = icon;
}

QString QGVNode::getShape() const
{
    return QString(ND_shape(_node->node())->name);
}

void QGVNode::updateLayout()
{
    prepareGeometryChange();
    qreal width = ND_width(_node->node())*DotDefaultDPI;
    qreal height = ND_height(_node->node())*DotDefaultDPI;

    //Node Position (center)
    qreal gheight = QGVCore::graphHeight(_scene->_graph->graph());
    setPos(QGVCore::centerToOrigin(QGVCore::toPoint(ND_coord(_node->node()), gheight), width, height));

    //Node on top
    setZValue(1);

    //Node path
    _path = QGVCore::toPath(getShape(), (polygon_t*)ND_shape_info(_node->node()), width, height);
    _pen.setWidth(1);

    // boxes get rounded corners, every other shape is drawn as Graphviz describes it
    const QString shape = getShape();
    mBoxShape = (shape == "box" || shape == "rect" || shape == "rectangle" || shape == "square");

    // the label is painted in the size Graphviz used to compute the box (points equal scene units)
    bool sizeOk = false;
    qreal fontSize = getAttribute("fontsize").toDouble(&sizeOk);
    if (!sizeOk || fontSize <= 0)
        fontSize = 11;
    _font = QFont(QGVStyle::instance()->palette().fontFamily);
    _font.setPixelSize(qRound(fontSize));
    _font.setWeight(QFont::Medium);

    _brush.setStyle(QGVCore::toBrushStyle(getAttribute("style")));
    _brush.setColor(QGVCore::toColor(getAttribute("fillcolor")));
    _pen.setColor(QGVCore::toColor(getAttribute("color")));

    setToolTip(getAttribute("tooltip"));
}
