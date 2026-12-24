// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file treemodel.cpp
/// \brief Implements the read-only navigation tree model.
///

#include "itemroles.h"
#include "treemodel.h"

///
/// \brief Shared sibling list with navigation links only for rows that have children.
///
struct TreeModel::Node
{
    QList<TreeNode> rows;
    Node *parent = nullptr;
    int row = 0;
    std::vector<std::unique_ptr<Node>> branches;
};

namespace {

///
/// \brief Indexes the shared snapshot without allocating a navigation node for each leaf.
///
template <typename Node>
void appendChildren(const QList<TreeNode> &source, Node *target, bool &hasTrailing)
{
    target->rows = source;
    for (int row = 0; row < source.size(); ++row) {
        const TreeNode &child = source.at(row);
        hasTrailing = hasTrailing || !child.trailing.isEmpty();
        if (child.children.isEmpty())
            continue;
        if (target->branches.empty())
            target->branches.resize(source.size());
        auto node = std::make_unique<Node>();
        node->parent = target;
        node->row = row;
        appendChildren(child.children, node.get(), hasTrailing);
        target->branches[row] = std::move(node);
    }
}

}

///
/// \brief Constructs an empty tree model.
/// \param parent Owning QObject.
///
TreeModel::TreeModel(QObject *parent)
    : QAbstractItemModel(parent)
    , _root(std::make_unique<Node>())
{
}

///
/// \brief Destroys the model and its node storage.
///
TreeModel::~TreeModel() = default;

///
/// \brief Replaces the whole tree, resetting attached views.
/// \param roots Top-level nodes with their descendants.
///
void TreeModel::setNodes(const QList<TreeNode> &roots)
{
    beginResetModel();
    _root = std::make_unique<Node>();
    _hasTrailing = false;
    appendChildren(roots, _root.get(), _hasTrailing);
    endResetModel();
}

///
/// \brief Finds the first node carrying an identifier.
/// \param id Identifier to look for.
/// \return Index of the node in column 0, or an invalid index when not found.
///
QModelIndex TreeModel::findById(const QString &id) const
{
    if (id.isEmpty())
        return {};
    return findIn(_root.get(), id);
}

///
/// \brief Replaces the icon of the first node carrying an identifier.
/// \param id Identifier of the node.
/// \param icon Icon resource name.
/// \return False when no node carries the identifier.
///
bool TreeModel::setIcon(const QString &id, const QString &icon)
{
    const QModelIndex index = findById(id);
    if (!index.isValid())
        return false;
    static_cast<Node *>(index.internalPointer())->rows[index.row()].icon = icon;
    emit dataChanged(index, index, { ItemRoles::IconName });
    return true;
}

///
/// \brief Searches a subtree depth-first for a node identifier.
/// \param parent Subtree root, itself not matched.
/// \param id Identifier to look for.
/// \return Index of the first match, or an invalid index.
///
QModelIndex TreeModel::findIn(const Node *parent, const QString &id) const
{
    for (int row = 0; row < parent->rows.size(); ++row) {
        if (parent->rows.at(row).id == id)
            return createIndex(row, 0, parent);
        if (parent->branches.empty() || !parent->branches[row])
            continue;
        const QModelIndex found = findIn(parent->branches[row].get(), id);
        if (found.isValid())
            return found;
    }
    return {};
}

///
/// \brief Returns the index of a child node.
/// \param row Child row.
/// \param column Child column.
/// \param parent Parent index; invalid for top-level nodes.
/// \return Child index, or an invalid index when out of range.
///
QModelIndex TreeModel::index(int row, int column, const QModelIndex &parent) const
{
    if (!hasIndex(row, column, parent))
        return {};
    return createIndex(row, column, nodeFor(parent));
}

///
/// \brief Returns the parent of a node.
/// \param child Node index.
/// \return Parent index, or an invalid index for top-level nodes.
///
QModelIndex TreeModel::parent(const QModelIndex &child) const
{
    if (!child.isValid())
        return {};
    const auto *parentNode = static_cast<const Node *>(child.internalPointer());
    if (parentNode == _root.get())
        return {};
    return createIndex(parentNode->row, 0, parentNode->parent);
}

///
/// \brief Returns the number of children of a node.
/// \param parent Node index; invalid for the top level.
/// \return Child count, or 0 for second-column indexes.
///
int TreeModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;
    const Node *node = nodeFor(parent);
    return node ? static_cast<int>(node->rows.size()) : 0;
}

///
/// \brief Returns one column, or two when some node has trailing text.
/// \param parent Unused.
/// \return Column count.
///
int TreeModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return _hasTrailing ? 2 : 1;
}

///
/// \brief Returns node text, trailing text, and the custom item roles.
/// \param index Cell to query.
/// \param role Requested data role.
/// \return Value for the role, or an invalid variant.
///
QVariant TreeModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return {};
    const TreeNode &node = static_cast<const Node *>(index.internalPointer())->rows.at(index.row());

    if (role == ItemRoles::SeparatorAbove)
        return node.separatorAbove;
    if (index.column() == 1) {
        if (role == Qt::DisplayRole)
            return node.trailing;
        if (role == Qt::TextAlignmentRole)
            return QVariant::fromValue(Qt::AlignRight | Qt::AlignVCenter);
        return {};
    }

    switch (role) {
    case Qt::DisplayRole:
        return node.text;
    case ItemRoles::IconName:
        if (node.icon.isEmpty() && node.kind == TreeNode::Kind::Variable)
            return QStringLiteral("variable-type");
        return node.icon.isEmpty() ? QVariant() : QVariant(node.icon);
    case ItemRoles::Id:
        return node.id;
    case ItemRoles::NodeKind:
        return static_cast<int>(node.kind);
    case ItemRoles::Expanded:
        return node.expanded;
    case ItemRoles::Current:
        return node.current;
    case ItemRoles::Muted:
        return node.muted;
    default:
        return {};
    }
}

///
/// \brief Resolves the child list of an index.
/// \param index Index to resolve; invalid means the hidden root.
/// \return Null for a leaf.
///
TreeModel::Node *TreeModel::nodeFor(const QModelIndex &index) const
{
    if (!index.isValid())
        return _root.get();
    const auto *parent = static_cast<const Node *>(index.internalPointer());
    return parent->branches.empty() ? nullptr : parent->branches[index.row()].get();
}
