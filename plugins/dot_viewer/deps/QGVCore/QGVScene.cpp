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
#include "QGVScene.h"
#include <QDebug>

#include <QGVNode.h>
#include <QGVEdge.h>
#include <QGVSubGraph.h>

#include <QGVCore.h>
#include <QGVGraphPrivate.h>
#include <QGVGvcPrivate.h>
#include <QGVEdgePrivate.h>
#include <QGVNodePrivate.h>
#include <QGraphicsView>
#include <iostream>
#include <cmath>

int QGVScene::sCount = 0;

extern "C" {
    extern int aaglex_destroy(void);
}

QGVInteraction::QGVInteraction(QGVScene* parent)
    : QObject(parent), mDisableHandler(false)
{;}

QHash<QString,QGVInteraction*(*)(QGVScene*)>* QGVInteraction::sConstructorForPlugin = nullptr;

QGVInteraction* QGVInteraction::construct(const QString &plugin, QGVScene* parent)
{
    if (!sConstructorForPlugin) return nullptr;
    auto it = sConstructorForPlugin->find(plugin);
    if (it == sConstructorForPlugin->end()) return nullptr;
    return (it.value())(parent);
}

void QGVInteraction::registerConstructorForPlugin(const QString& plugin, QGVInteraction*(*constructor)(QGVScene*))
{
    if (!sConstructorForPlugin) sConstructorForPlugin = new QHash<QString,QGVInteraction*(*)(QGVScene*)>();
    sConstructorForPlugin->insert(plugin, constructor);
}

QStringList QGVInteraction::getPlugins()
{
    if (!sConstructorForPlugin) return QStringList();
    return sConstructorForPlugin->keys();
}

void QGVInteraction::disableHandler()
{
    mDisableHandler = true;
}

QGVScene::QGVScene(QObject *parent)
    : QGraphicsScene(parent), mFocusNode(nullptr), mCosmeticEdges(true), mPaintBackground(true), mHasEmphasis(false), _drawGrid(true)
{
    connect(this, &QGraphicsScene::selectionChanged, this, [this]() { refreshEmphasis(); });
#ifdef HAS_AGDISC_MEM
    aaglex_destroy();
#endif
    _context = new QGVGvcPrivate(gvContext());
    QString name = QString("DotViewer%1").arg(++sCount);
    _graph = new QGVGraphPrivate(agopen(name.toLocal8Bit().data(), Agdirected, NULL));
    //setGraphAttribute("fontname", QFont().family());
}

QGVScene::~QGVScene()
{
    // the items are deselected and deleted below, the emphasis must not be recomputed for a scene that is going away
    disconnect(this, &QGraphicsScene::selectionChanged, this, nullptr);
    mFocusNode = nullptr;
    for (QGraphicsItem* item : items())
        item->setSelected(false);
    gvFreeLayout(_context->context(), _graph->graph());
    agclose(_graph->graph());
    gvFreeContext(_context->context());
    delete _graph;
    delete _context;
}

void QGVScene::setGraphAttribute(const QString &name, const QString &value)
{
    agattr(_graph->graph(), AGRAPH, name.toLocal8Bit().data(), value.toLocal8Bit().data());
}

void QGVScene::setNodeAttribute(const QString &name, const QString &value)
{
    agattr(_graph->graph(), AGNODE, name.toLocal8Bit().data(), value.toLocal8Bit().data());
}

void QGVScene::setEdgeAttribute(const QString &name, const QString &value)
{
    agattr(_graph->graph(), AGEDGE, name.toLocal8Bit().data(), value.toLocal8Bit().data());
}

QGVNode *QGVScene::addNode(const QString &label)
{
    Agnode_t *node = agnode(_graph->graph(), NULL, TRUE);
    if(node == NULL)
    {
        qWarning()<<"Invalid node :"<<label;
        return 0;
    }
    QGVNode *item = new QGVNode(new QGVNodePrivate(node, _graph->graph()), this);
    item->setLabel(label);
    addItem(item);
    mNodes.append(item);
    return item;
}

QGVEdge *QGVScene::addEdge(QGVNode *source, QGVNode *target, const QString &label)
{
    Agedge_t* edge = agedge(_graph->graph(), source->_node->node(), target->_node->node(), NULL, TRUE);
    if(edge == NULL)
    {
        qWarning()<<"Invalid egde :"<<label;
        return 0;
    }

    QGVEdge *item = new QGVEdge(new QGVEdgePrivate(edge), this);
    item->setLabel(label);
    addItem(item);
    mEdges.append(item);
    return item;
}

QGVSubGraph *QGVScene::addSubGraph(const QString &name, bool cluster)
{
    Agraph_t* sgraph;
    if(cluster)
        sgraph = agsubg(_graph->graph(), ("cluster_" + name).toLocal8Bit().data(), TRUE);
    else
        sgraph = agsubg(_graph->graph(), name.toLocal8Bit().data(), TRUE);

    if(sgraph == NULL)
    {
        qWarning()<<"Invalid subGraph :"<<name;
        return 0;
    }

    QGVSubGraph *item = new QGVSubGraph(new QGVGraphPrivate(sgraph), this);
    addItem(item);
    _subGraphs.append(item);
    return item;
}

void QGVScene::deleteNode(QGVNode* node)
{
    QList<QGVNode *>::iterator it = std::find(mNodes.begin(), mNodes.end(), node);
    if(it == mNodes.end())
    {
        std::cout << "Error, node not part of Scene" << std::endl;
        return;
    }
    std::cout << "delNode ret " << agdelnode(node->_node->graph(), node->_node->node()) << std::endl;;
    auto jt = mAttachedEdges.lowerBound(node);
    while (jt != mAttachedEdges.upperBound(node))
        jt = mAttachedEdges.erase(jt);
    mNodes.erase(it);
    delete node;
}

void QGVScene::deleteEdge(QGVEdge* edge)
{
    std::cout << "delEdge ret " << agdeledge(_graph->graph(), edge->_edge->edge()) << std::endl;
    QList<QGVEdge *>::iterator it = std::find(mEdges.begin(), mEdges.end(), edge);
    if(it == mEdges.end())
    {
        std::cout << "Error, QGVEdge not part of Scene" << std::endl;
        return;
    }
    auto jt = mAttachedEdges.begin();
    while (jt != mAttachedEdges.end())
        if (jt.value() == edge)
            jt = mAttachedEdges.erase(jt);
        else
            ++jt;
    mEdges.erase(it);
    delete edge;
}

void QGVScene::deleteSubGraph(QGVSubGraph *subgraph)
{
    std::cout << "Removing sug " << subgraph->_sgraph->graph() << std::endl;
    std::cout << "delSubg ret " << agclose(subgraph->_sgraph->graph()) << std::endl;
    QList<QGVSubGraph *>::iterator it = std::find(_subGraphs.begin(), _subGraphs.end(), subgraph);
    if(it == _subGraphs.end())
    {
        std::cout << "Error, QGVSubGraph not part of Scene" << std::endl;
        return;
    }
    _subGraphs.erase(it);

    delete subgraph;
}

void QGVScene::setRootNode(QGVNode *node)
{
    Q_ASSERT(mNodes.contains(node));
    char root[] = "root";
    agset(_graph->graph(), root, node->label().toLocal8Bit().data());
}

void QGVScene::loadLayout(const QString &text, QGVInteraction *interact)
{
    _graph->setGraph(QGVCore::agmemread2(text.toLocal8Bit().constData()));

    if (!_graph->graph())
    {
        const char* err = aglasterr();
        qWarning() << "Error parsing file input <" << (err ? err : "") << ">" ;
        return;
    }

    applyLayoutDefaults();

    if(gvLayout(_context->context(), _graph->graph(), "dot") != 0)
    {
        const char* err = aglasterr();
        qWarning() << "Layout render error <" <<  (err ? err : "") << ">";
        return;
    }

    mFocusNode = nullptr;
    mHasEmphasis = false;
    mEmphasizedNodes.clear();
    mAttachedEdges.clear();
    mNodes.clear();
    mEdges.clear();
    QHash<void*, QGVNode*> nodeHash;

    //Read nodes and edges
    for (Agnode_t* node = agfstnode(_graph->graph()); node != NULL; node = agnxtnode(_graph->graph(), node))
    {
        QGVNode *inode = new QGVNode(new QGVNodePrivate(node, _graph->graph()), this);
        if (interact) interact->registerNode(inode);
        inode->updateLayout();
        addItem(inode);
        nodeHash[node] = inode;
        mNodes.append(inode);
        for (Agedge_t* edge = agfstout(_graph->graph(), node); edge != NULL; edge = agnxtout(_graph->graph(), edge))
        {
            QGVEdge *iedge = new QGVEdge(new QGVEdgePrivate(edge), this);
            if (interact) interact->registerEdge(iedge);
            iedge->updateLayout();
            addItem(iedge);
            mEdges.append(iedge);
        }
    }

    for (QGVEdge* iedge : mEdges)
        iedge->setEndpoints(nodeHash, mAttachedEdges);

    updateCanvasRect();
    update();
/*
    for (QGraphicsView* view : views()) {
        if (view) {
            view->fitInView(itemsBoundingRect(), Qt::KeepAspectRatio);
        }
    }
*/
}

void QGVScene::relayout()
{
    if (!_graph->graph() || mNodes.isEmpty())
        return;

    gvFreeLayout(_context->context(), _graph->graph());
    if (gvLayout(_context->context(), _graph->graph(), "dot") != 0)
    {
        const char* err = aglasterr();
        qWarning() << "Layout render error <" << (err ? err : "") << ">";
        return;
    }

    for (QGVNode* node : mNodes)
        node->updateLayout();
    for (QGVEdge* edge : mEdges)
        edge->updateLayout();

    updateCanvasRect();
    update();
}

void QGVScene::applyLayout()
{
    if(gvLayout(_context->context(), _graph->graph(), "dot") != 0)
    {
        /*
         * Si plantage ici :
         *  - Verifier que les dll sont dans le repertoire d'execution
         *  - Verifie que le fichier "configN" est dans le repertoire d'execution !
         */
        qCritical()<<"Layout render error"<<agerrors()<<QString::fromLocal8Bit(aglasterr());
        return;
    }

    //Debug output
		//gvRenderFilename(_context->context(), _graph->graph(), "canon", "debug.dot");
		//gvRenderFilename(_context->context(), _graph->graph(), "png", "debug.png");

    //Update items layout
    foreach(QGVNode* node, mNodes)
        node->updateLayout();

    foreach(QGVEdge* edge, mEdges)
        edge->updateLayout();

    foreach(QGVSubGraph* sgraph, _subGraphs)
        sgraph->updateLayout();

    //Graph label
    textlabel_t *xlabel = GD_label(_graph->graph());
    if(xlabel)
    {
        QGraphicsTextItem *item = addText(xlabel->text);
        item->setPos(QGVCore::centerToOrigin(QGVCore::toPoint(xlabel->pos, QGVCore::graphHeight(_graph->graph())), xlabel->dimen.x, -4));
    }

    gvFreeLayout(_context->context(), _graph->graph());

    update();
}

void QGVScene::hoverEnterEdges(QGVNode* node)
{
    mFocusNode = node;
    refreshEmphasis();

    // keys that act on the node under the mouse (R to rename) only arrive if the view has the keyboard focus
    for (QGraphicsView* view : views())
    {
        if (view && !view->hasFocus() && view->isActiveWindow())
            view->setFocus(Qt::MouseFocusReason);
    }
}

void QGVScene::hoverLeaveEdges()
{
    mFocusNode = nullptr;
    refreshEmphasis();
}

QGVNode* QGVScene::targetNode() const
{
    if (mFocusNode)
        return mFocusNode;
    QGVNode* selected = nullptr;
    for (QGVNode* node : mNodes)
    {
        if (!node->isSelected())
            continue;
        if (selected)
            return nullptr;    // several selected nodes: not clear which one is meant
        selected = node;
    }
    return selected;
}

bool QGVScene::requestRename()
{
    QGVNode* node = targetNode();
    if (!node)
        return false;
    Q_EMIT nodeRenameRequested(node);
    return true;
}

void QGVScene::updateCanvasRect()
{
    // The canvas is much larger than the graph. A view moves by scrolling within the scene rectangle: with a tight
    // rectangle a graph that fits into the view (a large or detached window, or zoomed out) could not be dragged at all.
    const QRectF graph = itemsBoundingRect();
    const qreal margin = 4000 + 4 * qMax(graph.width(), graph.height());
    setSceneRect(graph.adjusted(-margin, -margin, margin, margin));
}

QRectF QGVScene::graphRect() const
{
    return itemsBoundingRect().adjusted(-24, -24, 24, 24);
}

void QGVScene::paintGraph(QPainter* painter, const QRectF& target, bool background)
{
    const bool grid = _drawGrid;
    _drawGrid        = false;
    mCosmeticEdges   = false;
    mPaintBackground = background;

    painter->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    render(painter, target, graphRect(), Qt::KeepAspectRatio);

    mPaintBackground = true;
    mCosmeticEdges   = true;
    _drawGrid        = grid;
}

bool QGVScene::isEmphasized(const QGVNode* node) const
{
    return !mHasEmphasis || mEmphasizedNodes.contains(node);
}

void QGVScene::refreshEmphasis()
{
    // the emphasized nodes: the one under the mouse and the selected ones, each with its neighbors
    QList<QGVNode*> sources;
    if (mFocusNode)
        sources.append(mFocusNode);
    for (QGVNode* node : mNodes)
        if (node->isSelected() && node != mFocusNode)
            sources.append(node);

    mEmphasizedNodes.clear();
    mHasEmphasis = !sources.isEmpty();
    for (QGVNode* source : sources)
    {
        mEmphasizedNodes.insert(source);
        for (auto it = mAttachedEdges.lowerBound(source); it != mAttachedEdges.upperBound(source); ++it)
        {
            if (it.value()->headNode()) mEmphasizedNodes.insert(it.value()->headNode());
            if (it.value()->tailNode()) mEmphasizedNodes.insert(it.value()->tailNode());
        }
    }

    for (QGVEdge* edge : mEdges)
    {
        const bool attached = (edge->headNode() && sources.contains(edge->headNode())) || (edge->tailNode() && sources.contains(edge->tailNode()));
        edge->setHover(attached && mFocusNode && (edge->headNode() == mFocusNode || edge->tailNode() == mFocusNode));
        // emphasized edges are drawn above the dimmed ones, nodes (z = 1) stay on top
        edge->setZValue((attached || edge->isSelected()) ? 0.5 : 0);
    }
    update();
}

namespace
{
    /** Sets an attribute of a graph, node or edge unless the DOT file provides a value for it. */
    void setIfUnset(void* object, const char* name, const QByteArray& value)
    {
        const char* current = agget(object, const_cast<char*>(name));
        if (current == nullptr || *current == 0)
            agsafeset(object, const_cast<char*>(name), value.constData(), "");
    }
}    // namespace

void QGVScene::applyLayoutDefaults()
{
    // Files written by HAL plugins describe the structure only. Spacing and label font are chosen here, so that the
    // boxes Graphviz computes fit the text that is painted into them. Values given in the file are kept.
    Agraph_t* graph = _graph->graph();
    const QByteArray family = QGVStyle::instance()->palette().fontFamily.toLocal8Bit();

    // nodesep is also the distance between the edges that run around the ranks. The default of Graphviz makes a graph
    // with many such edges several times wider than high, which leaves the labels unreadable once it is fitted to the view.
    setIfUnset(graph, "ranksep", "1.1");
    setIfUnset(graph, "nodesep", "0.12");

    for (Agnode_t* node = agfstnode(graph); node != NULL; node = agnxtnode(graph, node))
    {
        setIfUnset(node, "fontname", family);
        setIfUnset(node, "fontsize", "11");
        setIfUnset(node, "margin", "0.17,0.08");
        setIfUnset(node, "height", "0.42");
        for (Agedge_t* edge = agfstout(graph, node); edge != NULL; edge = agnxtout(graph, edge))
        {
            setIfUnset(edge, "fontname", family);
            setIfUnset(edge, "fontsize", "9");
            setIfUnset(edge, "arrowsize", "0.7");
        }
    }
}


void QGVScene::clear()
{
    mFocusNode = nullptr;
    mHasEmphasis = false;
    mEmphasizedNodes.clear();
    gvFreeLayout(_context->context(), _graph->graph());
    mNodes.clear();
    mEdges.clear();
    _subGraphs.clear();
    QGraphicsScene::clear();
}

#include <QGraphicsSceneContextMenuEvent>
void QGVScene::contextMenuEvent(QGraphicsSceneContextMenuEvent *contextMenuEvent)
{
    QGraphicsItem *item = itemAt(contextMenuEvent->scenePos(), QTransform());
    if(item)
    {
        item->setSelected(true);
        if(item->type() == QGVNode::Type)
            emit nodeContextMenu(qgraphicsitem_cast<QGVNode*>(item));
        else if(item->type() == QGVEdge::Type)
            emit edgeContextMenu(qgraphicsitem_cast<QGVEdge*>(item));
        else if(item->type() == QGVSubGraph::Type)
            emit subGraphContextMenu(qgraphicsitem_cast<QGVSubGraph*>(item));
        else
            emit graphContextMenuEvent();
    }
    QGraphicsScene::contextMenuEvent(contextMenuEvent);
}

void QGVScene::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *mouseEvent)
{
    QGraphicsItem *item = itemAt(mouseEvent->scenePos(), QTransform());
    if(item)
    {
        if(item->type() == QGVNode::Type)
            emit nodeDoubleClick(qgraphicsitem_cast<QGVNode*>(item));
        else if(item->type() == QGVEdge::Type)
            emit edgeDoubleClick(qgraphicsitem_cast<QGVEdge*>(item));
        else if(item->type() == QGVSubGraph::Type)
            emit subGraphDoubleClick(qgraphicsitem_cast<QGVSubGraph*>(item));
    }
    QGraphicsScene::mouseDoubleClickEvent(mouseEvent);
}

void QGVScene::toggleDrawGrid()
{
    _drawGrid = !_drawGrid;
    update();
}

#include <QVarLengthArray>
#include <QPainter>
#include <QStyleOptionGraphicsItem>
void QGVScene::drawBackground(QPainter * painter, const QRectF & rect)
{
    const QGVStyle::Palette& pal = QGVStyle::instance()->palette();
    if (mPaintBackground)
        painter->fillRect(rect, pal.background);

    if (!_drawGrid)
        return;

    // a quiet dot grid instead of ruled lines; when zoomed far out the dots would merge into noise, so they are left out
    const qreal lod = QStyleOptionGraphicsItem::levelOfDetailFromTransform(painter->worldTransform());
    if (lod < 0.45)
        return;

    const int gridSize = 24;
    const qreal left = std::floor(rect.left() / gridSize) * gridSize;
    const qreal top  = std::floor(rect.top() / gridSize) * gridSize;

    QVarLengthArray<QPointF, 2048> points;
    for (qreal x = left; x < rect.right(); x += gridSize)
        for (qreal y = top; y < rect.bottom(); y += gridSize)
            points.append(QPointF(x, y));

    QPen pen(pal.grid);
    pen.setCosmetic(true);
    pen.setWidthF(1.5);
    pen.setCapStyle(Qt::RoundCap);
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(pen);
    painter->drawPoints(points.data(), points.size());
}

///------------------------
QGVStyle* QGVStyle::inst = nullptr;

QGVStyle::QGVStyle()
    : mHalStyle(Dark)
{
    for (int i=0; i<2; i++)
        mStyleType[i] = Dark;

    // neutral defaults, the application replaces them with the colors of its theme
    Palette dark;
    dark.background       = QColor(0x0C, 0x0C, 0x0D);
    dark.grid             = QColor(255, 255, 255, 26);
    dark.nodeFill         = QColor(0x26, 0x26, 0x28);
    dark.nodeFillHover    = QColor(0x34, 0x34, 0x37);
    dark.nodeFillSelected = QColor(0x4A, 0x3A, 0x20);
    dark.nodeBorder       = QColor(0x4E, 0x4E, 0x53);
    dark.nodeBorderActive = QColor(0xF0, 0xA2, 0x4A);
    dark.text             = QColor(0xEE, 0xEE, 0xEF);
    dark.edge             = QColor(0xB5, 0xB5, 0xBA, 95);
    dark.edgeOutgoing     = QColor(0xF0, 0xA2, 0x4A);
    dark.edgeIncoming     = QColor(0x58, 0xC2, 0x8B);
    dark.fontFamily       = "Segoe UI";
    mPalette[Dark] = dark;

    Palette light;
    light.background       = QColor(0xFF, 0xFF, 0xFF);
    light.grid             = QColor(0, 0, 0, 30);
    light.nodeFill         = QColor(0xFA, 0xFA, 0xFA);
    light.nodeFillHover    = QColor(0xF0, 0xF0, 0xF1);
    light.nodeFillSelected = QColor(0xFB, 0xE7, 0xC2);
    light.nodeBorder       = QColor(0xAF, 0xAF, 0xB6);
    light.nodeBorderActive = QColor(0xC9, 0x7A, 0x0E);
    light.text             = QColor(0x1C, 0x1C, 0x1E);
    light.edge             = QColor(0x5A, 0x5A, 0x61, 110);
    light.edgeOutgoing     = QColor(0xC9, 0x7A, 0x0E);
    light.edgeIncoming     = QColor(0x1E, 0x9E, 0x63);
    light.fontFamily       = "Segoe UI";
    mPalette[Light] = light;
}

void QGVStyle::setPalette(StyleType type, const Palette& palette)
{
    if (type == Dark || type == Light)
        mPalette[type] = palette;
}

const QGVStyle::Palette& QGVStyle::palette() const
{
    return mPalette[mHalStyle];
}

QGVStyle* QGVStyle::instance()
{
    if (!inst) inst = new QGVStyle;
    return inst;
}

void QGVStyle::setStyle(StyleTarget target, StyleType type)
{
    mStyleType[target] = type;
}

QGVStyle::StyleType QGVStyle::getStyle(StyleTarget target) const
{
    return mStyleType[target];
}

void QGVStyle::changeHalStyle(StyleType type)
{
    if (type == Dark || type == Light)
        mHalStyle = type;
    for (int i=0; i<2; i++)
    {
        if (mStyleType[i] == Graphviz) continue;
        mStyleType[i] = type;
    }
}

QColor QGVStyle::penColor(bool selected, bool hovered, const QColor& graphvizColor) const
{
    switch (mStyleType[EdgeStyle]) {
        case Dark:
            if (selected) return QColor(Qt::cyan);
            if (hovered)  return QColor::fromRgb(255,200,200);
            return QColor::fromRgb(200,200,200);
        case Light:
            if (selected) return QColor(Qt::blue);
            if (hovered)  return QColor(Qt::darkRed);
            return QColor(Qt::black);
        case Graphviz:
            if (selected) return graphvizColor.darker(120);
            if (hovered) return graphvizColor.darker(110);
            return graphvizColor;
    }
    return QColor();
};

QColor QGVStyle::selectFrameColor() const
{
    switch (mStyleType[NodeStyle]) {
        case Dark:
            return QColor(Qt::cyan);
        case Light:
            return QColor(Qt::blue);
        default:
            return QColor(); // no selection frame in graphviz style
    }
    return QColor();
}

QColor QGVStyle::gridColor() const
{
    switch (mStyleType[NodeStyle]) {
        case Dark:
            return QColor(Qt::black);
        case Light:
            return QColor::fromRgb(220,221,223);
        case Graphviz:
            return QColor(Qt::lightGray);
    }
    return QColor();
}


QBrush QGVStyle::nodeBrush(bool selected, bool hovered, const QBrush& graphvizBrush) const
{
    switch (mStyleType[NodeStyle]) {
        case Dark:
            if (selected) return QBrush(Qt::white);
            if (hovered) return QBrush(QColor::fromRgb(255,200,200));
            return QBrush(QColor::fromRgb(160,161,164));
        case Light:
            if (selected) return QBrush(QColor::fromRgb(220,221,223));
            if (hovered) return QBrush(QColor::fromRgb(220,221,255));
            return QBrush(Qt::white);
        case Graphviz:
            if (selected) return QBrush(graphvizBrush.color().darker(120));
            if (hovered) return QBrush(graphvizBrush.color().darker(110));
            return graphvizBrush;
    }
    return QBrush();
}
