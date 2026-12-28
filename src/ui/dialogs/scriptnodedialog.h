// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnodedialog.h
/// \brief Address space navigation for script bindings.
///

#pragma once

#include "appbasedialog.h"
#include "data/scriptnode.h"

class TreeModel;
class QTimer;
namespace Ui {
class ScriptNodeDialog;
}

class ScriptNodeDialog : public AppBaseDialog
{
    Q_OBJECT

public:
    enum class Mode { Variable, Method };

    ///
    /// \brief Browses the existing address tree with an independent selection.
    /// \param tree Unfiltered model owned by the objects page.
    /// \param targets Eligible nodes for this script field.
    /// \param mode Method selection keeps folders and objects for navigation.
    /// \param parent Script editor.
    ///
    ScriptNodeDialog(TreeModel &tree, const ScriptNodes &targets, Mode mode, QWidget *parent);

    ///
    /// \brief Releases the generated form.
    ///
    ~ScriptNodeDialog() override;

    ///
    /// \brief Reveals an existing binding without expanding unrelated branches.
    /// \param binding Server NodeId or portable reference of the current binding.
    ///
    void selectNode(const QString &binding);

    ///
    /// \brief Returns the selected portable reference or an empty string for an ineligible node.
    ///
    QString reference() const;

private:
    class NodeFilter;
    void scheduleFilter();
    void applyFilter();
    void updateSelection();
    void confirm();

    Ui::ScriptNodeDialog *ui;
    TreeModel &_tree;
    NodeFilter *_filter;
    QTimer *_searchTimer;
    ScriptNodes _targets;
};
