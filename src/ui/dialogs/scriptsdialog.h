// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptsdialog.h
/// \brief Edits project scripts independently of session permission.
///

#pragma once

#include "appbasedialog.h"
#include "data/methodinfo.h"
#include "data/scriptdefinition.h"

class ServerController;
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
    explicit ScriptsDialog(ServerController &controller, const QHash<QString, MethodInfo> &methods,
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
    void showFeedback(const QString &message);
    void add();
    void duplicate();
    void remove();
    void append(ScriptDefinition script);
    void importFile();
    void exportFile();
    void insertRead();
    void complete();
    void insertCompletion(const QString &text);
    void check();
    void showSyntaxResult(const QString &error);
    void run();
    bool apply();
    void finish();
    void modified();

    ServerController &_controller;
    Ui::ScriptsDialog *ui;
    QList<ScriptDefinition> _scripts;
    QCompleter *_completion;
    QLabel *_zoomOverlay;
    QTimer *_zoomTimer;
    qreal _zoomOffset = 0;
    int _wheelRemainder = 0;
    bool _loading = false;
    bool _dirty = false;
};
