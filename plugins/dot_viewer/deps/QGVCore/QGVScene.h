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
#ifndef QGVSCENE_H
#define QGVSCENE_H

#include "qgv.h"
#include <QGraphicsScene>
#include <QSet>
#include <QColor>
#include <QBrush>
#include <QHash>
#include <QString>
#include <QMultiMap>

class QGVNode;
class QGVEdge;
class QGVSubGraph;
class QGVScene;

class QGVGraphPrivate;
class QGVGvcPrivate;

class QGVStyle
{

private:
    QGVStyle();
    static QGVStyle* inst;

public:
    enum StyleTarget {NodeStyle, EdgeStyle};
    enum StyleType {Dark, Light, Graphviz};

    /**
     * The colors and the font the viewer draws with. There is one palette per HAL style (Dark, Light), the
     * application fills them from its theme so that the viewer looks like the rest of the user interface.
     */
    struct Palette
    {
        QColor background;         ///< canvas
        QColor grid;               ///< dots of the background grid
        QColor nodeFill;           ///< node at rest
        QColor nodeFillHover;      ///< node under the mouse
        QColor nodeFillSelected;   ///< selected node
        QColor nodeBorder;         ///< outline of a node at rest
        QColor nodeBorderActive;   ///< outline of a hovered or selected node, selected edges
        QColor text;               ///< labels
        QColor edge;               ///< edge at rest, translucent so that dense areas stay readable
        QColor edgeOutgoing;       ///< edge that leaves the emphasized node
        QColor edgeIncoming;       ///< edge that enters the emphasized node
        QString fontFamily;        ///< font of the labels
    };

    static QGVStyle* instance();

    void setStyle(StyleTarget target, StyleType type);
    void changeHalStyle(StyleType type);
    StyleType getStyle(StyleTarget target) const;

    void setPalette(StyleType type, const Palette& palette);
    /** The palette of the HAL style that is in use (Dark or Light). */
    const Palette& palette() const;

    QColor penColor(bool selected, bool hovered, const QColor& graphvizColor) const;
    QColor gridColor() const;
    QColor selectFrameColor() const;
    QBrush nodeBrush(bool selected, bool hovered, const QBrush& graphvizBrush) const;
private:
    StyleType mStyleType[2];
    StyleType mHalStyle;
    Palette mPalette[2];
};

class QGVCORE_EXPORT QGVInteraction : public QObject
{
    Q_OBJECT

protected:
    static QHash<QString,QGVInteraction*(*)(QGVScene*)>* sConstructorForPlugin;
    bool mDisableHandler;
public:
    QGVInteraction(QGVScene* parent);
    virtual ~QGVInteraction() {;}
    void disableHandler();

    virtual void registerNode(QGVNode* node) = 0;
    virtual void registerEdge(QGVEdge* edge) = 0;

    static void registerConstructorForPlugin(const QString& plugin, QGVInteraction*(*constructor)(QGVScene*));
    static QGVInteraction* construct(const QString& plugin, QGVScene* parent);
    static QStringList getPlugins();
};

/**
 * @brief GraphViz interactive scene
 *
 */
class QGVCORE_EXPORT QGVScene : public QGraphicsScene
{
    Q_OBJECT
public:

    explicit QGVScene(QObject *parent = 0);
    ~QGVScene();

    void setGraphAttribute(const QString &name, const QString &value);
    void setNodeAttribute(const QString &name, const QString &value);
    void setEdgeAttribute(const QString &name, const QString &value);

    QGVNode* addNode(const QString& label);
    QGVEdge* addEdge(QGVNode* source, QGVNode* target, const QString& label=QString());
    QGVSubGraph* addSubGraph(const QString& name, bool cluster=true);

    void deleteNode(QGVNode *node);
    void deleteEdge(QGVEdge *edge);
    void deleteSubGraph(QGVSubGraph *subgraph);

    void setRootNode(QGVNode *node);
    void toggleDrawGrid();

    void loadLayout(const QString &text, QGVInteraction* interact=nullptr);

    /**
     * Emphasis: the node under the mouse and the selected nodes are emphasized together with their edges and
     * neighbors, the rest of the graph is dimmed. That is what makes a dense graph readable.
     */
    QGVNode* focusNode() const { return mFocusNode; }
    bool hasEmphasis() const { return mHasEmphasis; }
    bool isEmphasized(const QGVNode* node) const;
    void applyLayout();
    void clear();


Q_SIGNALS:
    void nodeContextMenu(QGVNode* node);
    void nodeDoubleClick(QGVNode* node);

    void edgeContextMenu(QGVEdge* edge);
    void edgeDoubleClick(QGVEdge* edge);

    void subGraphContextMenu(QGVSubGraph* graph);
    void subGraphDoubleClick(QGVSubGraph* graph);

    void graphContextMenuEvent();
    
public Q_SLOTS:

protected:
    virtual void contextMenuEvent(QGraphicsSceneContextMenuEvent * contextMenuEvent);
    virtual void mouseDoubleClickEvent(QGraphicsSceneMouseEvent * mouseEvent);
    virtual void drawBackground(QPainter * painter, const QRectF & rect);
private:
    friend class QGVNode;
    friend class QGVEdge;
    friend class QGVSubGraph;

    QGVGvcPrivate *_context;
    QGVGraphPrivate *_graph;
    //QFont _font;

    QList<QGVNode*> mNodes;
    QList<QGVEdge*> mEdges;
    QList<QGVSubGraph*> _subGraphs;

    QMultiMap<QGVNode*,QGVEdge*> mAttachedEdges;
    void hoverEnterEdges(QGVNode* node);
    void hoverLeaveEdges();

    QGVNode* mFocusNode;
    bool mHasEmphasis;
    QSet<const QGVNode*> mEmphasizedNodes;
    void refreshEmphasis();
    void applyLayoutDefaults();

    bool _drawGrid;

    static int sCount;
};

#endif // QGVSCENE_H
