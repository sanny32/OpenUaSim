// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnodedialog.cpp
/// \brief Address space navigation for script bindings.
///

#include "scriptnodedialog.h"
#include "ui_scriptnodedialog.h"
#include "itemroles.h"
#include "treemodel.h"
#include "viewsetup.h"
#include <QPushButton>
#include <QSortFilterProxyModel>

namespace {

class MethodFilter final : public QSortFilterProxyModel
{
public:
    ///
    /// \brief Shares the address tree while limiting leaves to eligible methods.
    ///
    MethodFilter(TreeModel &tree, const ScriptNodes &methods, QObject *parent)
        : QSortFilterProxyModel(parent), _methods(methods)
    {
        setSourceModel(&tree);
    }

protected:
    ///
    /// \brief Keeps navigation containers even when they have no callable methods.
    ///
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const auto node = sourceModel()->index(row, 0, parent);
        const auto kind = static_cast<TreeNode::Kind>(node.data(ItemRoles::NodeKind).toInt());
        if (kind == TreeNode::Kind::Folder || kind == TreeNode::Kind::Object)
            return true;
        return kind == TreeNode::Kind::Method && _methods.contains(node.data(ItemRoles::Id).toString());
    }

private:
    ScriptNodes _methods;
};

}

///
/// \brief Browses the existing address tree with an independent selection.
/// \param tree Unfiltered model owned by the objects page.
/// \param targets Eligible nodes for this script field.
/// \param mode Method selection keeps folders and objects for navigation.
/// \param parent Script editor.
///
ScriptNodeDialog::ScriptNodeDialog(TreeModel &tree, const ScriptNodes &targets, Mode mode, QWidget *parent)
    : AppBaseDialog(parent)
    , ui(new Ui::ScriptNodeDialog)
    , _tree(tree)
    , _targets(targets)
{
    ui->setupUi(this);
    setupButtonBar(ui->contentArea, ui->footer);
    if (mode == Mode::Method)
        _filter = new MethodFilter(tree, targets, this);
    ui->nodeTree->setModel(_filter ? static_cast<QAbstractItemModel *>(_filter) : &tree);
    ViewSetup::installDelegate(ui->nodeTree);
    connect(ui->nodeTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &ScriptNodeDialog::updateSelection);
    connect(ui->nodeTree, &QTreeView::doubleClicked, this, &ScriptNodeDialog::confirm);
    connect(ui->buttons, &QDialogButtonBox::accepted, this, &ScriptNodeDialog::confirm);
    connect(ui->buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updateSelection();
}

///
/// \brief Releases the generated form.
///
ScriptNodeDialog::~ScriptNodeDialog()
{
    delete ui;
}

///
/// \brief Reveals an existing binding without expanding unrelated branches.
/// \param binding Server NodeId or portable reference of the current binding.
///
void ScriptNodeDialog::selectNode(const QString &binding)
{
    auto *tree = ui->nodeTree->model();
    const auto source = _tree.findById(scriptNodeId(_targets, binding));
    const auto index = _filter ? _filter->mapFromSource(source) : source;
    if (index.isValid()) {
        ui->nodeTree->setCurrentIndex(index);
        ui->nodeTree->scrollTo(index);
    } else if (tree->rowCount() == 1) {
        ui->nodeTree->expand(tree->index(0, 0));
    }
}

///
/// \brief Returns the selected portable reference or an empty string for an ineligible node.
///
QString ScriptNodeDialog::reference() const
{
    const auto id = ui->nodeTree->currentIndex().data(ItemRoles::Id).toString();
    return _targets.value(id).reference;
}

///
/// \brief Keeps folders navigable while preventing invalid bindings.
///
void ScriptNodeDialog::updateSelection()
{
    const auto target = reference();
    ui->nodeReference->setText(target);
    ui->buttons->button(QDialogButtonBox::Ok)->setEnabled(!target.isEmpty());
}

///
/// \brief Leaves double-clicks on folders to the tree view.
///
void ScriptNodeDialog::confirm()
{
    if (!reference().isEmpty())
        accept();
}
