// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptsdialog.cpp
/// \brief Project script editing and UTF-8 interchange.
///

#include "scriptsdialog.h"
#include "appicons.h"
#include "scriptnodecompleter.h"
#include "scriptnodedialog.h"
#include "messagedialog.h"
#include "scripthighlighter.h"
#include "itemdelegate.h"
#include "itemroles.h"
#include "ui_scriptsdialog.h"
#include "server/servercontroller.h"
#include "server/methodscenario.h"
#include "scripting/scriptruntime.h"
#include <QAbstractItemView>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QCompleter>
#include <QRegularExpression>
#include <QShortcut>
#include <QTimer>
#include <QWheelEvent>

namespace {

struct ScriptIndicator
{
    StatusKind kind;
    QString text;
};

///
/// \brief Describes the applied binding even when the editor contains a different draft.
/// \param status Activity reported by the running server.
///
ScriptIndicator activeIndicator(const ScriptManager::Status &status)
{
    if (!status.error.isEmpty()) {
        const auto text = status.trigger == ScriptDefinition::Periodic
            ? ScriptsDialog::tr("Stopped on error") : ScriptsDialog::tr("Last run failed");
        return { StatusKind::Error, text };
    }
    if (status.running)
        return { StatusKind::Good, ScriptsDialog::tr("Running") };
    switch (status.trigger) {
    case ScriptDefinition::Periodic:
        return { StatusKind::Good, ScriptsDialog::tr("Timer active") };
    case ScriptDefinition::Manual:
        if (!status.runs)
            return { StatusKind::Info, ScriptsDialog::tr("Ready to run") };
        return { StatusKind::Good, ScriptsDialog::tr("Completed") };
    case ScriptDefinition::OnStart:
        if (status.runs)
            return { StatusKind::Good, ScriptsDialog::tr("Completed") };
        return { StatusKind::Info, ScriptsDialog::tr("Waiting for server start") };
    case ScriptDefinition::OnStop:
        return { StatusKind::Info, ScriptsDialog::tr("Waiting for server stop") };
    case ScriptDefinition::OnCall:
        return { StatusKind::Info, ScriptsDialog::tr("Waiting for method call") };
    default:
        return { StatusKind::Info, ScriptsDialog::tr("Waiting for event") };
    }
}

}

///
/// \brief Edits a private copy until the user applies changes.
///
ScriptsDialog::ScriptsDialog(ServerController &controller, TreeModel &tree, const QHash<QString, MethodInfo> &methods,
                             QWidget *parent)
    : AppBaseDialog(parent)
    , _controller(controller)
    , _tree(tree)
    , ui(new Ui::ScriptsDialog)
    , _scripts(controller.project().scripts)
{
    ui->setupUi(this);
    setupButtonBar(ui->contentArea, ui->footer);
    ui->splitter->setSizes({ 200, 660 });
    ui->scripts->setItemDelegate(new ItemDelegate(ui->scripts));
    updateListFont();
    auto *resetShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_0), this);
    connect(resetShortcut, &QShortcut::activated, this, &ScriptsDialog::resetZoom);
    _zoomOverlay = new QLabel(ui->sourceEdit);
    _zoomOverlay->setObjectName(QStringLiteral("zoomOverlay"));
    _zoomOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);
    _zoomOverlay->setAutoFillBackground(true);
    _zoomOverlay->setBackgroundRole(QPalette::Highlight);
    _zoomOverlay->setForegroundRole(QPalette::HighlightedText);
    _zoomOverlay->setContentsMargins(10, 4, 10, 4);
    _zoomOverlay->hide();
    _zoomTimer = new QTimer(this);
    _zoomTimer->setSingleShot(true);
    connect(_zoomTimer, &QTimer::timeout, _zoomOverlay, &QLabel::hide);
    updateEditorFont();
    ui->sourceEdit->viewport()->installEventFilter(this);
    new ScriptHighlighter(ui->sourceEdit);
    _completion = new QCompleter({ "ua.read()", "ua.write()", "ua.exists()", "state.get()", "state.set()",
                                   "log.info()", "log.warn()", "log.error()", "nodeId", "oldValue", "value",
                                   "elapsed", "dt", "inputs" }, this);
    _completion->setWidget(ui->sourceEdit);
    auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Space), ui->sourceEdit);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, &ScriptsDialog::complete);
    connect(_completion, qOverload<const QString &>(&QCompleter::activated), this, &ScriptsDialog::insertCompletion);
    ui->triggerBox->addItems({ tr("Manual"), tr("Periodic"), tr("Server start"), tr("Server stop"),
                               tr("Client write"), tr("Value change"), tr("Method call") });
    _nodeCompletion = new ScriptNodeCompleter(this);
    _nodeCompletion->setObjectName(QStringLiteral("nodeCompletion"));
    _searchTimer = new QTimer(this);
    _searchTimer->setSingleShot(true);
    _searchTimer->setInterval(200);
    connect(_searchTimer, &QTimer::timeout, this, &ScriptsDialog::searchNodes);
    connect(ui->variables, &QLineEdit::textEdited, this, &ScriptsDialog::scheduleSearch);
    connect(ui->nodeBox, &QLineEdit::textEdited, this, &ScriptsDialog::scheduleSearch);
    connect(ui->variables, &QLineEdit::textChanged, this, [this](const QString &text) {
        ui->insertButton->setEnabled(!text.trimmed().isEmpty());
    });
    ui->addButton->setIcon(AppIcons::icon(QStringLiteral("add-circle")));
    ui->removeButton->setIcon(AppIcons::statusIcon(QStringLiteral("trash"), StatusKind::Error));
    ui->checkButton->setIcon(AppIcons::icon(QStringLiteral("check")));
    ui->runButton->setIcon(AppIcons::icon(QStringLiteral("play")));
    const auto treeIcon = AppIcons::icon(QStringLiteral("list-tree"));
    ui->browseVariable->setIcon(treeIcon);
    ui->browseTarget->setIcon(treeIcon);
    connect(ui->browseVariable, &QToolButton::clicked, this, [this] { browseNodes(ui->variables); });
    connect(ui->browseTarget, &QToolButton::clicked, this, [this] { browseNodes(ui->nodeBox); });
    ui->insertButton->setEnabled(false);
    for (const auto &method : methods) {
        if (method.kind != MethodInfo::Kind::Model && method.action != NodeDefinition::MethodAction::Scenario)
            continue;
        const auto reference = MethodScenario::nodeReference(method.nodeId, method.namespaces);
        if (!reference.isEmpty())
            _methods.insert(method.nodeId, { method.displayName, reference });
    }
    for (const auto &script : _scripts)
        ui->scripts->addItem(script.name);

    connect(ui->scripts, &QListWidget::currentRowChanged, this, &ScriptsDialog::select);
    connect(ui->nameEdit, &QLineEdit::textChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->descriptionEdit, &QLineEdit::textChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->enabledCheck, &QCheckBox::toggled, this, &ScriptsDialog::updateDraft);
    connect(ui->triggerBox, &QComboBox::currentIndexChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->intervalSpin, &QSpinBox::valueChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->nodeBox, &QLineEdit::textChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->sourceEdit, &QPlainTextEdit::textChanged, this, &ScriptsDialog::updateDraft);
    connect(ui->addButton, &QPushButton::clicked, this, &ScriptsDialog::add);
    connect(ui->duplicateButton, &QPushButton::clicked, this, &ScriptsDialog::duplicate);
    connect(ui->removeButton, &QPushButton::clicked, this, &ScriptsDialog::remove);
    connect(ui->importButton, &QPushButton::clicked, this, &ScriptsDialog::importFile);
    connect(ui->exportButton, &QPushButton::clicked, this, &ScriptsDialog::exportFile);
    connect(ui->insertButton, &QPushButton::clicked, this, &ScriptsDialog::insertRead);
    connect(ui->checkButton, &QPushButton::clicked, this, &ScriptsDialog::check);
    connect(ui->runButton, &QPushButton::clicked, this, &ScriptsDialog::run);
    connect(ui->buttons, &QDialogButtonBox::accepted, this, &ScriptsDialog::finish);
    connect(ui->buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(ui->buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &ScriptsDialog::apply);
    auto *statusTimer = new QTimer(this);
    statusTimer->setSingleShot(true);
    statusTimer->setInterval(200);
    connect(statusTimer, &QTimer::timeout, this, &ScriptsDialog::refreshStatus);
    connect(controller.addressSpace().scriptManager(), &ScriptManager::activityChanged, this, [statusTimer] {
        if (!statusTimer->isActive())
            statusTimer->start();
    });
    connect(&controller, &ServerController::runningChanged, this, &ScriptsDialog::refreshStatus);
    ui->scripts->setCurrentRow(0);
    refresh();
}

///
/// \brief Releases the generated form.
///
ScriptsDialog::~ScriptsDialog()
{
    delete ui;
}

///
/// \brief Loads the selected draft without treating field initialization as an edit.
///
void ScriptsDialog::select(int row)
{
    QScopedValueRollback<bool> guard(_loading, true);
    const auto script = _scripts.value(row);
    ui->nameEdit->setText(script.name);
    ui->descriptionEdit->setText(script.description);
    ui->enabledCheck->setChecked(script.enabled);
    ui->triggerBox->setCurrentIndex(script.trigger);
    ui->intervalSpin->setValue(script.intervalMs);
    ui->nodeBox->setText(script.nodeId);
    ui->sourceEdit->setPlainText(script.source);
    refresh();
}

///
/// \brief Synchronizes draft fields before the selection can change.
///
void ScriptsDialog::updateDraft()
{
    const int row = ui->scripts->currentRow();
    if (_loading || row < 0)
        return;
    auto &script = _scripts[row];
    const auto source = ui->sourceEdit->toPlainText();
    if (sender() == ui->sourceEdit && source == script.source)
        return;
    script.name = ui->nameEdit->text();
    script.description = ui->descriptionEdit->text();
    script.enabled = ui->enabledCheck->isChecked();
    const auto trigger = static_cast<ScriptDefinition::Trigger>(ui->triggerBox->currentIndex());
    if ((script.trigger == ScriptDefinition::OnCall) != (trigger == ScriptDefinition::OnCall)) {
        const QSignalBlocker blocker(ui->nodeBox);
        ui->nodeBox->clear();
    }
    script.trigger = trigger;
    script.intervalMs = ui->intervalSpin->value();
    script.nodeId = ui->nodeBox->text().trimmed();
    script.source = source;
    ui->scripts->item(row)->setText(script.name);
    modified();
}

///
/// \brief Marks drafts as pending until applied.
///
void ScriptsDialog::modified()
{
    if (!_dirty)
        setWindowTitle(tr("Scripts") + QStringLiteral(" *"));
    _dirty = true;
    refresh();
}

///
/// \brief Shows only fields relevant to the selected trigger.
///
void ScriptsDialog::refresh()
{
    const bool selected = ui->scripts->currentRow() >= 0;
    refreshStatus();
    ui->editor->setEnabled(selected);
    ui->duplicateButton->setEnabled(selected);
    ui->removeButton->setEnabled(selected);
    ui->exportButton->setEnabled(selected);
    ui->intervalSpin->setVisible(ui->triggerBox->currentIndex() == ScriptDefinition::Periodic);
    const bool targeted = ui->triggerBox->currentIndex() >= ScriptDefinition::OnWrite;
    ui->nodeBox->setPlaceholderText(isMethodField(ui->nodeBox) ? tr("Search methods by name or NodeId")
                                                              : tr("Search by name or NodeId"));
    ui->nodeBox->setVisible(targeted);
    ui->browseTarget->setVisible(targeted);
    ui->runButton->setEnabled(ui->triggerBox->currentIndex() == ScriptDefinition::Manual
                              && ui->enabledCheck->isChecked());
}

///
/// \brief Shows per-script activity without changing the layout or reading signal values.
///
void ScriptsDialog::refreshStatus()
{
    const auto statuses = _controller.addressSpace().scriptManager()->statuses();
    QHash<QUuid, bool> applied;
    for (const auto &script : _controller.project().scripts)
        applied.insert(script.id, script.enabled);

    for (int row = 0; row < _scripts.size(); ++row) {
        const auto id = _scripts.at(row).id;
        const auto status = statuses.constFind(id);
        ScriptIndicator indicator;
        if (status != statuses.cend()) {
            indicator = activeIndicator(*status);
            if (status->runs) {
                indicator.text += tr(" · Runs: %1 · Last start: %2")
                    .arg(status->runs).arg(status->lastRun.toString("HH:mm:ss"));
            }
        } else if (!applied.contains(id)) {
            indicator = { StatusKind::Warning, tr("Not applied") };
        } else if (!applied.value(id)) {
            indicator = { StatusKind::Inactive, tr("Disabled") };
        } else {
            indicator = { StatusKind::Inactive, tr("Server stopped") };
        }
        auto *item = ui->scripts->item(row);
        item->setData(ItemRoles::Status, ItemRoles::statusValue(indicator.kind));
        item->setToolTip(indicator.text);
    }
}

///
/// \brief Creates a disabled manual script.
///
void ScriptsDialog::add()
{
    ScriptDefinition script;
    script.name = tr("Script %1").arg(_scripts.size() + 1);
    append(script);
}

///
/// \brief Copies the source and trigger with a fresh identity.
///
void ScriptsDialog::duplicate()
{
    auto script = _scripts.at(ui->scripts->currentRow());
    script.id = QUuid::createUuid();
    script.name = tr("%1 copy").arg(script.name);
    script.enabled = false;
    append(script);
}

///
/// \brief Selects a new draft for immediate editing.
///
void ScriptsDialog::append(ScriptDefinition script)
{
    _scripts.append(script);
    ui->scripts->addItem(script.name);
    ui->scripts->setCurrentRow(_scripts.size() - 1);
    modified();
}

///
/// \brief Keeps the draft and list indices aligned while removing a row.
///
void ScriptsDialog::remove()
{
    const int row = ui->scripts->currentRow();
    const QSignalBlocker blocker(ui->scripts);
    _scripts.removeAt(row);
    delete ui->scripts->takeItem(row);
    ui->scripts->setCurrentRow(qMin(row, int(_scripts.size()) - 1));
    select(ui->scripts->currentRow());
    modified();
}

///
/// \brief Imports source as a disabled draft without retaining the file path.
///
void ScriptsDialog::importFile()
{
    QFile file(QFileDialog::getOpenFileName(this, tr("Import script"), {}, "JavaScript (*.js)"));
    if (file.fileName().isEmpty())
        return;
    if (!file.open(QIODevice::ReadOnly)) {
        MessageDialog::warning(tr("Import script"), file.errorString(), this);
        return;
    }
    const auto bytes = file.readAll();
    if (!bytes.isValidUtf8() || file.error() != QFileDevice::NoError) {
        MessageDialog::warning(tr("Import script"), tr("Cannot read UTF-8 source."), this);
        return;
    }
    ScriptDefinition script;
    script.name = QFileInfo(file).completeBaseName();
    script.source = QString::fromUtf8(bytes);
    append(script);
}

///
/// \brief Exports the selected draft independently of project changes.
///
void ScriptsDialog::exportFile()
{
    const auto path = QFileDialog::getSaveFileName(this, tr("Export script"), "script.js", "JavaScript (*.js)");
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    const auto bytes = ui->sourceEdit->toPlainText().toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        MessageDialog::warning(tr("Export script"), file.errorString(), this);
}

///
/// \brief Discards stale suggestions while typing or switching fields.
/// \param text Current user input.
///
void ScriptsDialog::scheduleSearch(const QString &text)
{
    _searchTimer->stop();
    _nodeCompletion->popup()->hide();
    _nodeCompletion->setWidget(qobject_cast<QLineEdit *>(sender()));
    if (!text.trimmed().isEmpty())
        _searchTimer->start();
}

///
/// \brief Shows suggestions only for the field still being edited.
///
void ScriptsDialog::searchNodes()
{
    auto *field = qobject_cast<QLineEdit *>(_nodeCompletion->widget());
    if (!field || focusWidget() != field || !field->isVisible() || field->text().trimmed().isEmpty())
        return;
    _nodeCompletion->search(targetsFor(field), field->text().trimmed());
    if (_nodeCompletion->completionCount())
        _nodeCompletion->complete();
}

///
/// \brief Distinguishes method bindings from variable reads and write events.
/// \param field Field requesting a target.
///
bool ScriptsDialog::isMethodField(const QLineEdit *field) const
{
    return field == ui->nodeBox && ui->triggerBox->currentIndex() == ScriptDefinition::OnCall;
}

///
/// \brief Shares eligible targets between text completion and tree navigation.
/// \param field Read or event binding field.
///
const ScriptNodes &ScriptsDialog::targetsFor(QLineEdit *field)
{
    if (isMethodField(field))
        return _methods;
    if (!_variables)
        _variables = _controller.addressSpace().scriptVariables();
    return *_variables;
}

///
/// \brief Preserves the current input until the user confirms a target.
/// \param field Destination for the portable reference.
///
void ScriptsDialog::browseNodes(QLineEdit *field)
{
    _searchTimer->stop();
    const auto &targets = targetsFor(field);
    const bool methods = isMethodField(field);
    const auto mode = methods ? ScriptNodeDialog::Mode::Method : ScriptNodeDialog::Mode::Variable;
    auto *picker = new ScriptNodeDialog(_tree, targets, mode, this);
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setWindowTitle(methods ? tr("Select method") : tr("Select variable"));
    picker->selectNode(field->text().trimmed());
    connect(picker, &QDialog::accepted, field, [picker, field] { field->setText(picker->reference()); });
    picker->open();
}

///
/// \brief Quotes node identifiers as JavaScript string literals.
///
void ScriptsDialog::insertRead()
{
    const auto json = QJsonDocument(QJsonArray { ui->variables->text().trimmed() }).toJson(QJsonDocument::Compact);
    ui->sourceEdit->insertPlainText("ua.read(" + QString::fromUtf8(json.mid(1, json.size() - 2)) + ")");
}

///
/// \brief Compiles the selected draft without applying or executing it.
///
void ScriptsDialog::check()
{
    if (checkSyntax(ui->sourceEdit->toPlainText()))
        showInformation(tr("Check syntax"), tr("Syntax OK"));
}

///
/// \brief Reports syntax errors for both explicit checks and draft validation.
/// \param source JavaScript function body.
/// \return Whether the draft compiled successfully.
///
bool ScriptsDialog::checkSyntax(const QString &source)
{
    const auto error = ScriptRuntime::check(source);
    if (!error.isEmpty())
        MessageDialog::warning(tr("Check syntax"), error, this);
    return error.isEmpty();
}

///
/// \brief Shows a result without changing the editor layout.
/// \param title Operation that produced the result.
/// \param message Details for the user.
///
void ScriptsDialog::showInformation(const QString &title, const QString &message)
{
    auto *dialog = new MessageDialog(QStyle::SP_MessageBoxInformation, title, message, {}, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Runs the applied version of a manual script.
///
void ScriptsDialog::run()
{
    if (_dirty) {
        MessageDialog::warning(tr("Run"), tr("Click Apply before running."), this);
        return;
    }
    const auto error = _controller.runScript(_scripts.at(ui->scripts->currentRow()).id);
    refreshStatus();
    if (error.isEmpty())
        showInformation(tr("Run"), tr("Completed. See the event log."));
    else
        MessageDialog::warning(tr("Run"), error, this);
}

///
/// \brief Validates all drafts before replacing any active bindings.
///
bool ScriptsDialog::saveDrafts()
{
    for (int i = 0; i < _scripts.size(); ++i) {
        const auto &script = _scripts.at(i);
        if (script.trigger == ScriptDefinition::OnCall && scriptNodeId(_methods, script.nodeId).isEmpty()) {
            ui->scripts->setCurrentRow(i);
            MessageDialog::warning(tr("Scripts"), tr("Select an available method or enter its NodeId."), this);
            return false;
        }
        if (script.name.trimmed().isEmpty() || (script.trigger >= ScriptDefinition::OnWrite && script.nodeId.isEmpty())) {
            ui->scripts->setCurrentRow(i);
            MessageDialog::warning(tr("Scripts"), tr("Specify a name and a target for node events."), this);
            return false;
        }
        if (script.enabled && !checkSyntax(script.source)) {
            ui->scripts->setCurrentRow(i);
            return false;
        }
    }
    if (_dirty)
        _controller.setScripts(_scripts);
    _dirty = false;
    setWindowTitle(tr("Scripts"));
    refreshStatus();
    return true;
}

///
/// \brief Confirms explicit application while keeping the editor open.
///
void ScriptsDialog::apply()
{
    if (saveDrafts())
        showInformation(windowTitle(), tr("Applied"));
}

///
/// \brief Keeps invalid drafts open for correction.
///
void ScriptsDialog::finish()
{
    if (saveDrafts())
        accept();
}

///
/// \brief Includes the API object in dotted completion prefixes.
///
void ScriptsDialog::complete()
{
    const auto cursor = ui->sourceEdit->textCursor();
    static const QRegularExpression prefix(QStringLiteral(R"([\w.]*$)"));
    const auto text = cursor.block().text().left(cursor.positionInBlock());
    _completion->setCompletionPrefix(prefix.match(text).captured());
    _completion->complete(ui->sourceEdit->cursorRect());
}

///
/// \brief Positions the cursor inside a completed call.
///
void ScriptsDialog::insertCompletion(const QString &text)
{
    auto cursor = ui->sourceEdit->textCursor();
    cursor.insertText(text.mid(_completion->completionPrefix().size()));
    if (text.endsWith("()"))
        cursor.movePosition(QTextCursor::Left);
    ui->sourceEdit->setTextCursor(cursor);
}

///
/// \brief Matches the name field even on platforms with a smaller default list font.
///
void ScriptsDialog::updateListFont()
{
    QFont listFont = ui->nameEdit->font();
    listFont.setPointSizeF(ui->nameEdit->fontInfo().pointSizeF());
    ui->scripts->setFont(listFont);
}

///
/// \brief Matches the UI's lowercase height when the platform's fixed font runs small.
///
void ScriptsDialog::updateEditorFont(bool showZoom)
{
    QFont code = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    const qreal height = QFontMetricsF(code, this).xHeight();
    const qreal target = QFontMetricsF(font(), this).xHeight();
    const qreal scale = height > 0 ? qMax(1.0, target / height) : 1.0;
    const qreal base = qMax(fontInfo().pointSizeF(), QFontInfo(code).pointSizeF() * scale);
    const qreal size = qBound(qMin(8.0, base), base + _zoomOffset, qMax(48.0, base));
    _zoomOffset = size - base;
    code.setPointSizeF(size);
    ui->sourceEdit->setFont(code);
    _zoomOverlay->setFont(font());
    _zoomOverlay->setText(QString::number(qRound(100 * size / base)) + '%');
    _zoomOverlay->adjustSize();
    if (showZoom) {
        positionZoomOverlay();
        _zoomOverlay->show();
        _zoomOverlay->raise();
        _zoomTimer->start(1000);
    }
}

///
/// \brief Keeps the indicator inside the editor when scroll bars or splitter sizes change.
///
void ScriptsDialog::positionZoomOverlay()
{
    const QRect area = ui->sourceEdit->viewport()->geometry();
    _zoomOverlay->move(qMax(area.left(), area.right() - _zoomOverlay->width() - 7), area.top() + 8);
}

///
/// \brief Follows changes to the platform or application font while editing.
///
void ScriptsDialog::changeEvent(QEvent *event)
{
    AppBaseDialog::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateListFont();
        updateEditorFont();
    }
}

///
/// \brief Accumulates partial wheel steps and trackpad movement without zooming the rest of the dialog.
///
bool ScriptsDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && watched == ui->sourceEdit->viewport() && _zoomOverlay->isVisible())
        positionZoomOverlay();
    if (event->type() != QEvent::Wheel || watched != ui->sourceEdit->viewport())
        return AppBaseDialog::eventFilter(watched, event);

    auto *wheel = static_cast<QWheelEvent *>(event);
    // Qt maps ControlModifier to Command on macOS.
    if (wheel->modifiers() != Qt::ControlModifier) {
        _wheelRemainder = 0;
        return AppBaseDialog::eventFilter(watched, event);
    }
    if (wheel->phase() == Qt::ScrollBegin || wheel->phase() == Qt::ScrollEnd)
        _wheelRemainder = 0;
    if (wheel->phase() != Qt::ScrollMomentum) {
        constexpr int anglePerStep = 120;
        constexpr int pixelsPerStep = 40;
        const int pixels = wheel->pixelDelta().y();
        const int delta = pixels ? pixels * anglePerStep / pixelsPerStep : wheel->angleDelta().y();
        _wheelRemainder += delta;
        const int steps = _wheelRemainder / anglePerStep;
        _wheelRemainder %= anglePerStep;
        if (steps) {
            _zoomOffset += steps;
            updateEditorFont(true);
        }
    }
    wheel->accept();
    return true;
}

///
/// \brief Restores the platform-adjusted font and discards partial scroll steps.
///
void ScriptsDialog::resetZoom()
{
    _zoomOffset = 0;
    _wheelRemainder = 0;
    updateEditorFont(true);
}
