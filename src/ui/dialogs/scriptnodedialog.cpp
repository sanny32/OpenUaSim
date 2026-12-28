// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnodedialog.cpp
/// \brief Address space navigation for script bindings.
///

#include "scriptnodedialog.h"
#include "ui_scriptnodedialog.h"
#include "appicons.h"
#include "itemroles.h"
#include "treemodel.h"
#include "viewsetup.h"
#include <QPushButton>
#include <QTimer>
#include <QSortFilterProxyModel>

class ScriptNodeDialog::NodeFilter final : public QSortFilterProxyModel
{
public:
    ///
    /// \brief Keeps matching targets and their ancestors in the shared address tree.
    ///
    NodeFilter(TreeModel &tree, const ScriptNodes &targets, Mode mode, QObject *parent)
        : QSortFilterProxyModel(parent), _targets(targets), _mode(mode)
    {
        setRecursiveFilteringEnabled(true);
        setSourceModel(&tree);
    }

    ///
    /// \brief Restores normal browsing when the filter is cleared.
    ///
    void setQuery(const QString &query)
    {
        if (_query == query)
            return;
        beginFilterChange();
        _query = query;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(Direction::Rows);
#else
        invalidateRowsFilter();
#endif
    }

protected:
    ///
    /// \brief Search all visible variables, including those unavailable for script bindings.
    ///
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        if (_query.isEmpty() && _mode == Mode::Variable)
            return true;
        const auto node = sourceModel()->index(row, 0, parent);
        const auto kind = static_cast<TreeNode::Kind>(node.data(ItemRoles::NodeKind).toInt());
        if (kind == TreeNode::Kind::Folder || kind == TreeNode::Kind::Object)
            return _query.isEmpty();
        if (kind != (_mode == Mode::Method ? TreeNode::Kind::Method : TreeNode::Kind::Variable))
            return false;
        const auto id = node.data(ItemRoles::Id).toString();
        const auto target = _targets.constFind(id);
        if (target == _targets.cend())
            return _mode == Mode::Variable && matchesScriptNode({ node.data().toString(), {} }, id, _query);
        return _query.isEmpty() || matchesScriptNode(*target, id, _query)
            || node.data().toString().contains(_query, Qt::CaseInsensitive);
    }

private:
    ScriptNodes _targets;
    Mode _mode;
    QString _query;
};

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
    , _filter(new NodeFilter(tree, targets, mode, this))
    , _searchTimer(new QTimer(this))
    , _targets(targets)
{
    ui->setupUi(this);
    setupButtonBar(ui->contentArea, ui->footer);
    ui->searchEdit->addAction(AppIcons::icon(QStringLiteral("search")), QLineEdit::LeadingPosition);
    _searchTimer->setSingleShot(true);
    _searchTimer->setInterval(200);
    connect(_searchTimer, &QTimer::timeout, this, &ScriptNodeDialog::applyFilter);
    connect(ui->searchEdit, &QLineEdit::textChanged, this, &ScriptNodeDialog::scheduleFilter);
    ui->nodeTree->setModel(_filter);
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
    const auto index = _filter->mapFromSource(source);
    if (index.isValid()) {
        ui->nodeTree->setCurrentIndex(index);
        ui->nodeTree->scrollTo(index);
    } else if (tree->rowCount() == 1) {
        ui->nodeTree->expand(tree->index(0, 0));
    }
}

///
/// \brief Debounces typing and prevents acceptance of a stale result.
///
void ScriptNodeDialog::scheduleFilter()
{
    _searchTimer->stop();
    if (ui->searchEdit->text().trimmed().isEmpty()) {
        applyFilter();
        return;
    }
    _searchTimer->start();
    updateSelection();
}

///
/// \brief Reveals the first matching path without expanding every branch of a large project.
///
void ScriptNodeDialog::applyFilter()
{
    const auto query = ui->searchEdit->text().trimmed();
    const auto selected = _filter->mapToSource(ui->nodeTree->currentIndex());
    _filter->setQuery(query);
    auto index = _filter->mapFromSource(selected);
    if (!query.isEmpty() && !_targets.contains(index.data(ItemRoles::Id).toString())) {
        index = _filter->index(0, 0);
        while (index.isValid() && _filter->rowCount(index) > 0)
            index = _filter->index(0, 0, index);
    }
    ui->nodeTree->setCurrentIndex(index);
    if (index.isValid())
        ui->nodeTree->scrollTo(index);
    updateSelection();
}

///
/// \brief Returns the selected portable reference or an empty string for an ineligible node.
///
QString ScriptNodeDialog::reference() const
{
    if (_searchTimer->isActive())
        return {};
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
