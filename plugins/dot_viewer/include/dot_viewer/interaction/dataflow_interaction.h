// MIT License
//
// Copyright (c) 2019 Ruhr University Bochum, Chair for Embedded Security. All Rights reserved.
// Copyright (c) 2019 Marc Fyrbiak, Sebastian Wallat, Max Hoffmann ("ORIGINAL AUTHORS"). All rights reserved.
// Copyright (c) 2021 Max Planck Institute for Security and Privacy. All Rights reserved.
// Copyright (c) 2021 Jörn Langheinrich, Julian Speith, Nils Albartus, René Walendy, Simon Klix ("ORIGINAL AUTHORS").
// All Rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include "QGVCore/QGVScene.h"
#include "hal_core/defines.h"
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>

namespace hal {
    class Module;

    /**
     * Adds the dataflow analysis actions to the context menu of the nodes and edges of a displayed DOT graph.
     */
    class DataflowInteraction : public QGVInteraction {
        Q_OBJECT
    public:
        /**
         * Construct the interaction for the given scene.
         *
         * @param[in] parent - The scene that holds the displayed graph.
         */
        DataflowInteraction(QGVScene* parent);

        /**
         * Attach the interaction to a node of the graph, which makes the module it represents selectable.
         *
         * @param[in] node - The node to attach to.
         */
        void registerNode(QGVNode* node) override;

        /**
         * Attach the interaction to an edge of the graph, which makes the connection it represents selectable.
         *
         * @param[in] scene - The edge to attach to.
         */
        void registerEdge(QGVEdge* scene) override;

        /**
         * Links the nodes to their modules once the whole graph is known, see dataflow_link.h. Nodes whose module has
         * a name of its own show that name.
         */
        void graphLoaded() override;

    private Q_SLOTS:
        /**
         * Highlight the graph nodes that correspond to the modules selected in HAL.
         *
         * @param[in] sender - The object that changed the selection.
         */
        void handleHALSelectionChanged(void* sender);

        /**
         * Update the label of the graph node that represents the renamed module.
         *
         * @param[in] m - The module that was renamed.
         */
        void handleHALModuleNameChanged(Module* m);

        /**
         * Select the modules that correspond to the graph nodes selected in the scene.
         */
        void handleQGVSelectionChanged();

        /**
         * Show the context menu of the given edge, which offers the nets that make up the connection.
         *
         * @param[in] edge - The edge that was right-clicked.
         */
        void handleEdgeContextMenu(QGVEdge* edge);

        /**
         * Show the context menu of the given node, which offers to rename the module the node stands for.
         *
         * @param[in] node - The node that was right-clicked.
         */
        void handleNodeContextMenu(QGVNode* node);

        /**
         * Ask for a new name of the module the given node stands for and rename it. Does nothing but tell the user
         * if no module is linked to the node.
         *
         * @param[in] node - The node, e.g. one that was double-clicked.
         */
        void renameModuleOfNode(QGVNode* node);

    private:
        /** A map from each module to the graph node that represents it. */
        QHash<u32, QGVNode*> mModuleHash;

        /** A map from each graph node to the module that it represents. */
        QHash<QGVNode*, u32> mNodeHash;

        /** The label each node has in the file, e.g. "128 bit (id 39)". A renamed module is shown above it. */
        QHash<QGVNode*, QString> mFileLabel;

        /** The number of the group and the number of flip-flops of each node, read from its label. */
        QHash<QGVNode*, QPair<u32, u32>> mGroupOfNode;

        /** The edges between the nodes. */
        QList<QGVEdge*> mEdges;

        /** The scene that holds the displayed graph. */
        QGVScene* mScene;

        /** The label of a node: the name of its module, if it has one of its own, above the label of the file. */
        QString labelFor(QGVNode* node, const QString& moduleName) const;
    };

    /**
     * Create the dataflow interaction for the given scene.
     *
     * @param[in] parent - The scene that holds the displayed graph.
     * @returns The created interaction.
     */
    QGVInteraction* constructDataflowInteraction(QGVScene* parent);
    /**
     * Registers the dataflow interaction with the DOT viewer on program startup.
     */
    class DataflowInteractionRegistration {
        /** The single instance whose construction performs the registration. */
        static DataflowInteractionRegistration sRegistration;

    public:
        /**
         * Register the dataflow interaction with the DOT viewer.
         */
        DataflowInteractionRegistration();
    };

}

