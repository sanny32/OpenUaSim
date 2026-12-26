// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file objectspage.h
/// \brief Declares the address space page.
///

#pragma once

#include <QHash>
#include <QList>
#include <QWidget>

#include "data/methodinfo.h"
#include "data/treenode.h"
#include "data/variableinfo.h"

namespace Ui {
class ObjectsPage;
}

class QAction;
class QItemSelection;
class TreeModel;
class VariablesModel;

///
/// \brief Page browsing the address space, the variables of an object and their simulation.
///
class ObjectsPage : public QWidget
{
    Q_OBJECT

public:
    ///
    /// \brief Builds the page.
    /// \param parent Parent widget.
    ///
    explicit ObjectsPage(QWidget *parent = nullptr);

    ///
    /// \brief Destroys the page.
    ///
    ~ObjectsPage() override;

    ///
    /// \brief Shares the unfiltered address space with independent navigation views.
    ///
    TreeModel &addressTree() const;

    ///
    /// \brief Shares the current method metadata without rebuilding a server snapshot.
    ///
    const QHash<QString, MethodInfo> &methods() const;

    ///
    /// \brief Shows an address space, keeping the selected node when it still exists.
    /// \param addressSpace Address space tree.
    /// \param variables Variables of each object, keyed by the object node id.
    /// \param methods Methods of the tree, keyed by node id.
    ///
    void setAddressSpace(const QList<TreeNode> &addressSpace,
                         const QHash<QString, QList<VariableInfo>> &variables,
                         const QHash<QString, MethodInfo> &methods = {});

    ///
    /// \brief Shows new variable values without rebuilding the tree.
    /// \param values New values keyed by node id.
    ///
    void updateValues(const QHash<QString, QVariant> &values);

    ///
    /// \brief Returns the variables table model.
    /// \return Model of the variables of the shown object.
    ///
    const VariablesModel *variablesModel() const;

    ///
    /// \brief Shows changed settings of one variable without rebuilding the tree.
    /// \param variable Updated description.
    ///
    void updateVariable(const VariableInfo &variable);

    ///
    /// \brief Shows a live quality change without discarding edited properties.
    /// \param nodeId Variable whose current quality changed.
    /// \param quality Quality reported by the server.
    ///
    void updateQuality(const QString &nodeId, VariableInfo::Quality quality);

    ///
    /// \brief Shows the changed response of one method without rebuilding the tree.
    /// \param method Updated description.
    ///
    void updateMethod(const MethodInfo &method);

    ///
    /// \brief Selects a node of the address space tree.
    /// \param nodeId Node id.
    /// \return False when the tree has no such node.
    ///
    bool selectNode(const QString &nodeId);

    ///
    /// \brief Returns the node the tree selection or the variables table points at.
    /// \return Node id of the tree node or variable row the user selected last; empty when none.
    ///
    QString currentNodeId() const;

    ///
    /// \brief Returns the node shown in the variables table, i.e. the owner of the variables.
    /// \return Node id of the folder or object whose variables are listed; empty when none.
    ///
    QString currentContainerId() const;

    ///
    /// \brief Returns the nodes selected in the view the current node was picked in.
    /// \return Node ids of the selected tree nodes or variable rows; the current node when nothing is selected.
    ///
    QStringList selectedNodeIds() const;

    ///
    /// \brief Adds actions to the context menu of the address space tree.
    /// \param actions Actions in menu order.
    ///
    void setTreeActions(const QList<QAction *> &actions);

signals:
    ///
    /// \brief Asks to apply edited properties of the shown variable, or the typed value of the shown property.
    /// \param variable Variable with the edited display name, icon, data type, access and simulation, or a property
    ///        with its typed value text as initial value.
    ///
    void variableChangeRequested(const VariableInfo &variable);

    ///
    /// \brief Asks to edit the alarm of the shown variable.
    /// \param variable Variable as stored, with its current alarm settings.
    ///
    void alarmEditRequested(const VariableInfo &variable);

    ///
    /// \brief Asks to apply the edited response of the shown method.
    /// \param method Method with the chosen status and the typed output values.
    ///
    void methodChangeRequested(const MethodInfo &method);

    ///
    /// \brief Announces that the current node changed.
    /// \param nodeId Node id now returned by currentNodeId().
    ///
    void currentNodeChanged(const QString &nodeId);

protected:
    void changeEvent(QEvent *event) override;

private:
    void showVariablesTitle();
    void retranslate();
    void showTreeNode(const QModelIndex &current);
    void showContainer(const QString &containerId);
    void setNestedVariablesShown(bool shown);
    void showVariable(const QModelIndex &current);
    void showMethod(const QString &methodId);
    void clearProperties();
    void selectVariableRow(int row);
    void configureVariableColumns();
    void setVariableColumnVisible(bool visible);

    Ui::ObjectsPage *ui;
    TreeModel *_treeModel;
    VariablesModel *_variablesModel;
    QList<TreeNode> _addressSpace;
    QHash<QString, QList<VariableInfo>> _variables;
    QHash<QString, MethodInfo> _methods;
    QString _containerId;
    QString _containerName;
    QString _currentNodeId;
    bool _currentFromTable = false;
};
