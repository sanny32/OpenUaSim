// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptsdialog.h
/// \brief Edits project scripts and their triggers.
///

#pragma once

#include "appbasedialog.h"
#include "data/methodinfo.h"
#include "data/scriptdefinition.h"
#include "data/scriptnode.h"
#include <optional>

class ServerController;
class TreeModel;
class QLineEdit;
class ScriptNodeCompleter;
class QCompleter;
class QLabel;
class QTimer;
namespace Ui {
class ScriptsDialog;
}

class ScriptsDialog : public AppBaseDialog
{
    Q_OBJECT

public:
    ///
    /// \brief Edits a private copy until the user applies changes.
    ///
    explicit ScriptsDialog(ServerController &controller, TreeModel &tree, const QHash<QString, MethodInfo> &methods,
                           QWidget *parent = nullptr);

    ///
    /// \brief Releases the generated form.
    ///
    ~ScriptsDialog() override;

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateListFont();
    void updateEditorFont(bool showZoom = false);
    void positionZoomOverlay();
    void resetZoom();
    void select(int row);
    void updateDraft();
    void refresh();
    void refreshStatus();
    void showInformation(const QString &title, const QString &message);
    void add();
    void duplicate();
    void remove();
    void append(ScriptDefinition script);
    void importFile();
    void exportFile();
    void scheduleSearch(const QString &text);
    void searchNodes();
    bool isMethodField(const QLineEdit *field) const;
    const ScriptNodes &targetsFor(QLineEdit *field);
    void browseNodes(QLineEdit *field);
    void insertRead();
    void complete();
    void insertCompletion(const QString &text);
    void check();
    bool checkSyntax(const QString &source);
    void run();
    bool saveDrafts();
    void apply();
    void finish();
    void modified();

    ServerController &_controller;
    TreeModel &_tree;
    Ui::ScriptsDialog *ui;
    QList<ScriptDefinition> _scripts;
    QCompleter *_completion;
    ScriptNodeCompleter *_nodeCompletion;
    QTimer *_searchTimer;
    std::optional<ScriptNodes> _variables;
    ScriptNodes _methods;
    QLabel *_zoomOverlay;
    QTimer *_zoomTimer;
    qreal _zoomOffset = 0;
    int _wheelRemainder = 0;
    bool _loading = false;
    bool _dirty = false;
};
