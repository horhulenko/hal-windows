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
#include "QGVEdge.h"
#include <QGVCore.h>
#include <QGVScene.h>
#include <QGVNode.h>
#include <QGVGraphPrivate.h>
#include <QGVEdgePrivate.h>
#include <QDebug>
#include <QPainter>

QGVEdge::QGVEdge(QGVEdgePrivate *edge, QGVScene *scene) :  _scene(scene), _edge(edge), _head_node(nullptr), _tail_node(nullptr), mHover(false)
{
    setFlag(QGraphicsItem::ItemIsSelectable, true);
}

QGVEdge::~QGVEdge()
{
    _scene->removeItem(this);
		delete _edge;
}

QString QGVEdge::label() const
{
    return getAttribute("label");
}

QRectF QGVEdge::boundingRect() const
{
    return _path.boundingRect() | _head_arrow.boundingRect() | _tail_arrow.boundingRect() | _label_rect;
}

void QGVEdge::setEndpoints(const QHash<void *, QGVNode *> &nodeHash, QMultiMap<QGVNode *, QGVEdge *>& attachedEdges)
{
    auto agHead = _edge->endpoint(true);
    if (agHead) _head_node = nodeHash.value(agHead, nullptr);
    attachedEdges.insert(_head_node, this);
    auto agTail = _edge->endpoint(false);
    if (agTail) _tail_node = nodeHash.value(agTail, nullptr);
    attachedEdges.insert(_tail_node, this);
}

QGVNode* QGVEdge::headNode() const
{
    return _head_node;
}
QGVNode* QGVEdge::tailNode() const
{
    return _tail_node;
}

QPainterPath QGVEdge::shape() const
{
    QPainterPathStroker ps;
    ps.setCapStyle(_pen.capStyle());
    ps.setWidth(_pen.widthF() + 10);
    ps.setJoinStyle(_pen.joinStyle());
    ps.setMiterLimit(_pen.miterLimit());
    return ps.createStroke(_path);
}

void QGVEdge::setLabel(const QString &label)
{
    setAttribute("label", label);
}

void QGVEdge::setHightlight(const QString& hilight)
{
    _highlight_text = hilight;
    update();
}

void QGVEdge::setHover(bool hover)
{
    mHover = hover;
    update();
}

void QGVEdge::paintText(QPainter* painter)
{
    int pos = _highlight_text.isEmpty() ? -1 : _label.indexOf(_highlight_text);

    if (pos < 0)
    {
        // Not much to do, pen already set in paint() method
        painter->drawText(_label_rect, Qt::AlignLeft, _label);
        return;
    }

    int lastPos = 0;
    int count = 0;
    QFontMetrics fm(painter->font());
    qreal x = _label_rect.x();

    for (;;)
    {
        QPen tpen(_pen);

        QString part;
        if (count % 2 > 0)
        {
            // highlight
            tpen.setColor(QGVStyle::instance()->penColor(true,mHover,_pen.color()));
            lastPos = pos + _highlight_text.size();
            part = _label.mid(pos, lastPos-pos);
            pos = _label.indexOf(_highlight_text, lastPos);
        }
        else
        {
            // normal
            tpen.setColor(QGVStyle::instance()->penColor(false,mHover,_pen.color()));
            int len = pos < 0 ? _label.size() - lastPos : pos - lastPos;
            if (len > 0) part = _label.mid(lastPos,len);
        }
        if (!part.isEmpty())
        {
            painter->setPen(tpen);
            painter->drawText(x,_label_rect.top(), part);
            x += fm.horizontalAdvance(part);
        }
        if (pos < 0 && count%2 == 0) break;
        ++count;
    }
}

void QGVEdge::paint(QPainter * painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    const QGVStyle* style        = QGVStyle::instance();
    const QGVStyle::Palette& pal = style->palette();
    const bool halColors         = style->getStyle(QGVStyle::EdgeStyle) != QGVStyle::Graphviz;

    // an edge is emphasized when it is selected or when one of its nodes is under the mouse or selected
    const QGVNode* focus  = _scene->focusNode();
    const bool tailActive = _tail_node && (_tail_node == focus || _tail_node->isSelected());
    const bool headActive = _head_node && (_head_node == focus || _head_node->isSelected());
    const bool emphasized = isSelected() || tailActive || headActive;

    QColor color;
    if (halColors)
    {
        if (isSelected())
            color = pal.nodeBorderActive;
        else if (tailActive)
            color = pal.edgeOutgoing;    // leaves the emphasized node
        else if (headActive)
            color = pal.edgeIncoming;    // enters the emphasized node
        else
            color = pal.edge;
    }
    else
        color = style->penColor(isSelected(), emphasized, _pen.color());

    // the rest of the graph steps back while something is emphasized
    if (!emphasized && _scene->hasEmphasis())
        color.setAlphaF(color.alphaF() * 0.3);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    // cosmetic: the line keeps its width on screen at every zoom level (not in an exported picture, where it scales)
    const bool cosmetic = _scene->cosmeticEdges();
    QPen tpen(_pen);
    tpen.setColor(color);
    tpen.setCosmetic(cosmetic);
    tpen.setWidthF(emphasized ? 1.8 : 1.0);
    tpen.setCapStyle(Qt::RoundCap);
    tpen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(tpen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(_path);

    QPen arrowPen(color);
    arrowPen.setCosmetic(cosmetic);
    arrowPen.setWidthF(1.0);
    arrowPen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(arrowPen);
    painter->setBrush(QBrush(color, Qt::SolidPattern));
    painter->drawPolygon(_head_arrow);
    painter->drawPolygon(_tail_arrow);

    if (!_label.isEmpty())
    {
        QFont font(pal.fontFamily);
        font.setPixelSize(9);
        painter->setFont(font);
        painter->setPen(QPen(halColors ? pal.text : color));
        paintText(painter);
    }
    painter->restore();
}

void QGVEdge::setAttribute(const QString &name, const QString &value)
{
    char empty[] = "";
    agsafeset(_edge->edge(), name.toLocal8Bit().data(), value.toLocal8Bit().data(), empty);
}

QString QGVEdge::getAttribute(const QString &name) const
{
		char* value = agget(_edge->edge(), name.toLocal8Bit().data());
    if(value)
        return value;
    return QString();
}

void QGVEdge::updateLayout()
{
    prepareGeometryChange();

		qreal gheight = QGVCore::graphHeight(_scene->_graph->graph());

		const splines* spl = ED_spl(_edge->edge());
    _path = QGVCore::toPath(spl, gheight);


    //Edge arrows
    _head_arrow = QPolygonF();
    _tail_arrow = QPolygonF();
    if((spl->list != 0) && (spl->list->size%3 == 1))
    {
        if(spl->list->sflag)
        {
            _tail_arrow = toArrow(QLineF(QGVCore::toPoint(spl->list->list[0], gheight), QGVCore::toPoint(spl->list->sp, gheight)));
        }

        if(spl->list->eflag)
        {
            _head_arrow = toArrow(QLineF(QGVCore::toPoint(spl->list->list[spl->list->size-1], gheight), QGVCore::toPoint(spl->list->ep, gheight)));
        }
    }

    _pen.setWidth(1);
    _pen.setColor(QGVCore::toColor(getAttribute("color")));
    _pen.setStyle(QGVCore::toPenStyle(getAttribute("style")));

    //Edge label
    textlabel_t *xlabel = ED_xlabel(_edge->edge());
    if (!xlabel) xlabel = ED_label(_edge->edge());

    if(xlabel)
    {
        _label = xlabel->text;
        _label_rect.setSize(QSize(xlabel->dimen.x, xlabel->dimen.y));
				_label_rect.moveCenter(QGVCore::toPoint(xlabel->pos, QGVCore::graphHeight(_scene->_graph->graph())));
    }

    setToolTip(getAttribute("tooltip"));
}

QPolygonF QGVEdge::toArrow(const QLineF &line) const
{
    QLineF n = line.normalVector();
    QPointF o(n.dx() / 3.0, n.dy() / 3.0);

    //Only support normal arrow type
    QPolygonF polygon;
    polygon.append(line.p1() + o);
    polygon.append(line.p2());
    polygon.append(line.p1() - o);

    return polygon;
}
