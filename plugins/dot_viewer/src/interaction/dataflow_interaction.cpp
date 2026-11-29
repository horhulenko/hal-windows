#include "dot_viewer/interaction/dataflow_interaction.h"
#include "gui/gui_globals.h"
#include "gui/gui_api/gui_api.h"
#include <QRegularExpression>
#include <QGraphicsView>>
#include "QGVCore/QGVNode.h"
#include "QGVCore/QGVEdge.h"
#include <QMenu>
#include "dot_viewer/interaction/dataflow_link.h"
#include "hal_core/utilities/log.h"
#include "hal_core/netlist/module.h"
#include "hal_core/netlist/netlist.h"
#include <QInputDialog>
#include <QLineEdit>
#include "gui/toast/toast.h"
#include "gui/user_action/action_rename_object.h"

namespace hal {
    DataflowInteractionRegistration DataflowInteractionRegistration::sRegistration;

    QGVInteraction* constructDataflowInteraction(QGVScene* parent)
    {
        return new DataflowInteraction(parent);
    }

    DataflowInteractionRegistration::DataflowInteractionRegistration()
    {
        QGVInteraction::registerConstructorForPlugin("dataflow", constructDataflowInteraction);
    }

    DataflowInteraction::DataflowInteraction(QGVScene *parent)
        : QGVInteraction(parent), mScene(parent)
    {
        connect(gSelectionRelay, &SelectionRelay::selectionChanged, this, &DataflowInteraction::handleHALSelectionChanged);
        connect(gNetlistRelay, &NetlistRelay::moduleNameChanged, this, &DataflowInteraction::handleHALModuleNameChanged);
        connect(parent, &QGVScene::edgeContextMenu, this, &DataflowInteraction::handleEdgeContextMenu);
        connect(parent, &QGVScene::nodeContextMenu, this, &DataflowInteraction::handleNodeContextMenu);
        connect(parent, &QGVScene::nodeDoubleClick, this, &DataflowInteraction::renameModuleOfNode);
        connect(parent, &QGVScene::nodeRenameRequested, this, &DataflowInteraction::renameModuleOfNode);
        connect(parent, &QGraphicsScene::selectionChanged, this, &DataflowInteraction::handleQGVSelectionChanged);
    }

    void DataflowInteraction::registerEdge(QGVEdge* edge)
    {
        mEdges.append(edge);
    }

    void DataflowInteraction::registerNode(QGVNode* node)
    {
        // "128 bit (id 39)": the size of the group and its number
        QRegularExpression reDot("(\\d+) bit \\(id (\\d+)\\)");
        QRegularExpressionMatch mDot = reDot.match(node->label());
        if (mDot.hasMatch())
        {
            mGroupOfNode[node] = qMakePair(mDot.captured(2).toUInt(), mDot.captured(1).toUInt());
            mFileLabel[node]   = node->label();
        }
    }

    void DataflowInteraction::graphLoaded()
    {
        if (!gNetlist || mGroupOfNode.isEmpty())
            return;

        // The modules are found by the name DANA gave them and, for renamed ones, by size and connections. The graph
        // can therefore be opened again at any time without running DANA once more.
        dataflow_link::Graph graph;
        QHash<u32, QGVNode*> nodeOfGroup;
        for (auto it = mGroupOfNode.constBegin(); it != mGroupOfNode.constEnd(); ++it)
        {
            graph.groups.push_back({it.value().first, it.value().second});
            nodeOfGroup[it.value().first] = it.key();
        }
        for (QGVEdge* edge : mEdges)
        {
            const auto head = mGroupOfNode.constFind(edge->headNode());
            const auto tail = mGroupOfNode.constFind(edge->tailNode());
            if (head != mGroupOfNode.constEnd() && tail != mGroupOfNode.constEnd())
                graph.edges.emplace_back(tail.value().first, head.value().first);
        }

        bool labelChanged = false;
        for (const auto& [group, moduleId] : dataflow_link::link_modules(gNetlist, graph))
        {
            QGVNode* node  = nodeOfGroup.value(group, nullptr);
            Module* module = gNetlist->get_module_by_id(moduleId);
            if (!node || !module)
                continue;
            mModuleHash[moduleId] = node;
            mNodeHash[node]       = moduleId;

            const QString label = labelFor(node, QString::fromStdString(module->get_name()));
            if (label != node->label())
            {
                node->setLabel(label);
                labelChanged = true;
            }
        }
        log_info("dot_viewer", "dataflow graph: {} of {} nodes are linked to a module", mNodeHash.size(), mGroupOfNode.size());

        // the boxes have to fit the names
        if (labelChanged)
            mScene->relayout();
    }

    void DataflowInteraction::handleQGVSelectionChanged()
    {
        if (mDisableHandler) return;
        mDisableHandler = true;
        std::vector<u32> modIds;
        for (QGraphicsItem* it : mScene->selectedItems())
        {
            QGVNode* node = dynamic_cast<QGVNode*>(it);
            if (!node) continue;
            u32 modId = mNodeHash.value(node,0);
            if (!modId) continue;
            modIds.push_back(modId);
        }
        gGuiApi->selectModule(modIds,true,true);
        mDisableHandler = false;
    }

    void DataflowInteraction::handleEdgeContextMenu(QGVEdge* edge)
    {
        if (!edge->headNode() || !edge->tailNode() || edge->headNode() == edge->tailNode())
            return;

        u32 tailModuleId = mNodeHash.value(edge->tailNode(),0);
        u32 headModuleId = mNodeHash.value(edge->headNode(),0);
        if (!tailModuleId || !headModuleId || tailModuleId == headModuleId) return;
        mDisableHandler = true;
        QMenu menu;
        QAction* act = menu.addAction(QString("Isolate path from mod_%1 to mod_%2 in new view").arg(tailModuleId).arg(headModuleId));
        connect(act, &QAction::triggered, this, [tailModuleId,headModuleId](){GuiApiClasses::View::isolateModuleToModulePathInNewView(tailModuleId,headModuleId);});
        menu.exec(QCursor::pos());
        mDisableHandler = false;
    }

    QString DataflowInteraction::labelFor(QGVNode* node, const QString& moduleName) const
    {
        const QString fileLabel = mFileLabel.value(node);
        // the name DANA gave the module says nothing the label of the file does not say already
        if (moduleName.isEmpty() || QRegularExpression("^DANA_module_\\d+$").match(moduleName).hasMatch())
            return fileLabel;

        // In a DOT label a backslash starts an escape sequence, "\\n" is the line break between the two lines.
        QString name = moduleName;
        name.replace("\\", "\\\\");
        return fileLabel.isEmpty() ? name : name + "\\n" + fileLabel;
    }

    void DataflowInteraction::handleHALModuleNameChanged(Module* m)
    {
        if (!mScene) return;
        mDisableHandler = true;
        u32 modId = m->get_id();
        QString modName = QString::fromStdString(m->get_name());
        QGVNode* node = mModuleHash.value(modId, nullptr);
        if (node)
        {
            node->setLabel(labelFor(node, modName));
            // the box has to fit the new label, which moves its neighbors as well
            mScene->relayout();
        }
        mDisableHandler = false;
    }

    void DataflowInteraction::handleNodeContextMenu(QGVNode* node)
    {
        if (!node) return;
        const u32 moduleId = mNodeHash.value(node, 0);
        Module* module     = moduleId ? gNetlist->get_module_by_id(moduleId) : nullptr;

        QMenu menu;
        QAction* rename = menu.addAction(module ? QString("Rename module '%1'...\tR").arg(QString::fromStdString(module->get_name())) : QString("No module is linked to this node"));
        rename->setEnabled(module != nullptr);
        if (menu.exec(QCursor::pos()) == rename && module)
            renameModuleOfNode(node);
    }

    void DataflowInteraction::renameModuleOfNode(QGVNode* node)
    {
        if (!node) return;
        const u32 moduleId = mNodeHash.value(node, 0);
        Module* module     = moduleId ? gNetlist->get_module_by_id(moduleId) : nullptr;
        if (!module)
        {
            // the link is made when the graph is loaded, to the module DANA_module_<id of the group>
            toast::info("No module to rename", "This node is not linked to a module. Let DANA create its modules, then load the graph again.");
            return;
        }

        const QString oldName = QString::fromStdString(module->get_name());
        bool confirmed        = false;
        const QString newName = QInputDialog::getText(mScene->views().isEmpty() ? nullptr : mScene->views().first(), "Rename module",
                                                      QString("New name of the module of %1:").arg(mFileLabel.value(node, node->label())), QLineEdit::Normal, oldName, &confirmed)
                                    .trimmed();
        if (!confirmed || newName.isEmpty() || newName == oldName)
            return;

        // through the user action, so that the renaming can be undone and is recorded like one made in the module tree;
        // the node gets its new label when the netlist reports the new name
        ActionRenameObject* action = new ActionRenameObject(newName);
        action->setObject(UserActionObject(moduleId, UserActionObjectType::Module));
        action->exec();
    }

    void DataflowInteraction::handleHALSelectionChanged(void* sender)
    {
        Q_UNUSED(sender);
        if (!mScene) return;

        if (mDisableHandler) return;
        mDisableHandler = true;

        mScene->clearSelection();
        for (u32 modId : gSelectionRelay->selectedModulesList())
        {
            QGVNode* node = mModuleHash.value(modId, nullptr);
            if (node)
            {
                node->setSelected(true);
                for (QGraphicsView* gv : mScene->views())
                    gv->ensureVisible(node);
            }
        }
        mDisableHandler = false;
    }
}
