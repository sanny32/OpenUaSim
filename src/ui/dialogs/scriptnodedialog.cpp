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

///
/// \brief Browses the existing address tree with an independent selection.
/// \param tree Unfiltered model owned by the objects page.
/// \param targets Eligible nodes for this script field.
/// \param parent Script editor.
///
ScriptNodeDialog::ScriptNodeDialog(TreeModel &tree, const ScriptNodes &targets, QWidget *parent)
    : AppBaseDialog(parent)
    , ui(new Ui::ScriptNodeDialog)
    , _targets(targets)
{
    ui->setupUi(this);
    setupButtonBar(ui->contentArea, ui->footer);
    ui->nodeTree->setModel(&tree);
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
    QString id = binding;
    if (binding.startsWith(QLatin1String("nsu="))) {
        for (auto it = _targets.cbegin(); it != _targets.cend(); ++it) {
            if (it->reference == binding) {
                id = it.key();
                break;
            }
        }
    }
    auto *tree = static_cast<TreeModel *>(ui->nodeTree->model());
    const auto index = _targets.contains(id) ? tree->findById(id) : QModelIndex();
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
