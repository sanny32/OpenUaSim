// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file mainwindow.cpp
/// \brief Implements the main application window.
///

#include <memory>
#include <optional>
#include <utility>

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QDesktopServices>
#include <QUrl>
#include <QPushButton>
#include <QThread>
#include <QTimer>

#include "addnodedialog.h"
#include "aboutdialog.h"
#include "opcuainfodialog.h"
#include "alarmdialog.h"
#include "appicons.h"
#include "applanguage.h"
#include "appstyle.h"
#include "apptheme.h"
#include "certificateactions.h"
#include "messagedialog.h"
#include "data/serversnapshot.h"
#include "logexport.h"
#include "logmodel.h"
#include "mainstatusbarwidget.h"
#include "mainwindow.h"
#include "modelactions.h"
#include "project/projectdocument.h"
#include "project/projectfile.h"
#include "project/projectnodes.h"
#include "renamenodedialog.h"
#include "recentdirectories.h"
#include "server/servercontroller.h"
#include "server/serverlaunch.h"
#include "scriptsdialog.h"
#include "serversettingsdialog.h"
#include "settingsstore.h"
#include "subscriptionsdialog.h"
#include "ui_mainwindow.h"
#include "usersdialog.h"
#include "updatechecker.h"
#include "viewsetup.h"
#include "widgetlayout.h"

namespace {

constexpr double kEventLogShare = 0.20;
constexpr int kPageShortcutCount = 9;
constexpr int kStatusRefreshMs = 1000;

///
/// \brief Returns where a project file dialog starts.
/// \param fileName File of the served project; empty for a project never saved.
/// \return The project file, else the directory a project was picked from last.
///
QString projectDialogPath(const QString &fileName)
{
    return fileName.isEmpty() ? RecentDirectories::directory(RecentDirectories::Purpose::Project) : fileName;
}

}

///
/// \brief Owns the project for the lifetime of the window.
///
class MainWindow::Startup final : public QThread
{
public:
    using QThread::QThread;

    // QUaServer's unparented iteration timer must be created on the thread that starts the server.
    ServerController controller;
    ProjectDocument document{ &controller };
    std::optional<ServerSnapshot> snapshot;
    QString fileName;
    QString error;

    ///
    /// \brief Give the worker exclusive access until the first snapshot is complete.
    /// \param path Explicit project path, or empty to restore the previous session.
    ///
    void load(const QString &path)
    {
        fileName = path;
        controller.addressSpace().setIconImages(&AppIcons::imagePng);
        controller.transferToThread(this);
        document.moveToThread(this);
        start();
    }

private:
    ///
    /// \brief Prepare the first snapshot before transferring the stopped server to the GUI.
    ///
    void run() override
    {
        if (fileName.isEmpty())
            document.openLast();
        else if (!document.open(fileName, &error))
            document.newProject();
        controller.ensureServerCertificate();
        snapshot = controller.snapshot();
        document.moveToThread(thread());
        controller.transferToThread(thread());
    }
};

///
/// \brief Builds the window.
/// \param theme Theme manager driven by the theme menu; null hides the theme button.
/// \param parent Parent widget.
///
MainWindow::MainWindow(AppTheme *theme, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , _statusWidget(new MainStatusBarWidget(this))
    , _logModel(new LogModel(this))
    , _theme(theme)
    , _statusTimer(new QTimer(this))
{
    ui->setupUi(this);
    setWindowTitle(QStringLiteral(APP_NAME));
    ui->statusBar->addWidget(_statusWidget, 1);

    setupIcons();
    setupActions();
    setupUpdateChecker();
    setupViewMenu();
    setupThemeMenu();
    setupLanguageMenu();

    ui->eventLog->setLogModel(_logModel);
    ui->logPage->setLogModel(_logModel);

    connect(ui->tabWidget, &QTabWidget::currentChanged, this, &MainWindow::handleTabChange);
    connect(_logModel, &LogModel::modelReset, this, &MainWindow::updateStatusBarNote);
    connect(_logModel, &LogModel::rowsInserted, this, &MainWindow::updateStatusBarNote);
    connect(ui->logPage, &LogPage::exportRequested, this, &MainWindow::exportLog);
    connect(ui->sessionsPage, &SessionsPage::subscriptionsRequested, this, &MainWindow::showSubscriptions);
    handleTabChange(ui->tabWidget->currentIndex());
    connect(ui->menuFile, &QMenu::aboutToShow, this, &MainWindow::updateRecentProjects);
    restoreSettings();
}

///
/// \brief Restores window geometry and navigation before the first layout.
///
void MainWindow::restoreSettings()
{
    SettingsStore settings;
    settings.beginGroup(QStringLiteral("ui/mainWindow"));
    restoreGeometry(settings.value(QStringLiteral("geometry")).toByteArray());
    restoreState(settings.value(QStringLiteral("state")).toByteArray());
    ui->actionEventLog->setChecked(settings.value(QStringLiteral("eventLogVisible"), true).toBool());
    const QString page = settings.value(QStringLiteral("currentPage")).toString();
    for (int i = 0; i < ui->tabWidget->count(); ++i) {
        if (ui->tabWidget->widget(i)->objectName() == page) {
            ui->tabWidget->setCurrentIndex(i);
            break;
        }
    }
}

///
/// \brief Persists the layout only after closing has been accepted.
///
void MainWindow::saveSettings()
{
    SettingsStore settings;
    settings.beginGroup(QStringLiteral("ui/mainWindow"));
    settings.setValue(QStringLiteral("geometry"), saveGeometry());
    settings.setValue(QStringLiteral("state"), saveState());
    settings.setValue(QStringLiteral("eventLogVisible"), ui->actionEventLog->isChecked());
    settings.setValue(QStringLiteral("currentPage"), ui->tabWidget->currentWidget()->objectName());
    WidgetLayout::save(*this, settings);
    settings.sync();
}

///
/// \brief Destroys the window.
///
MainWindow::~MainWindow()
{
    if (_document)
        _document->disconnect(this);
    if (_startup) {
        _startup->wait();
        // Stopping the owned server emits log and session updates during widget destruction.
        _startup->controller.disconnect(this);
    }
    delete ui;
}

///
/// \brief Loads the requested or last project in the background after the window is shown.
///
void MainWindow::loadStartupProject()
{
    if (_busy || _startup || _controller || _document)
        return;
    setProgress(tr("Loading project…"), false);
    QTimer::singleShot(0, this, &MainWindow::beginStartup);
}

///
/// \brief Opens a shell request once the document is available and idle.
/// \param fileName Project path, or empty when launched without a document.
///
void MainWindow::requestProject(const QString &fileName)
{
    if (fileName.isEmpty())
        return;
    _pendingProject = fileName;
    if (_document && !_busy)
        QTimer::singleShot(0, this, &MainWindow::openPendingProject);
}

///
/// \brief Resolves unsaved changes before replacing the active document.
/// \return True when the requested file became the active document.
///
bool MainWindow::openPendingProject()
{
    if (_busy || _pendingProject.isEmpty() || !_document)
        return false;
    if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
        connect(dialog, &QDialog::finished, this, &MainWindow::openPendingProject,
                Qt::ConnectionType(Qt::SingleShotConnection | Qt::QueuedConnection));
        return false;
    }
    const QString path = std::exchange(_pendingProject, QString());
    if (!confirmDiscardChanges())
        return false;
    _openingPath = path;
    openProjectFile(path);
    return true;
}

///
/// \brief Keep the status bar interactive while the worker has exclusive access to the server.
///
void MainWindow::setProgress(const QString &text, bool cancellable)
{
    _busy = !text.isEmpty();
    ui->menuBar->setEnabled(!_busy);
    ui->centralWidget->setEnabled(!_busy);
    _statusWidget->setProgress(text, cancellable);
    if (_document && !_busy && !_pendingProject.isEmpty())
        QTimer::singleShot(0, this, &MainWindow::openPendingProject);
}

///
/// \brief Defer server construction until the window enters the event loop.
///
void MainWindow::beginStartup()
{
    _startup = new Startup(this);
    connect(_startup, &QThread::finished, this, &MainWindow::finishStartup, Qt::QueuedConnection);
    _startup->load(std::exchange(_pendingProject, QString()));
}

///
/// \brief Bind the prepared project before restoring the saved server state.
///
void MainWindow::finishStartup()
{
    _startup->wait();
    setController(&_startup->controller);
    _startup->snapshot.reset();
    setProgress({}, false);
    setDocument(&_startup->document);
    if (!_pendingProject.isEmpty()) {
        _restoreServerAfterOpen = true;
        if (!openPendingProject())
            _restoreServerAfterOpen = false;
        return;
    }
    if (!_startup->error.isEmpty()) {
        showError(tr("Project not opened"), _startup->error);
        return;
    }
    if (!_startup->fileName.isEmpty())
        RecentDirectories::remember(RecentDirectories::Purpose::Project, _startup->fileName);
    ServerLaunch::restore(*_controller);
}

///
/// \brief Shows a server state on every page.
/// \param snapshot Server state to show.
///
void MainWindow::setSnapshot(const ServerSnapshot &snapshot)
{
    applyStatus(snapshot.status);
    ui->objectsPage->setAddressSpace(snapshot.addressSpace, snapshot.variables, snapshot.methods);
    ui->typesPage->setTypes(snapshot.types);
    ui->namespacesPage->setNamespaces(snapshot.namespaces);
    _types = snapshot.types;
    _namespaces.clear();
    for (const NamespaceInfo &info : snapshot.namespaces)
        _namespaces.append(info.uri);
    ui->endpointsPage->setEndpoints(snapshot.endpoints);
    ui->certificatesPage->setCertificates(snapshot.certificates);
    ui->sessionsPage->setSessions(snapshot.sessions);
    _logModel->setItems(snapshot.log);
}

///
/// \brief Binds the window to the server it controls and shows its state.
/// \param controller Controller serving the project; must outlive the window.
///
void MainWindow::setController(ServerController *controller)
{
    _controller = controller;
    connect(ui->actionStartServer, &QAction::triggered, this, &MainWindow::startServer);
    connect(ui->actionStopServer, &QAction::triggered, this, &MainWindow::stopServer);
    connect(ui->actionRestartServer, &QAction::triggered, controller, &ServerController::restart);

    connect(controller, &ServerController::projectChanged, this, &MainWindow::reloadSnapshot);
    connect(controller, &ServerController::projectChanged, this, &MainWindow::updateScriptMenu);
    connect(controller, &ServerController::scriptsChanged, this, &MainWindow::updateScriptMenu);
    connect(controller, &ServerController::runningChanged, this, &MainWindow::updateScriptButton);
    connect(controller, &ServerController::runningChanged, this, &MainWindow::refreshStatus);
    connect(controller, &ServerController::sessionsChanged, this, &MainWindow::refreshSessions);
    connect(controller, &ServerController::valuesChanged, ui->objectsPage, &ObjectsPage::updateValues);
    connect(controller, &ServerController::logAppended, this, &MainWindow::appendLog);
    connect(controller, &ServerController::logCleared, this, &MainWindow::clearLog);
    connect(controller, &ServerController::startFailed, this, &MainWindow::showStartFailure);
    connect(controller, &ServerController::startWarning, this, &MainWindow::showStartWarning);
    connect(controller, &ServerController::variableChanged, ui->objectsPage, &ObjectsPage::updateVariable);
    connect(controller, &ServerController::variableQualityChanged, ui->objectsPage, &ObjectsPage::updateQuality);
    connect(ui->objectsPage, &ObjectsPage::variableChangeRequested, this, &MainWindow::applyVariableChange);
    connect(ui->objectsPage, &ObjectsPage::alarmEditRequested, this, &MainWindow::showAlarmDialog);
    connect(controller, &ServerController::methodChanged, ui->objectsPage, &ObjectsPage::updateMethod);
    connect(ui->objectsPage, &ObjectsPage::methodChangeRequested, this, &MainWindow::applyMethodChange);
    connect(ui->objectsPage, &ObjectsPage::currentNodeChanged, this, &MainWindow::updateNodeActions);
    connect(ui->actionAddNode, &QAction::triggered, this, &MainWindow::showAddNodeDialog);
    connect(ui->actionRenameNode, &QAction::triggered, this, &MainWindow::showRenameDialog);
    connect(ui->actionDuplicateNode, &QAction::triggered, this, &MainWindow::duplicateNode);
    connect(ui->actionCopyNode, &QAction::triggered, this, &MainWindow::copyNode);
    connect(ui->actionPasteNode, &QAction::triggered, this, &MainWindow::pasteNode);
    connect(ui->actionDeleteNode, &QAction::triggered, this, &MainWindow::confirmDeleteNode);
    // Let the native menu finish tracking before presenting the editor.
    connect(ui->actionScripts, &QAction::triggered, this, &MainWindow::showScriptsDialog, Qt::QueuedConnection);
    updateScriptMenu();
    connect(ui->actionServerSettings, &QAction::triggered, this, &MainWindow::showServerSettingsDialog);
    connect(ui->actionUserAccounts, &QAction::triggered, this, &MainWindow::showUsersDialog);
    _certificateActions = new CertificateActions(*controller, ui->certificatesPage, this);
    _modelActions = new ModelActions(*controller, ui->namespacesPage, this);
    connect(_modelActions, &ModelActions::importProgress, this, &MainWindow::setProgress);
    connect(_statusWidget, &MainStatusBarWidget::cancelRequested, _modelActions, &ModelActions::cancelImport);
    connect(ui->actionImportModel, &QAction::triggered, _modelActions, &ModelActions::importModel);
    connect(ui->actionExportModel, &QAction::triggered, _modelActions, &ModelActions::exportModel);
    connect(ui->endpointsPage, &EndpointsPage::endpointsChangeRequested, this, &MainWindow::applyEndpoints);
    connect(ui->endpointsPage, &EndpointsPage::usersEditRequested, this, &MainWindow::showUsersDialog);
    connect(controller, &ServerController::endpointsChanged, this, &MainWindow::reloadEndpoints);
    connect(&controller->pki(), &PkiService::restartRequired, this, &MainWindow::offerRestart);

    _statusTimer->setInterval(kStatusRefreshMs);
    connect(_statusTimer, &QTimer::timeout, this, &MainWindow::refreshStatus);
    _statusTimer->start();
    if (_startup && _startup->snapshot)
        setSnapshot(*_startup->snapshot);
    else
        reloadSnapshot();
    updateNodeActions();
}

///
/// \brief Returns the log shared by the event log panel and the log page.
/// \return Server log model.
///
LogModel *MainWindow::logModel() const
{
    return _logModel;
}

///
/// \brief Returns the actions of the Certificates page.
/// \return Actions created by setController(), or null before.
///
CertificateActions *MainWindow::certificateActions() const
{
    return _certificateActions;
}

///
/// \brief Returns the actions on NodeSet2 models.
/// \return Actions created by setController(), or null before.
///
ModelActions *MainWindow::modelActions() const
{
    return _modelActions;
}

///
/// \brief Binds the File menu to the project document and shows its name in the title.
/// \param document Document of the served project; must outlive the window.
///
void MainWindow::setDocument(ProjectDocument *document)
{
    _document = document;
    connect(ui->actionNewProject, &QAction::triggered, this, &MainWindow::newProject);
    connect(ui->actionOpenProject, &QAction::triggered, this, &MainWindow::openProject);
    connect(ui->actionSaveProject, &QAction::triggered, this, &MainWindow::saveProject);
    connect(ui->actionSaveProjectAs, &QAction::triggered, this, &MainWindow::saveProjectAs);
    connect(document, &ProjectDocument::fileNameChanged, this, &MainWindow::updateWindowTitle);
    connect(document, &ProjectDocument::modifiedChanged, this, &MainWindow::updateWindowTitle);
    connect(document, &ProjectDocument::openFinished, this, &MainWindow::finishOpenProject);
    updateWindowTitle();
}

///
/// \brief Refreshes the history when File opens so other windows' changes are visible.
///
void MainWindow::updateRecentProjects()
{
    ui->menuRecent->clear();
    const auto files = ProjectDocument::recentFiles();
    ui->menuRecent->setEnabled(_document && !files.isEmpty());
    for (const auto &path : files) {
        const auto label = QDir::toNativeSeparators(path).replace("&", "&&");
        ui->menuRecent->addAction(label, this, [this, path] { requestProject(path); });
    }
}

///
/// \brief Serves a project file in the background, reporting a file that cannot be read.
/// \param fileName File to open.
///
void MainWindow::openProjectFile(const QString &fileName)
{
    if (_busy || !_document)
        return;
    _openingProject = true;
    setProgress(tr("Loading project…"), false);
    _statusWidget->repaint();
    _document->openAsync(fileName);
}

///
/// \brief Unlocks the window after a background open and reports any read error.
///
void MainWindow::finishOpenProject(const QString &error)
{
    if (!_openingProject)
        return;
    _openingProject = false;
    const bool restoreServer = std::exchange(_restoreServerAfterOpen, false);
    const QString openedPath = std::exchange(_openingPath, QString());
    setProgress({}, false);
    if (!error.isEmpty()) {
        showError(tr("Project not opened"), error);
        return;
    }
    if (!openedPath.isEmpty())
        RecentDirectories::remember(RecentDirectories::Purpose::Project, openedPath);
    if (restoreServer && _controller)
        ServerLaunch::restore(*_controller);
}

///
/// \brief Saves the project to a file, reporting a file that cannot be written.
/// \param fileName Target path.
/// \return True when the file was written.
///
bool MainWindow::saveProjectTo(const QString &fileName)
{
    QString error;
    if (_document && _document->saveAs(fileName, &error))
        return true;
    showError(tr("Project not saved"), error);
    return false;
}

///
/// \brief Asks whether unsaved changes may be dropped, offering to save them first.
/// \return True when nothing is unsaved, the changes were saved or the user discards them.
///
bool MainWindow::confirmDiscardChanges()
{
    if (!_document || !_document->isModified())
        return true;
    const std::unique_ptr<MessageDialog> dialog(MessageDialog::confirmation(
        tr("Unsaved Changes"), tr("Save the changes to '%1'?").arg(_document->displayName()),
        tr("Your changes will be lost if you don't save them."), tr("Save"), this));
    dialog->setAlternative(tr("Don't Save"));
    dialog->setActionDefault();
    const int answer = dialog->exec();
    if (answer == QDialog::Accepted)
        return saveProject();
    return answer == MessageDialog::Alternative;
}

///
/// \brief Writes log entries to a CSV file, reporting a file that cannot be written.
/// \param fileName Target path.
/// \param entries Entries to write.
/// \return True when the file was written.
///
bool MainWindow::exportLogTo(const QString &fileName, const QList<LogEntry> &entries)
{
    QString error;
    if (LogExport::write(fileName, entries, &error))
        return true;
    showError(tr("Log not exported"), error);
    return false;
}

///
/// \brief Keeps the window open when the user cancels dropping unsaved changes.
/// \param event Close event.
///
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (_busy && !_openingProject && _modelActions) {
        _modelActions->cancelImport();
        event->ignore();
        return;
    }
    if (_openingProject || confirmDiscardChanges()) {
        QMainWindow::closeEvent(event);
        if (event->isAccepted())
            saveSettings();
    } else
        event->ignore();
}

///
/// \brief Applies default panel sizes and restores the saved layout on the first show.
/// \param event Show event.
///
void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (_contentSplitApplied)
        return;
    _contentSplitApplied = true;

    // Sizes are only known once the window is laid out; the pages' minimum height still wins.
    const QList<int> sizes = ui->contentSplitter->sizes();
    const int total = sizes.value(0) + sizes.value(1);
    const int log = ui->eventLog->heightForWholeRows(qRound(total * kEventLogShare));
    ui->contentSplitter->setSizes({ total - log, log });
    SettingsStore settings;
    settings.beginGroup(QStringLiteral("ui/mainWindow"));
    WidgetLayout::restore(*this, settings);
}

///
/// \brief Gives the toolbar buttons and the menu actions their icons.
///
void MainWindow::setupIcons()
{
    const QIcon play = AppIcons::icon(QStringLiteral("play"));
    const QIcon stop = AppIcons::icon(QStringLiteral("stop"));
    const QIcon addNode = AppIcons::icon(QStringLiteral("add-circle"));
    const QIcon importModel = AppIcons::icon(QStringLiteral("import"));
    const QIcon save = AppIcons::icon(QStringLiteral("save"));

    ui->startButton->setIcon(play);
    ui->actionStartServer->setIcon(play);
    ui->stopButton->setIcon(stop);
    ui->runScriptButton->setIcon(play);
    ui->actionRunScript->setIcon(play);
    ui->actionStopServer->setIcon(stop);
    ui->addNodeButton->setIcon(addNode);
    ui->actionAddNode->setIcon(addNode);
    ui->importModelButton->setIcon(importModel);
    ui->actionImportModel->setIcon(importModel);
    ui->saveButton->setIcon(save);
    ui->actionSaveProject->setIcon(save);
    ui->actionExportModel->setIcon(AppIcons::icon(QStringLiteral("upload")));
    ui->themeButton->setIcon(AppIcons::icon(QStringLiteral("theme")));
    ViewSetup::addCopyAction(ui->endpointEdit);
}

///
/// \brief Routes the toolbar buttons through the menu actions and wires the window-level actions.
///
void MainWindow::setupActions()
{
    connect(ui->startButton, &QPushButton::clicked, ui->actionStartServer, &QAction::trigger);
    connect(ui->stopButton, &QPushButton::clicked, ui->actionStopServer, &QAction::trigger);
    auto *scriptMenu = new QMenu(ui->runScriptButton);
    scriptMenu->setToolTipsVisible(true);
    ui->runScriptButton->setMenu(scriptMenu);
    connect(scriptMenu, &QMenu::triggered, this, &MainWindow::runManualScript);
    connect(ui->runScriptButton, &QToolButton::clicked, ui->actionRunScript, &QAction::trigger);
    connect(ui->actionRunScript, &QAction::triggered, this, &MainWindow::runSelectedScript);
    connect(ui->addNodeButton, &QPushButton::clicked, ui->actionAddNode, &QAction::trigger);
    connect(ui->importModelButton, &QPushButton::clicked, ui->actionImportModel, &QAction::trigger);
    connect(ui->saveButton, &QPushButton::clicked, ui->actionSaveProject, &QAction::trigger);
    connect(ui->actionStartServer, &QAction::enabledChanged, ui->startButton, &QWidget::setEnabled);
    connect(ui->actionStopServer, &QAction::enabledChanged, ui->stopButton, &QWidget::setEnabled);

    const QList<QAction *> nodeActions = { ui->actionAddNode, ui->actionRenameNode, ui->actionDuplicateNode,
                                           ui->actionCopyNode, ui->actionPasteNode, ui->actionDeleteNode };
    ui->objectsPage->setTreeActions(nodeActions);
    ui->objectsPage->addActions({ ui->actionDuplicateNode, ui->actionCopyNode, ui->actionPasteNode });
    for (QAction *action : nodeActions.mid(1))
        action->setEnabled(false);
    ui->actionRestoreServerState->setChecked(ServerLaunch::isRestoreEnabled());
    connect(ui->actionRestoreServerState, &QAction::toggled, this, &ServerLaunch::setRestoreEnabled);
    connect(ui->actionEventLog, &QAction::toggled, this, &MainWindow::updateEventLogVisibility);
    connect(ui->eventLog, &EventLogWidget::closeRequested, this, &MainWindow::hideEventLog);
    connect(ui->actionExit, &QAction::triggered, this, &QWidget::close);
    connect(ui->actionOpcUaInfo, &QAction::triggered, this, &MainWindow::showOpcUaInfo);
    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::showAbout);
    connect(ui->actionAboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

///
/// \brief Lists the pages at the top of the View menu, with Ctrl+digit shortcuts.
///
void MainWindow::setupViewMenu()
{
    _pageActions = new QActionGroup(this);
    QAction *before = ui->menuView->actions().value(0);
    for (int index = 0; index < ui->tabWidget->count(); ++index) {
        auto *action = new QAction(ui->tabWidget->tabText(index), _pageActions);
        action->setCheckable(true);
        action->setData(index);
        if (index < kPageShortcutCount)
            action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + index)));
        ui->menuView->insertAction(before, action);
    }
    connect(_pageActions, &QActionGroup::triggered, this, &MainWindow::selectPage);
}

///
/// \brief Shows the page a View menu action stands for.
/// \param action Triggered page action.
///
void MainWindow::selectPage(QAction *action)
{
    ui->tabWidget->setCurrentIndex(action->data().toInt());
}

///
/// \brief Shows the application name, version and purpose.
///
void MainWindow::showAbout()
{
    auto *dialog = new AboutDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Shares the System/Light/Dark menu between View > Theme and the theme button.
///
void MainWindow::setupThemeMenu()
{
    if (!_theme) {
        ui->themeButton->hide();
        ui->menuTheme->menuAction()->setVisible(false);
        return;
    }

    auto *group = new QActionGroup(this);
    for (QAction *action : { ui->actionThemeSystem, ui->actionThemeLight, ui->actionThemeDark })
        group->addAction(action);
    ui->themeButton->setMenu(ui->menuTheme);
    syncThemeActions();
    connect(group, &QActionGroup::triggered, this, &MainWindow::selectTheme);
}

///
/// \brief Checks the menu action matching the theme preference.
///
void MainWindow::syncThemeActions()
{
    switch (_theme->mode()) {
    case AppTheme::Mode::System: ui->actionThemeSystem->setChecked(true); break;
    case AppTheme::Mode::Light:  ui->actionThemeLight->setChecked(true); break;
    case AppTheme::Mode::Dark:   ui->actionThemeDark->setChecked(true); break;
    }
}

///
/// \brief Applies the theme picked from the menu.
/// \param action Triggered menu action.
///
void MainWindow::selectTheme(QAction *action)
{
    if (action == ui->actionThemeLight)
        _theme->setMode(AppTheme::Mode::Light);
    else if (action == ui->actionThemeDark)
        _theme->setMode(AppTheme::Mode::Dark);
    else
        _theme->setMode(AppTheme::Mode::System);
}

///
/// \brief Groups the language actions and checks the saved preference.
///
void MainWindow::setupLanguageMenu()
{
    auto *group = new QActionGroup(this);
    const QList<QPair<QAction *, AppLanguage::Language>> actions = {
        { ui->actionLanguageSystem, AppLanguage::Language::System },
        { ui->actionLanguageEnglish, AppLanguage::Language::English },
        { ui->actionLanguageRussian, AppLanguage::Language::Russian },
    };
    const AppLanguage::Language saved = AppLanguage::saved();
    for (const auto &[action, language] : actions) {
        action->setData(int(language));
        action->setChecked(language == saved);
        group->addAction(action);
    }
    connect(group, &QActionGroup::triggered, this, &MainWindow::selectLanguage);
}

///
/// \brief Saves the chosen language and switches the interface to it at once.
/// \param action Triggered language action.
///
void MainWindow::selectLanguage(QAction *action)
{
    const auto language = AppLanguage::Language(action->data().toInt());
    AppLanguage::save(language);
    AppLanguage::apply(*QCoreApplication::instance(), language);
}

///
/// \brief Retranslates the window when the application language changes.
/// \param event Change event.
///
void MainWindow::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslate();
    QMainWindow::changeEvent(event);
}

///
/// \brief Reapplies the translated texts of the window; the pages retranslate themselves.
///
void MainWindow::retranslate()
{
    ui->retranslateUi(this);
    updateScriptButton();
    const QList<QAction *> pageActions = _pageActions->actions();
    for (QAction *action : pageActions)
        action->setText(ui->tabWidget->tabText(action->data().toInt()));
    if (_document)
        updateWindowTitle();
    else
        setWindowTitle(QStringLiteral(APP_NAME));
    updateStatusBarNote();
    // The pages retranslate after this window, so texts computed from the server state come last.
    QMetaObject::invokeMethod(this, &MainWindow::reloadSnapshot, Qt::QueuedConnection);
}

///
/// \brief Checks the page in the View menu and adapts the event log panel and the status bar note.
/// \param index Index of the shown tab.
///
void MainWindow::handleTabChange(int index)
{
    if (QAction *action = _pageActions->actions().value(index))
        action->setChecked(true);
    updateEventLogVisibility();
    updateStatusBarNote();
}

///
/// \brief Shows the event log panel when it is switched on, except on the log page that already lists the log.
///
void MainWindow::updateEventLogVisibility()
{
    const bool onLogPage = ui->tabWidget->currentWidget() == ui->logPage;
    ui->actionEventLog->setEnabled(!onLogPage);
    ui->eventLog->setVisible(ui->actionEventLog->isChecked() && !onLogPage);
}

///
/// \brief Switches the event log off through its menu action so the menu stays in sync.
///
void MainWindow::hideEventLog()
{
    ui->actionEventLog->setChecked(false);
}

///
/// \brief Shows the log size on the log page and clears the note elsewhere.
///
void MainWindow::updateStatusBarNote()
{
    const bool onLogPage = ui->tabWidget->currentWidget() == ui->logPage;
    _statusWidget->setTrailingText(onLogPage ? tr("Log entries: %1").arg(_logModel->rowCount()) : QString());
}

///
/// \brief Shows a server summary in the toolbar, the status page and the status bar.
/// \param status Server summary.
///
void MainWindow::applyStatus(const ServerStatus &status)
{
    // setText() drops the selection, and the status refreshes every second.
    if (ui->endpointEdit->text() != status.primaryEndpoint)
        ui->endpointEdit->setText(status.primaryEndpoint);
    ui->actionStartServer->setEnabled(!status.running);
    ui->actionStopServer->setEnabled(status.running);
    ui->actionRestartServer->setEnabled(status.running);
    _statusWidget->setServerStatus(status);
    ui->statusPage->setStatus(status);
}

///
/// \brief Preserves the last selection by ID across renames and project edits.
///
void MainWindow::updateScriptMenu()
{
    auto *menu = ui->runScriptButton->menu();
    menu->clear();
    for (const auto &script : _controller->project().scripts) {
        if (!script.enabled || script.trigger != ScriptDefinition::Manual)
            continue;
        auto *action = menu->addAction(ui->runScriptButton->icon(), QString(script.name).replace("&", "&&"));
        action->setData(script.id);
        action->setToolTip(script.description);
        if (script.id == _lastScript)
            menu->setDefaultAction(action);
    }
    if (!menu->defaultAction())
        _lastScript = {};
    if (menu->actions().size() == 1)
        menu->setDefaultAction(menu->actions().first());
    if (!menu->isEmpty())
        menu->addSeparator();
    menu->addAction(ui->actionScripts);
    updateScriptButton();
}

///
/// \brief Keeps the repeat shortcut and toolbar label independent of script name length.
///
void MainWindow::updateScriptButton()
{
    auto *button = ui->runScriptButton;
    auto *menu = button->menu();
    const bool available = _controller && !_runningScript;
    const bool canRun = available && _controller->isRunning() && menu->actions().size() > 1;
    ui->actionRunScript->setEnabled(canRun);
    button->setEnabled(available);
    button->setProperty(AppStyle::menuOnlyProperty, available && !canRun);
    button->update();
    for (QAction *action : menu->actions()) {
        if (action != ui->actionScripts && !action->isSeparator())
            action->setEnabled(canRun);
    }
    const auto *selected = menu->defaultAction();
    button->setToolTip(canRun ? (selected ? tr("Run %1 (F6)").arg(QString(selected->text()).replace("&&", "&"))
                                          : tr("Choose a script to run (F6)"))
                              : ui->actionScripts->text());
}

///
/// \brief Requires an explicit choice when several scripts are available for the first run.
///
void MainWindow::runSelectedScript()
{
    if (!ui->actionRunScript->isEnabled())
        return;
    auto *button = ui->runScriptButton;
    if (auto *action = button->menu()->defaultAction())
        runManualScript(action);
    else
        button->menu()->popup(button->mapToGlobal(QPoint(0, button->height())));
}

///
/// \brief Runs the saved manual binding and leaves its diagnostics in the event log.
///
void MainWindow::runManualScript(QAction *action)
{
    if (action == ui->actionScripts || !ui->actionRunScript->isEnabled() || _runningScript)
        return;
    _lastScript = action->data().toUuid();
    ui->runScriptButton->menu()->setDefaultAction(action);
    _runningScript = true;
    updateScriptButton();
    _controller->runScript(_lastScript);
    _runningScript = false;
    updateScriptButton();
}

///
/// \brief Shows the controller's current server summary, e.g. to advance the uptime.
///
void MainWindow::refreshStatus()
{
    if (_controller)
        applyStatus(_controller->status());
}

///
/// \brief Shows the controller's whole state on every page.
///
void MainWindow::reloadSnapshot()
{
    if (_controller)
        setSnapshot(_controller->snapshot());
}

///
/// \brief Appends a server log entry to the log page and the event log.
/// \param entry New entry.
///
void MainWindow::appendLog(const LogEntry &entry)
{
    _logModel->appendItems({ entry }, ServerController::kLogLimit);
}

///
/// \brief Empties the event log views when a new project replaces the current one.
///
void MainWindow::clearLog()
{
    _logModel->setItems({});
}

///
/// \brief Shows the current sessions and the connected client count.
///
void MainWindow::refreshSessions()
{
    if (!_controller)
        return;
    ui->sessionsPage->setSessions(_controller->sessions());
    refreshStatus();
}

///
/// \brief Starts the server and remembers whether it runs, for the next application run.
///
void MainWindow::startServer()
{
    ServerLaunch::remember(_controller->start());
}

///
/// \brief Stops the server and remembers to leave it stopped on the next application run.
///
void MainWindow::stopServer()
{
    _controller->stop();
    ServerLaunch::remember(false);
}

///
/// \brief Tells the user why the server did not start, without blocking the event loop.
/// \param reason Explanation from the server.
///
void MainWindow::showStartFailure(const QString &reason)
{
    showError(tr("Server not started"), reason);
}

///
/// \brief Tells the user that the server started with less than configured, without blocking the event loop.
/// \param reason Explanation from the server.
///
void MainWindow::showStartWarning(const QString &reason)
{
    showError(tr("Secure endpoints not offered"), reason);
}

///
/// \brief Shows a warning without blocking the event loop.
/// \param title Window title.
/// \param text Message.
///
void MainWindow::showError(const QString &title, const QString &text)
{
    MessageDialog::warning(title, text, this);
}

///
/// \brief Opens the Add Node dialog for the selected folder or object, or for the top level.
///
void MainWindow::showAddNodeDialog()
{
    if (!_controller)
        return;
    const NodeDefinition *selected = targetContainer();
    auto *dialog = new AddNodeDialog(_controller->project().nodes, selected ? selected->nodeId : QString(), this);
    dialog->setTypes(_types, _namespaces);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, &MainWindow::addNodeFromDialog);
    dialog->open();
}

///
/// \brief Adds the node described by the accepted Add Node dialog and selects it.
///
void MainWindow::addNodeFromDialog()
{
    const auto *dialog = qobject_cast<const AddNodeDialog *>(sender());
    if (!dialog || !_controller)
        return;
    QString error;
    const QString nodeId = _controller->addNode(dialog->parentId(), dialog->node(), &error);
    if (nodeId.isEmpty()) {
        showError(tr("Node not added"), error);
        return;
    }
    ui->objectsPage->selectNode(nodeId);
}

///
/// \brief Returns the project folder or object that new and pasted nodes go to.
/// \return Selected folder or object, the owner of a selected variable or method, or null for the top level; a node
///         that a type declares is replaced by the project node holding it.
///
const NodeDefinition *MainWindow::targetContainer() const
{
    const QList<NodeDefinition> &nodes = _controller->project().nodes;
    const NodeDefinition *selected = ProjectNodes::find(nodes, ui->objectsPage->currentNodeId());
    if (selected && (selected->kind == NodeDefinition::Kind::Variable || selected->kind == NodeDefinition::Kind::Method))
        selected = ProjectNodes::find(nodes, ui->objectsPage->currentContainerId());
    while (selected && selected->declared)
        selected = ProjectNodes::find(nodes, ProjectNodes::parentId(nodes, selected->nodeId));
    return selected;
}

///
/// \brief Copies the selected project node next to itself and selects the copy.
///
void MainWindow::duplicateNode()
{
    if (!_controller)
        return;
    const QString nodeId = ui->objectsPage->currentNodeId();
    if (ProjectNodes::find(_controller->project().nodes, nodeId))
        copyNodeTo(nodeId, ProjectNodes::parentId(_controller->project().nodes, nodeId));
}

///
/// \brief Remembers the selected project node for Paste Node.
///
void MainWindow::copyNode()
{
    if (!_controller || !ProjectNodes::find(_controller->project().nodes, ui->objectsPage->currentNodeId()))
        return;
    _copiedNodeId = ui->objectsPage->currentNodeId();
    updateNodeActions();
}

///
/// \brief Copies the node remembered by Copy Node into the selected folder or object.
///
void MainWindow::pasteNode()
{
    if (!_controller)
        return;
    const NodeDefinition *target = targetContainer();
    copyNodeTo(_copiedNodeId, target ? target->nodeId : QString());
}

///
/// \brief Copies a node with its children, selecting the copy or reporting why it was refused.
/// \param nodeId Node to copy.
/// \param parentId Folder or object receiving the copy; empty for the top level.
///
void MainWindow::copyNodeTo(const QString &nodeId, const QString &parentId)
{
    QString error;
    const QString copyId = _controller->copyNode(nodeId, parentId, &error);
    if (copyId.isEmpty()) {
        showError(tr("Node not copied"), error);
        return;
    }
    ui->objectsPage->selectNode(copyId);
}

///
/// \brief Asks before deleting the selected project nodes with their children.
///
void MainWindow::confirmDeleteNode()
{
    if (!_controller)
        return;
    const QList<NodeDefinition> &nodes = _controller->project().nodes;
    _pendingDeleteIds.clear();
    const QStringList selected = ui->objectsPage->selectedNodeIds();
    for (const QString &nodeId : selected) {
        if (ProjectNodes::find(nodes, nodeId))
            _pendingDeleteIds.append(nodeId);
    }
    if (_pendingDeleteIds.isEmpty())
        return;
    const QString question = _pendingDeleteIds.size() == 1
        ? tr("Delete '%1' and everything below it?").arg(ProjectNodes::find(nodes, _pendingDeleteIds.first())->browseName)
        : tr("Delete %n nodes and everything below them?", nullptr, int(_pendingDeleteIds.size()));
    auto *dialog = MessageDialog::confirmation(tr("Delete Node"), question, QString(), tr("Delete"), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, &MainWindow::deletePendingNode);
    dialog->open();
}

///
/// \brief Asks for a new browse name of the selected project node.
///
void MainWindow::showRenameDialog()
{
    if (!_controller)
        return;
    const NodeDefinition *node = ProjectNodes::find(_controller->project().nodes, ui->objectsPage->currentNodeId());
    if (!node)
        return;
    _pendingRenameId = node->nodeId;
    auto *dialog = new RenameNodeDialog(node->browseName, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] { renamePendingNode(dialog->browseName()); });
    dialog->open();
}

///
/// \brief Gives the node of the accepted Rename Node dialog its new name and keeps it selected.
/// \param browseName Entered name; surrounding spaces are dropped.
///
void MainWindow::renamePendingNode(const QString &browseName)
{
    if (!_controller)
        return;
    QString error;
    if (!_controller->renameNode(_pendingRenameId, browseName.trimmed(), &error)) {
        showError(tr("Node not renamed"), error);
        return;
    }
    ui->objectsPage->selectNode(_pendingRenameId);
}

///
/// \brief Shows the server description for editing.
///
void MainWindow::showServerSettingsDialog()
{
    if (!_controller)
        return;
    auto *dialog = new ServerSettingsDialog(_controller->project().server, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, &MainWindow::applyServerSettingsFromDialog);
    dialog->open();
}

///
/// \brief Applies the settings of the accepted Server Settings dialog.
///
void MainWindow::applyServerSettingsFromDialog()
{
    const auto *dialog = qobject_cast<const ServerSettingsDialog *>(sender());
    if (!dialog || !_controller)
        return;
    QString error;
    if (!_controller->setServerSettings(dialog->settings(), &error)) {
        showError(tr("Server settings not applied"), error);
        return;
    }
    refreshStatus();
    offerRestartIfRequired();
}

///
/// \brief Shows the alarm of a variable for editing.
/// \param variable Variable as stored.
///
void MainWindow::showAlarmDialog(const VariableInfo &variable)
{
    _pendingAlarmVariable = variable;
    auto *dialog = new AlarmDialog(variable, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, &MainWindow::applyAlarmFromDialog);
    dialog->open();
}

///
/// \brief Applies the alarm of the accepted Alarm dialog, keeping the variable's other properties.
///
void MainWindow::applyAlarmFromDialog()
{
    const auto *dialog = qobject_cast<const AlarmDialog *>(sender());
    if (!dialog)
        return;
    VariableInfo variable = _pendingAlarmVariable;
    variable.alarm = dialog->alarm();
    // An invalid initial value keeps the stored one instead of resetting the live value.
    variable.initialValue = QVariant();
    applyVariableChange(variable);
}

///
/// \brief Shows the project's user accounts for editing.
///
void MainWindow::showUsersDialog()
{
    if (!_controller)
        return;
    auto *dialog = new UsersDialog(_controller->project().users, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, &MainWindow::applyUsersFromDialog);
    dialog->open();
}

///
/// \brief Applies the accounts of the accepted User Accounts dialog.
///
void MainWindow::applyUsersFromDialog()
{
    const auto *dialog = qobject_cast<const UsersDialog *>(sender());
    if (!dialog || !_controller)
        return;
    QString error;
    if (!_controller->setUsers(dialog->users(), &error)) {
        showError(tr("User accounts not applied"), error);
        return;
    }
    offerRestartIfRequired();
}

///
/// \brief Deletes the nodes the Delete Node question was confirmed for.
///
void MainWindow::deletePendingNode()
{
    if (_controller)
        _controller->removeNodes(_pendingDeleteIds);
}

///
/// \brief Applies edited variable properties and reports a refused change.
/// \param variable Variable with the edited fields.
///
void MainWindow::applyVariableChange(const VariableInfo &variable)
{
    QString error;
    if (_controller && !_controller->updateVariable(variable, &error))
        showError(tr("Changes not applied"), error);
}

///
/// \brief Applies the edited response of a model method and reports a refused change.
/// \param method Method with the chosen status and the typed output values.
///
void MainWindow::applyMethodChange(const MethodInfo &method)
{
    QString error;
    if (_controller && !_controller->updateModelMethod(method, &error))
        showError(tr("Changes not applied"), error);
}

///
/// \brief Stores edited endpoints and reports a refused change.
/// \param endpoints Complete new endpoint list.
///
void MainWindow::applyEndpoints(const QList<EndpointInfo> &endpoints)
{
    if (!_controller)
        return;
    QString error;
    if (!_controller->setEndpoints(endpoints, &error)) {
        showError(tr("Endpoints not changed"), error);
        return;
    }
    offerRestartIfRequired();
}

///
/// \brief Shows the controller's endpoints and the endpoint URL they lead to.
///
void MainWindow::reloadEndpoints()
{
    if (!_controller)
        return;
    ui->endpointsPage->setEndpoints(_controller->project().endpoints);
    refreshStatus();
}

///
/// \brief Offers, without blocking the event loop, to restart the running server that applies a change only after a restart.
///
void MainWindow::offerRestart()
{
    auto *dialog = new MessageDialog(QStyle::SP_MessageBoxQuestion, tr("Restart Required"),
                                     tr("Restart the server now to apply the changes?"),
                                     tr("Connected clients will be disconnected."), this);
    dialog->setChoice(tr("Restart Now"), tr("Later"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, _controller, &ServerController::restart);
    dialog->open();
}

///
/// \brief Offers a restart when an applied change waits for a restart of the running server.
///
void MainWindow::offerRestartIfRequired()
{
    if (_controller && _controller->isRestartRequired())
        offerRestart();
}

///
/// \brief Replaces the project with the default one once unsaved changes are settled.
///
void MainWindow::newProject()
{
    if (_document && confirmDiscardChanges())
        _document->newProject();
}

///
/// \brief Picks and opens a project file once unsaved changes are settled.
///
void MainWindow::openProject()
{
    if (_busy || !_document || !confirmDiscardChanges())
        return;
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Open Project"),
                                                          projectDialogPath(_document->fileName()),
                                                          ProjectFile::fileFilter());
    if (fileName.isEmpty())
        return;
    RecentDirectories::remember(RecentDirectories::Purpose::Project, fileName);
    openProjectFile(fileName);
}

///
/// \brief Saves to the document's file, asking for one when the project was never saved.
/// \return True when the project was written.
///
bool MainWindow::saveProject()
{
    if (!_document)
        return false;
    if (_document->fileName().isEmpty())
        return saveProjectAs();
    return saveProjectTo(_document->fileName());
}

///
/// \brief Asks for a file name and saves the project there.
/// \return True when the project was written.
///
bool MainWindow::saveProjectAs()
{
    if (!_document)
        return false;
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Save Project As"),
                                                          projectDialogPath(_document->fileName()),
                                                          ProjectFile::fileFilter());
    if (fileName.isEmpty())
        return false;
    RecentDirectories::remember(RecentDirectories::Purpose::Project, fileName);
    return saveProjectTo(fileName);
}

///
/// \brief Lists the subscriptions of a session in a dialog.
/// \param session Session to describe.
///
void MainWindow::showSubscriptions(const SessionInfo &session)
{
    auto *dialog = new SubscriptionsDialog(session, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Asks for a file name and writes the visible log entries there.
/// \param entries Entries to write.
///
void MainWindow::exportLog(const QList<LogEntry> &entries)
{
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Log"), QStringLiteral("openuasim-log.csv"),
                                                          tr("CSV files (*.csv)"));
    if (!fileName.isEmpty())
        exportLogTo(fileName, entries);
}

///
/// \brief Shows the project name and an unsaved-changes mark in the title.
///
void MainWindow::updateWindowTitle()
{
    setWindowTitle(QStringLiteral("%1 — %2[*]").arg(QStringLiteral(APP_NAME), _document->displayName()));
    setWindowModified(_document->isModified());
}

///
/// \brief Enables the node actions only for nodes of the project that no type declares.
///
void MainWindow::updateNodeActions()
{
    const NodeDefinition *node =
        _controller ? ProjectNodes::find(_controller->project().nodes, ui->objectsPage->currentNodeId()) : nullptr;
    const bool hasNode = node && !node->declared;
    ui->actionRenameNode->setEnabled(hasNode);
    ui->actionDuplicateNode->setEnabled(hasNode);
    ui->actionCopyNode->setEnabled(hasNode);
    ui->actionDeleteNode->setEnabled(hasNode);
    ui->actionPasteNode->setEnabled(_controller && ProjectNodes::find(_controller->project().nodes, _copiedNodeId));
}

///
/// \brief Connects the manual update check to the Help menu and result dialogs.
///
void MainWindow::setupUpdateChecker()
{
    _updateChecker = new UpdateChecker(this);
    connect(ui->actionCheckForUpdates, &QAction::triggered, _updateChecker, &UpdateChecker::checkForUpdates);
    connect(_updateChecker, &UpdateChecker::checkStarted, this,
            [this] { ui->actionCheckForUpdates->setEnabled(false); });
    connect(_updateChecker, &UpdateChecker::noUpdatesAvailable, this, &MainWindow::showNoUpdates);
    connect(_updateChecker, &UpdateChecker::checkFailed, this, &MainWindow::showUpdateFailure);
    connect(_updateChecker, &UpdateChecker::newVersionAvailable, this, &MainWindow::showNewVersion);
}

///
/// \brief Reports that the installed version is current.
///
void MainWindow::showNoUpdates()
{
    ui->actionCheckForUpdates->setEnabled(true);
    auto *dialog = new MessageDialog(QStyle::SP_MessageBoxInformation, tr("Check for Updates"),
                                     tr("You are running the latest version."), {}, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Reports why the release query failed and allows another check.
/// \param reason Network or response error.
///
void MainWindow::showUpdateFailure(const QString &reason)
{
    ui->actionCheckForUpdates->setEnabled(true);
    auto *dialog = new MessageDialog(QStyle::SP_MessageBoxWarning, tr("Check for Updates"),
                                     tr("Failed to check for updates."), reason, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Offers to open the release page for a newer version.
/// \param version Available version.
/// \param url Release page URL.
///
void MainWindow::showNewVersion(const QString &version, const QString &url)
{
    ui->actionCheckForUpdates->setEnabled(true);
    auto *dialog = new MessageDialog(QStyle::SP_MessageBoxInformation, tr("Update Available"),
                                     tr("Version %1 is available.").arg(version),
                                     tr("Open the download page?"), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setChoice(tr("Open Download Page"), tr("Later"));
    connect(dialog, &QDialog::accepted, this, [url] { QDesktopServices::openUrl(QUrl(url)); });
    dialog->open();
}

///
/// \brief Opens server stack diagnostics and OPC UA reference links.
///
void MainWindow::showOpcUaInfo()
{
    auto *dialog = new OpcUaInfoDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}

///
/// \brief Opens the script editor for the active server session.
///
void MainWindow::showScriptsDialog()
{
    if (_busy || !_controller || findChild<ScriptsDialog *>())
        return;
    auto *dialog = new ScriptsDialog(*_controller, ui->objectsPage->addressTree(), ui->objectsPage->methods(), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->open();
}
