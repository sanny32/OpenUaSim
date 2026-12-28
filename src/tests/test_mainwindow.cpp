// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include <QAction>
#include <QSortFilterProxyModel>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QWheelEvent>
#include <QTextLayout>
#include "scriptsdialog.h"
#include "scriptnodecompleter.h"
#include "treemodel.h"
#include "scriptnodedialog.h"
#include <QCompleter>
#include <QFile>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QLayout>
#include <QApplication>
#include <QFontDatabase>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QStyleOptionToolButton>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QPaintEvent>
#include <QProgressDialog>
#include <QProgressBar>
#include <QRegularExpression>
#include <QHeaderView>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTableView>
#include <QTest>
#include <QToolButton>
#include <QTreeView>

#include "addnodedialog.h"
#include "aboutdialog.h"
#include "alarmdialog.h"
#include "applanguage.h"
#include "apppalette.h"
#include "appstyle.h"
#include "apptheme.h"
#include "messagedialog.h"
#include "endpointspage.h"
#include "elidedlineedit.h"
#include "eventlogwidget.h"
#include "itemroles.h"
#include "logmodel.h"
#include "mainstatusbarwidget.h"
#include "mainwindow.h"
#include "mock/mockdata.h"
#include "modelactions.h"
#include "objectspage.h"
#include "project/projectdocument.h"
#include "project/projectfile.h"
#include "project/projectnodes.h"
#include "server/servercontroller.h"
#include "server/serverlaunch.h"
#include "renamenodedialog.h"
#include "serversettingsdialog.h"
#include "settingsstore.h"
#include "statusindicator.h"
#include "testport.h"
#include "testproject.h"
#include "usersdialog.h"
#include "viewsetup.h"

namespace {

///
/// \brief Samples the syntax format applied at a token in the editor.
///
QColor scriptColor(const QTextBlock &block, const QString &token)
{
    const int position = block.text().indexOf(token);
    for (const auto &range : block.layout()->formats()) {
        if (range.start <= position && position < range.start + range.length
            && range.format.hasProperty(QTextFormat::ForegroundBrush))
            return range.format.foreground().color();
    }
    return {};
}

///
/// \brief Delivers wheel notches or high-resolution trackpad movement to the editing viewport.
///
void scrollEditor(QPlainTextEdit *editor, int angle, int pixels, Qt::KeyboardModifiers modifiers)
{
    auto *viewport = editor->viewport();
    const QPoint pos = viewport->rect().center();
    QWheelEvent event(pos, viewport->mapToGlobal(pos), QPoint(0, pixels), QPoint(0, angle),
                      Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    QApplication::sendEvent(viewport, &event);
}

template <typename T>
T *child(const QWidget &parent, const char *name)
{
    T *found = parent.findChild<T *>(QLatin1String(name));
    if (!found)
        qFatal("Missing child %s", name);
    return found;
}

QString messageText(const MessageDialog *dialog)
{
    return child<QLabel>(*dialog, "textLabel")->text();
}

///
/// \brief Checks that a script action leaves the workspace intact while its message opens and closes.
/// \param dialog Active editor.
/// \param action Button triggering the notification.
/// \param expected Expected text, or empty for a runtime-dependent diagnostic.
///
void checkScriptMessage(ScriptsDialog &dialog, QPushButton *action, const QString &expected)
{
    auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
    const auto size = dialog.size();
    const auto editor = source->geometry();
    action->click();
    QPointer<MessageDialog> box = dialog.findChild<MessageDialog *>();
    QVERIFY(box && box->isVisible());
    QVERIFY(!messageText(box).isEmpty());
    if (!expected.isEmpty())
        QCOMPARE(messageText(box), expected);
    QCOMPARE(dialog.size(), size);
    QCOMPARE(source->geometry(), editor);
    box->accept();
    QTRY_VERIFY(box.isNull());
    QCOMPARE(dialog.size(), size);
    QCOMPARE(source->geometry(), editor);
}

MessageDialog *restartOffer(const MainWindow &window)
{
    auto *box = window.findChild<MessageDialog *>();
    return box && messageText(box) == QStringLiteral("Restart the server now to apply the changes?") ? box : nullptr;
}

}

class ScriptPaintProbe : public QObject
{
public:
    bool painted = false;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

///
/// \brief Detects delivery of the editor paint event without forcing a render via grab().
///
bool ScriptPaintProbe::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Paint && watched->parent()
        && watched->parent()->objectName() == "sourceEdit")
        painted = true;
    return false;
}

class TestMainWindow : public QObject
{
    Q_OBJECT

private slots:
    void scriptsPaintWhileServing()
    {
        auto config = TestProject::create();
        config.endpoints.first().port = TestPort::freePort();
        ServerController controller;
        controller.setProject(config);
        MainWindow window;
        window.setController(&controller);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(controller.start());
        auto *action = child<QAction>(window, "actionScripts");
        ScriptPaintProbe probe;
        qApp->installEventFilter(&probe);
        child<QTabWidget>(window, "tabWidget")->setCurrentIndex(1);
        action->trigger();
        QVERIFY(!window.findChild<ScriptsDialog *>());
        QTRY_VERIFY(window.findChild<ScriptsDialog *>());
        auto *dialog = window.findChild<ScriptsDialog *>();
        QVERIFY(!dialog->windowTitle().isEmpty());
#ifdef Q_OS_MAC
        QCOMPARE(dialog->windowModality(), Qt::ApplicationModal);
        QVERIFY(dialog->windowType() != Qt::Sheet);
#else
        QCOMPARE(dialog->windowModality(), Qt::WindowModal);
#endif
        QVERIFY(QTest::qWaitForWindowExposed(dialog));
        QTRY_VERIFY(probe.painted);
        auto *add = child<QPushButton>(*dialog, "addButton");
        add->click();
        QVERIFY(child<QPlainTextEdit>(*dialog, "sourceEdit")->isEnabled());
        dialog->reject();
        QVERIFY(controller.isRunning());
    }

    void scriptEditorZoom()
    {
        ServerController controller;
        TreeModel tree;
        ScriptsDialog dialog(controller, tree, {});
        child<QPushButton>(dialog, "addButton")->click();
        auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
        source->setPlainText("const speed = 42;");
        auto *overlay = child<QLabel>(*source, "zoomOverlay");
        dialog.show();
        dialog.activateWindow();
        source->setFocus();
        QTRY_VERIFY(source->hasFocus());
        QVERIFY(overlay->isHidden());
        const auto initial = source->font().pointSizeF();
        const auto other = dialog.font();
        scrollEditor(source, 120, 0, Qt::NoModifier);
        QCOMPARE(source->font().pointSizeF(), initial);
        QVERIFY(overlay->isHidden());
        scrollEditor(source, 120, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial + 1);
        QVERIFY(overlay->isVisible());
        QVERIFY(source->viewport()->geometry().contains(overlay->geometry()));
        QCOMPARE(overlay->text(), QString::number(qRound(100 * (initial + 1) / initial)) + '%');
        scrollEditor(source, -60, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial + 1);
        scrollEditor(source, -60, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial);
        scrollEditor(source, 0, 40, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial + 1);
        scrollEditor(source, 0, -40, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial);
        scrollEditor(source, -12000, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), 8.0);
        scrollEditor(source, 12000, 0, Qt::ControlModifier);
        QVERIFY(source->font().pointSizeF() <= qMax(48.0, initial));
        QVERIFY(overlay->text() != QStringLiteral("100%"));
        QTest::keyClick(source, Qt::Key_0, Qt::ControlModifier);
        QTRY_COMPARE(source->font().pointSizeF(), initial);
        scrollEditor(source, 180, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial + 1);
        QTest::keyClick(source, Qt::Key_0, Qt::ControlModifier);
        QTRY_COMPARE(overlay->text(), QStringLiteral("100%"));
        QVERIFY(overlay->isVisible());
        QTRY_VERIFY(overlay->isHidden());
        scrollEditor(source, 60, 0, Qt::ControlModifier);
        QCOMPARE(source->font().pointSizeF(), initial);
        QCOMPARE(dialog.font(), other);
        QCOMPARE(source->toPlainText(), QStringLiteral("const speed = 42;"));
    }

    void scriptEditorAppearance()
    {
        ServerController controller;
        TreeModel tree;
        ScriptsDialog dialog(controller, tree, {});
        for (const auto *name : { "addButton", "removeButton", "checkButton", "runButton" }) {
            const auto *button = child<QPushButton>(dialog, name);
            QVERIFY2(!button->icon().pixmap(16, 16).isNull(), name);
            QVERIFY2(!button->text().isEmpty(), name);
        }
        for (const auto *name : { "duplicateButton", "importButton", "exportButton", "insertButton" })
            QVERIFY2(child<QPushButton>(dialog, name)->icon().isNull(), name);
        child<QPushButton>(dialog, "addButton")->click();
        auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
        auto *list = child<QListWidget>(dialog, "scripts");
        auto *name = child<QLineEdit>(dialog, "nameEdit");
        QCOMPARE(list->fontInfo().pixelSize(), name->fontInfo().pixelSize());
        QVERIFY(list->sizeHintForRow(0) >= list->fontMetrics().height());
        const auto fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        QVERIFY(source->fontInfo().pixelSize() >= QFontInfo(fixed).pixelSize());
        QVERIFY(source->fontInfo().pixelSize() >= dialog.fontInfo().pixelSize());
        QVERIFY(source->fontMetrics().xHeight() + 1 >= dialog.fontMetrics().xHeight());
        QFont larger = dialog.font();
        larger.setPixelSize(source->fontInfo().pixelSize() + 6);
        dialog.setFont(larger);
        QCOMPARE(list->fontInfo().pixelSize(), name->fontInfo().pixelSize());
        scrollEditor(source, 120, 0, Qt::ControlModifier);
        QCOMPARE(list->fontInfo().pixelSize(), name->fontInfo().pixelSize());
        QVERIFY(source->fontInfo().pixelSize() >= larger.pixelSize());
        QVERIFY(source->fontMetrics().xHeight() + 1 >= dialog.fontMetrics().xHeight());

        source->setPlainText("const n = ua.read('x//y') + 12.5; // note\n/* start\nreturn 42 */ log.info(n)");
        const auto first = source->document()->firstBlock();
        const auto last = source->document()->lastBlock();
        QTRY_VERIFY(first.layout()->formats().size() >= 6);
        const auto keyword = scriptColor(first, "const");
        const auto comment = scriptColor(first, "// note");
        QVERIFY(keyword.isValid());
        QVERIFY(comment.isValid());
        QCOMPARE(scriptColor(last, "return"), comment);
        QCOMPARE(scriptColor(first, "'x"), scriptColor(first, "//y"));
        const QSet<QRgb> colors { keyword.rgb(), comment.rgb(), scriptColor(first, "ua").rgb(),
                                 scriptColor(first, "read").rgb(), scriptColor(first, "'x").rgb(),
                                 scriptColor(first, "12.5").rgb() };
        QCOMPARE(colors.size(), 6);
        QCOMPARE(scriptColor(last, "log"), scriptColor(first, "ua"));
        QCOMPARE(scriptColor(last, "info"), scriptColor(first, "read"));
        auto palette = source->palette();
        const bool dark = palette.base().color().lightness() < 128;
        palette.setColor(QPalette::Base, dark ? Qt::white : Qt::black);
        source->setPalette(palette);
        QTRY_VERIFY(scriptColor(first, "const") != keyword);
        QVERIFY(scriptColor(first, "const").isValid());
        QCOMPARE(scriptColor(first, "const").lightness() > 128, !dark);
        source->setPlainText("let s = `first\n// second`; return 0x2a");
        const auto continuation = source->document()->lastBlock();
        QTRY_VERIFY(scriptColor(continuation, "second").isValid());
        QCOMPARE(scriptColor(continuation, "second"), scriptColor(source->document()->firstBlock(), "first"));
        QVERIFY(scriptColor(continuation, "return") != scriptColor(continuation, "second"));
        QVERIFY(scriptColor(continuation, "0x2a").isValid());
    }

    ///
    /// \brief Checks that syntax notices leave the script workspace unchanged.
    ///
    void scriptSyntaxMessages()
    {
        ServerController controller;
        TreeModel tree;
        ScriptsDialog dialog(controller, tree, {});
        child<QPushButton>(dialog, "addButton")->click();
        auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
        dialog.show();
        QTRY_VERIFY(dialog.isVisible());
        for (const bool valid : { true, false }) {
            source->setPlainText(valid ? "const n = 1;" : "const = ;");
            const auto size = dialog.size();
            const auto editorSize = source->size();
            child<QPushButton>(dialog, "checkButton")->click();
            QPointer<MessageDialog> box = dialog.findChild<MessageDialog *>();
            QVERIFY(box && box->isVisible());
            QVERIFY(!messageText(box).isEmpty());
            QCOMPARE(messageText(box) == QStringLiteral("Syntax OK"), valid);
            QVERIFY(!dialog.findChild<QLabel *>("feedback"));
            QCOMPARE(dialog.size(), size);
            QCOMPARE(source->size(), editorSize);
            box->accept();
            QTRY_VERIFY(box.isNull());
            QCOMPARE(dialog.size(), size);
            QCOMPARE(source->size(), editorSize);
        }
    }

    ///
    /// \brief A failed run leaves the editor open, and OK closes it without an extra success prompt.
    ///
    void scriptRunWhileStopped()
    {
        ServerController controller;
        TreeModel tree;
        ScriptsDialog dialog(controller, tree, {});
        child<QPushButton>(dialog, "addButton")->click();
        child<QCheckBox>(dialog, "enabledCheck")->setChecked(true);
        child<QPlainTextEdit>(dialog, "sourceEdit")->setPlainText("return 1;");
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto *buttons = child<QDialogButtonBox>(dialog, "buttons");
        checkScriptMessage(dialog, buttons->button(QDialogButtonBox::Apply), "Applied");
        checkScriptMessage(dialog, child<QPushButton>(dialog, "runButton"), "Start the server first.");
        buttons->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(!dialog.findChild<MessageDialog *>());
    }

    ///
    /// \brief Exercises a full scan and a bounded popup on a large signal catalog.
    ///
    void largeScriptNodeSearch()
    {
        ScriptNodes nodes;
        nodes.reserve(65000);
        TreeNode folder;
        folder.text = "Signals";
        folder.children.reserve(65000);
        for (int i = 0; i < 65000; ++i) {
            TreeNode signal;
            signal.kind = TreeNode::Kind::Variable;
            signal.id = QStringLiteral("ns=1;i=%1").arg(i);
            signal.text = QStringLiteral("Signal %1").arg(i);
            folder.children.append(signal);
            nodes.insert(signal.id, { signal.text, signal.id });
        }
        ScriptNodeCompleter completion(this);
        completion.search(nodes, "gnaL");
        QCOMPARE(completion.model()->rowCount(), 50);
        completion.search(nodes, "NAL 64999");
        QCOMPARE(completion.completionCount(), 1);
        QCOMPARE(completion.model()->index(0, 0).data(Qt::UserRole).toString(), QStringLiteral("ns=1;i=64999"));
        completion.search(nodes, "I=64998");
        QCOMPARE(completion.completionCount(), 1);
        completion.search(nodes, "absent");
        QCOMPARE(completion.completionCount(), 0);
        completion.search(nodes, {});
        QCOMPARE(completion.completionCount(), 0);

        TreeModel tree;
        tree.setNodes({ folder });
        ScriptNodeDialog picker(tree, nodes, ScriptNodeDialog::Mode::Variable, nullptr);
        auto *search = child<QLineEdit>(picker, "searchEdit");
        auto *view = child<QTreeView>(picker, "nodeTree");
        auto *ok = child<QDialogButtonBox>(picker, "buttons")->button(QDialogButtonBox::Ok);
        picker.show();
        view->setCurrentIndex(view->model()->index(0, 0));
        search->setText("  nAL 64999  ");
        QVERIFY(!ok->isEnabled());
        QTRY_COMPARE(picker.reference(), QStringLiteral("ns=1;i=64999"));
        QVERIFY(ok->isEnabled());
        QVERIFY(view->isExpanded(view->currentIndex().parent()));
        QCOMPARE(view->model()->rowCount(view->currentIndex().parent()), 1);
        search->setText("absent");
        QVERIFY(!ok->isEnabled());
        QTRY_COMPARE(view->model()->rowCount(), 0);
        QVERIFY(picker.reference().isEmpty());
        search->setText("I=64998");
        QTRY_COMPARE(picker.reference(), QStringLiteral("ns=1;i=64998"));
        search->clear();
        QCOMPARE(view->model()->rowCount(view->model()->index(0, 0)), 65000);
        QCOMPARE(picker.reference(), QStringLiteral("ns=1;i=64998"));
    }

    ///
    /// \brief Finding a visible variable must not depend on its eligibility for script writes.
    ///
    void searchScriptTree()
    {
        TreeNode variable;
        variable.kind = TreeNode::Kind::Variable;
        variable.text = "DO3_09.ADT_STATUS";
        variable.id = "ns=2;i=5042";
        TreeNode folder;
        folder.text = "DO3_09";
        folder.children = { variable };
        TreeModel tree;
        tree.setNodes({ folder });
        ScriptNodeDialog picker(tree, {}, ScriptNodeDialog::Mode::Variable, nullptr);
        auto *search = child<QLineEdit>(picker, "searchEdit");
        auto *view = child<QTreeView>(picker, "nodeTree");
        picker.show();
        search->setText("do3");
        QTRY_COMPARE(view->currentIndex().data().toString(), variable.text);
        QVERIFY(view->isExpanded(view->currentIndex().parent()));
        QVERIFY(picker.reference().isEmpty());
        QVERIFY(!child<QDialogButtonBox>(picker, "buttons")->button(QDialogButtonBox::Ok)->isEnabled());
        search->setText("missing");
        QTRY_COMPARE(view->model()->rowCount(), 0);
        search->setText("I=5042");
        QTRY_COMPARE(view->currentIndex().data().toString(), variable.text);
    }

    ///
    /// \brief Checks selection by name, manual input and method-specific suggestions.
    ///
    void scriptNodeFields()
    {
        ServerController controller;
        auto project = TestProject::create();
        NodeDefinition variable;
        variable.kind = NodeDefinition::Kind::Variable;
        variable.nodeId = "ns=1;s=Pressure";
        variable.browseName = "Inlet";
        project.nodes = { variable };
        controller.setProject(project);
        MethodInfo method;
        method.kind = MethodInfo::Kind::Model;
        method.nodeId = "ns=2;i=42";
        method.namespaces = { "standard", "project", "urn:plant" };
        method.displayName = "Inlet reset";
        TreeModel tree;
        TreeNode signalNode;
        signalNode.id = variable.nodeId;
        signalNode.kind = TreeNode::Kind::Variable;
        TreeNode methodNode;
        methodNode.id = method.nodeId;
        methodNode.kind = TreeNode::Kind::Method;
        TreeNode unsupported = methodNode;
        unsupported.id = "ns=1;s=Reset";
        TreeNode machine;
        machine.kind = TreeNode::Kind::Object;
        machine.id = "ns=1;s=Machine";
        machine.children = { signalNode, unsupported, methodNode };
        TreeNode other;
        other.children = { signalNode };
        tree.setNodes({ other, machine });
        ScriptsDialog dialog(controller, tree, { { method.nodeId, method } });
        child<QPushButton>(dialog, "addButton")->click();
        auto *field = child<QLineEdit>(dialog, "variables");
        auto *insert = child<QPushButton>(dialog, "insertButton");
        auto *popup = child<QCompleter>(dialog, "nodeCompletion")->popup();
        auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
        dialog.show();
        dialog.activateWindow();
        field->setFocus();
        QTRY_VERIFY(field->hasFocus());
        QVERIFY(!insert->isEnabled());
        QTest::keyClicks(field, "nL");
        QVERIFY(!popup->isVisible());
        QTRY_VERIFY(popup->isVisible());
        QTest::keyClick(popup, Qt::Key_E);
        QCOMPARE(field->text(), QStringLiteral("nLe"));
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(popup->model()->rowCount(), 1);
        QTest::keyClick(popup, Qt::Key_Down);
        QTest::keyClick(popup, Qt::Key_Return);
        QCOMPARE(field->text(), variable.nodeId);
        insert->click();
        QCOMPARE(source->toPlainText(), QStringLiteral("ua.read(\"ns=1;s=Pressure\")"));
        field->setText("  ");
        QVERIFY(!insert->isEnabled());
        field->setText("ns=1;s=manual");
        source->clear();
        insert->click();
        QCOMPARE(source->toPlainText(), QStringLiteral("ua.read(\"ns=1;s=manual\")"));

        auto *trigger = child<QComboBox>(dialog, "triggerBox");
        auto *target = child<QLineEdit>(dialog, "nodeBox");
        trigger->setCurrentIndex(ScriptDefinition::OnChange);
        QVERIFY(target->isVisible());
        dialog.activateWindow();
        target->setFocus();
        QTRY_VERIFY(target->hasFocus());
        QTest::keyClicks(target, "ssu");
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(popup->model()->index(0, 0).data(Qt::UserRole).toString(), variable.nodeId);
        QTest::keyClick(popup, Qt::Key_Escape);
        target->setText(variable.nodeId);
        trigger->setCurrentIndex(ScriptDefinition::OnWrite);
        QCOMPARE(target->text(), variable.nodeId);
        trigger->setCurrentIndex(ScriptDefinition::OnCall);
        QVERIFY(target->text().isEmpty());
        QVERIFY(target->placeholderText().contains("method"));
        auto *apply = child<QDialogButtonBox>(dialog, "buttons")->button(QDialogButtonBox::Apply);
        const QString invalidMethod = "Select an available method or enter its NodeId.";
        checkScriptMessage(dialog, apply, invalidMethod);
        target->setText(variable.nodeId);
        checkScriptMessage(dialog, apply, invalidMethod);
        QVERIFY(controller.project().scripts.isEmpty());
        target->setText(method.nodeId);
        checkScriptMessage(dialog, apply, "Applied");
        trigger->setCurrentIndex(ScriptDefinition::OnChange);
        QVERIFY(target->text().isEmpty());
        trigger->setCurrentIndex(ScriptDefinition::OnCall);
        dialog.activateWindow();
        target->setFocus();
        QTRY_VERIFY(target->hasFocus());
        target->selectAll();
        QTest::keyClicks(target, "inlet");
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(popup->model()->rowCount(), 1);
        QTest::keyClick(popup, Qt::Key_Down);
        QTest::keyClick(popup, Qt::Key_Return);
        QCOMPARE(target->text(), QStringLiteral("nsu=urn:plant;i=42"));
        child<QToolButton>(dialog, "browseTarget")->click();
        auto *picker = dialog.findChild<ScriptNodeDialog *>();
        QVERIFY(picker);
        QCOMPARE(picker->reference(), target->text());
        auto *view = child<QTreeView>(*picker, "nodeTree");
        const auto *model = view->model();
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(model->rowCount(model->index(0, 0)), 0);
        const auto branch = model->index(1, 0);
        QCOMPARE(branch.data(ItemRoles::Id).toString(), machine.id);
        QCOMPARE(model->rowCount(branch), 1);
        QCOMPARE(model->index(0, 0, branch).data(ItemRoles::Id).toString(), method.nodeId);
        QCOMPARE(tree.rowCount(), 2);
        view->setCurrentIndex(branch);
        QVERIFY(picker->reference().isEmpty());
        auto *search = child<QLineEdit>(*picker, "searchEdit");
        search->setText("pressure");
        QTRY_COMPARE(model->rowCount(), 0);
        search->setText("reSET");
        QTRY_COMPARE(picker->reference(), target->text());
        QCOMPARE(model->rowCount(), 1);
        search->setText("URN:PLANT");
        QTRY_COMPARE(picker->reference(), target->text());
        search->clear();
        QCOMPARE(model->rowCount(), 2);
        picker->reject();
        checkScriptMessage(dialog, apply, "Applied");
        QCOMPARE(controller.project().scripts.size(), 1);
        QCOMPARE(controller.project().scripts.first().nodeId, target->text());
        ScriptsDialog reopened(controller, tree, {});
        QCOMPARE(child<QLineEdit>(reopened, "nodeBox")->text(), target->text());
        reopened.show();
        child<QToolButton>(reopened, "browseTarget")->click();
        QVERIFY(!reopened.findChild<MessageDialog *>());
        auto *emptyPicker = reopened.findChild<ScriptNodeDialog *>();
        QVERIFY(emptyPicker && emptyPicker->isVisible());
        auto *emptyTree = child<QTreeView>(*emptyPicker, "nodeTree");
        const auto *folders = emptyTree->model();
        QCOMPARE(folders->rowCount(), 2);
        for (int row = 0; row < folders->rowCount(); ++row) {
            const auto folder = folders->index(row, 0);
            QCOMPARE(folders->rowCount(folder), 0);
            emptyTree->setCurrentIndex(folder);
            QVERIFY(emptyPicker->reference().isEmpty());
            QVERIFY(!child<QDialogButtonBox>(*emptyPicker, "buttons")->button(QDialogButtonBox::Ok)->isEnabled());
        }
        emptyPicker->reject();
        QCOMPARE(child<QLineEdit>(reopened, "nodeBox")->text(), target->text());
    }

    ///
    /// \brief Navigates the real address tree without changing the objects page selection.
    ///
    void browseScriptNodes()
    {
        ServerController controller;
        controller.setProject(TestProject::create());
        MainWindow window;
        window.setController(&controller);
        auto *page = child<ObjectsPage>(window, "objectsPage");
        QVERIFY(page->selectNode("ns=1;s=Pump_01"));
        const auto initial = page->selectedNodeIds();
        auto &model = page->addressTree();
        const auto speed = model.findById("ns=1;s=Motor_01.Speed");
        QVERIFY(speed.isValid());
        child<QAction>(window, "actionScripts")->trigger();
        QTRY_VERIFY(window.findChild<ScriptsDialog *>());
        auto *editor = window.findChild<ScriptsDialog *>();
        child<QPushButton>(*editor, "addButton")->click();
        auto *field = child<QLineEdit>(*editor, "variables");
        auto *browse = child<QToolButton>(*editor, "browseVariable");
        auto *browseTarget = child<QToolButton>(*editor, "browseTarget");
        QVERIFY(browseTarget->isHidden());
        browse->click();
        QPointer<ScriptNodeDialog> picker = editor->findChild<ScriptNodeDialog *>();
        QVERIFY(picker && picker->isVisible());
        auto *tree = child<QTreeView>(*picker, "nodeTree");
        auto *proxy = qobject_cast<QSortFilterProxyModel *>(tree->model());
        QVERIFY(proxy);
        QCOMPARE(proxy->sourceModel(), &model);
        auto *ok = child<QDialogButtonBox>(*picker, "buttons")->button(QDialogButtonBox::Ok);
        tree->setCurrentIndex(proxy->mapFromSource(speed.parent()));
        QVERIFY(!ok->isEnabled());
        QTest::keyClicks(child<QLineEdit>(*picker, "searchEdit"), "motor_01.spe");
        QTRY_VERIFY(ok->isEnabled());
        QCOMPARE(picker->reference(), QStringLiteral("ns=1;s=Motor_01.Speed"));
        ok->click();
        QTRY_VERIFY(picker.isNull());
        QCOMPARE(field->text(), QStringLiteral("ns=1;s=Motor_01.Speed"));
        browse->click();
        picker = editor->findChild<ScriptNodeDialog *>();
        QVERIFY(picker);
        tree = child<QTreeView>(*picker, "nodeTree");
        QCOMPARE(tree->currentIndex().data(ItemRoles::Id), speed.data(ItemRoles::Id));
        QVERIFY(tree->isExpanded(tree->currentIndex().parent()));
        tree->setCurrentIndex(tree->currentIndex().parent());
        picker->reject();
        QTRY_VERIFY(picker.isNull());
        QCOMPARE(field->text(), QStringLiteral("ns=1;s=Motor_01.Speed"));

        child<QComboBox>(*editor, "triggerBox")->setCurrentIndex(ScriptDefinition::OnWrite);
        QVERIFY(browseTarget->isVisible());
        browseTarget->click();
        picker = editor->findChild<ScriptNodeDialog *>();
        QVERIFY(picker);
        tree = child<QTreeView>(*picker, "nodeTree");
        child<QLineEdit>(*picker, "searchEdit")->setText("Motor_01.Speed");
        QTRY_COMPARE(picker->reference(), field->text());
        emit tree->doubleClicked(tree->currentIndex());
        QTRY_VERIFY(picker.isNull());
        QCOMPARE(child<QLineEdit>(*editor, "nodeBox")->text(), field->text());
        QCOMPARE(page->selectedNodeIds(), initial);
        editor->reject();
    }

    ///
    /// \brief Distinguishes live timers, unapplied edits, event wait states and runtime failures.
    ///
    void scriptActivity()
    {
        ServerController controller;
        auto project = TestProject::create();
        project.endpoints.first().port = TestPort::freePort();
        ScriptDefinition timer;
        timer.name = "Timer";
        timer.trigger = ScriptDefinition::Periodic;
        timer.intervalMs = 50;
        timer.enabled = true;
        timer.source = "return 1;";
        ScriptDefinition event;
        event.name = "Change";
        event.enabled = true;
        event.trigger = ScriptDefinition::OnChange;
        event.nodeId = "ns=1;s=Tank_01.InletValve";
        project.scripts = { timer, event };
        controller.setProject(project);
        TreeModel tree;
        ScriptsDialog dialog(controller, tree, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto *list = child<QListWidget>(dialog, "scripts");
        QVERIFY(!dialog.findChild<QLabel *>("scriptStatus"));
        QVERIFY(!dialog.findChild<QLabel *>("draftStatus"));
        const auto title = dialog.windowTitle();
        QVERIFY(!title.contains('*'));
        auto *enabled = child<QCheckBox>(dialog, "enabledCheck");
        auto *apply = child<QDialogButtonBox>(dialog, "buttons")->button(QDialogButtonBox::Apply);
        auto *source = child<QPlainTextEdit>(dialog, "sourceEdit");
        const auto geometry = source->geometry();
        QCOMPARE(list->currentItem()->toolTip(), QStringLiteral("Server stopped"));
        QVERIFY(controller.start());
        QTRY_VERIFY(list->currentItem()->toolTip().contains("Last start"));
        QCOMPARE(ItemRoles::statusFrom(list->item(0)->data(ItemRoles::Status)), StatusKind::Good);
        list->setCurrentRow(1);
        QCOMPARE(list->currentItem()->toolTip(), QStringLiteral("Waiting for event"));
        list->setCurrentRow(0);
        enabled->setChecked(false);
        QCOMPARE(dialog.windowTitle(), title + QStringLiteral(" *"));
        QVERIFY(list->currentItem()->toolTip().contains("Runs"));
        checkScriptMessage(dialog, apply, "Applied");
        QCOMPARE(list->currentItem()->toolTip(), QStringLiteral("Disabled"));
        QCOMPARE(dialog.windowTitle(), title);
        enabled->setChecked(true);
        source->setPlainText("throw new Error('test');");
        checkScriptMessage(dialog, apply, "Applied");
        QTRY_VERIFY(list->currentItem()->toolTip().startsWith("Stopped on error"));
        QVERIFY(list->currentItem()->toolTip().contains("Runs: 1 "));
        QCOMPARE(ItemRoles::statusFrom(list->item(0)->data(ItemRoles::Status)), StatusKind::Error);
        QCOMPARE(source->geometry(), geometry);
        controller.stop();
        QTRY_COMPARE(list->currentItem()->toolTip(), QStringLiteral("Server stopped"));
    }

    void appliesEnabledScripts()
    {
        ServerController controller;
        auto config = TestProject::create();
        config.endpoints.first().port = TestPort::freePort();
        controller.setProject(config);
        QVERIFY(controller.start());
        MainWindow window;
        window.setController(&controller);
        child<QAction>(window, "actionScripts")->trigger();
        QTRY_VERIFY(window.findChild<ScriptsDialog *>());
        auto *dialog = window.findChild<ScriptsDialog *>();
        QVERIFY(dialog);
        QVERIFY(!dialog->findChild<QCheckBox *>("trustCheck"));
        auto *apply = child<QDialogButtonBox>(*dialog, "buttons")->button(QDialogButtonBox::Apply);
        child<QPushButton>(*dialog, "addButton")->click();
        child<QCheckBox>(*dialog, "enabledCheck")->setChecked(true);
        auto *source = child<QPlainTextEdit>(*dialog, "sourceEdit");
        auto *run = child<QPushButton>(*dialog, "runButton");
        auto *list = child<QListWidget>(*dialog, "scripts");
        QCOMPARE(list->currentItem()->toolTip(), QStringLiteral("Not applied"));
        const int initialHeight = source->height();
        dialog->resize(dialog->width(), dialog->height() + 120);
        QTRY_VERIFY(source->height() >= initialHeight + 110);
        auto *completion = dialog->findChild<QCompleter *>();
        QVERIFY(completion);
        completion->setCompletionPrefix("ua.w");
        QCOMPARE(completion->currentCompletion(), QStringLiteral("ua.write()"));
        child<QLineEdit>(*dialog, "variables")->setText("ns=1;s=Motor_01.Speed");
        child<QPushButton>(*dialog, "insertButton")->click();
        QVERIFY(source->toPlainText().startsWith("ua.read("));
        checkScriptMessage(*dialog, run, "Click Apply before running.");
        auto *name = child<QLineEdit>(*dialog, "nameEdit");
        name->clear();
        checkScriptMessage(*dialog, apply, "Specify a name and a target for node events.");
        name->setText("Manual");
        source->setPlainText("const = ;");
        checkScriptMessage(*dialog, apply, {});
        QCOMPARE(dialog->windowTitle(), QStringLiteral("Scripts *"));
        QVERIFY(controller.project().scripts.isEmpty());
        source->setPlainText("log.info('ok')");
        checkScriptMessage(*dialog, apply, "Applied");
        QCOMPARE(controller.project().scripts.size(), 1);
        QCOMPARE(list->currentItem()->toolTip(), QStringLiteral("Ready to run"));
        checkScriptMessage(*dialog, run, "Completed. See the event log.");
        QVERIFY(list->currentItem()->toolTip().startsWith("Completed · Runs: 1"));
        child<QPushButton>(*dialog, "duplicateButton")->click();
        checkScriptMessage(*dialog, apply, "Applied");
        const auto scripts = controller.project().scripts;
        QCOMPARE(scripts.size(), 2);
        QVERIFY(scripts.first().id != scripts.last().id);
        QCOMPARE(scripts.first().source, scripts.last().source);
        QVERIFY(!scripts.last().enabled);
        QVERIFY(controller.runScript(scripts.first().id).isEmpty());
        QVERIFY(!controller.runScript(scripts.last().id).isEmpty());
        child<QPushButton>(*dialog, "removeButton")->click();
        dialog->reject();
        QCOMPARE(controller.project().scripts.size(), 2);
    }

    void startupRestoresProject();
    void shellProjectOverridesLast();
    void missingShellProject();
    void cancelShellProject();
    void startupFallsBackToDefault();
    void closeDuringStartup();
    void openProjectRunsInBackground();
    void closeDuringProjectOpen();
    void reopeningProjectPaintsFullProgress();
    void importWhileRunning();
    void cancelImportFromStatusBar_data();
    void cancelImportFromStatusBar();
    void init();
    void hasAllPages();
    void opensAboutDialog();
    void showsSnapshot();
    void statusRefreshKeepsEndpointSelection();
    void eventLogFollowsTab();
    void eventLogShowsScriptMessages();
    void eventLogGetsItsShareOnFirstShow_data();
    void eventLogGetsItsShareOnFirstShow();
    void pagesDoNotBlockTheEventLog();
    void pagesKeepSidePaneWidths_data();
    void pagesKeepSidePaneWidths();
    void statusBarNoteFollowsTab();
    void themeButtonHiddenWithoutTheme();
    void themeMenuSwitchesTheme();
    void themeButtonAppearance_data();
    void themeButtonAppearance();
    void menuBarListsMenus();
    void viewMenuSwitchesPages();
    void eventLogActionTogglesPanel();
    void toolbarButtonsTriggerMenuActions();
    void runScriptButton();
    void serverActionsFollowRunningState();
    void controllerDrivesWindow();
    void startFailureShowsMessage();
    void serverActionsRememberState();
    void failedStartRemembersStopped();
    void restoreActionFollowsSetting();
    void startWarningShowsMessage();
    void addNodeThroughDialog();
    void deleteNodeAfterConfirmation();
    void deleteNodeFollowsSelection();
    void duplicatesAndPastesNodes();
    void deletesSelectedNodes();
    void renamesNodeFromDialog();
    void switchesLanguageWithoutRestart();
    void configuresAlarmFromDialog();
    void appliesUsersFromDialog();
    void endpointsPageOpensUsersDialog();
    void appliesServerSettingsFromDialog();
    void serverSettingsOfferRestartWhileRunning();
    void usersOfferRestartWhileRunning();
    void refusedVariableChangeShowsMessage();
    void endpointChangesOfferRestart();
    void refusedEndpointChangeShowsMessage();
    void titleShowsDocumentAndChanges();
    void savesAndOpensProjectFiles();
    void recentProjects();
    void openFailureShowsMessage();
    void closingAsksAboutUnsavedChanges();
    void importsAndExportsModels();
    void removesModelAfterConfirmation();
    void deletesCertificateAfterConfirmation();
    void serverCertificateOffersRestartWhileRunning();
    void exportsNamespaceAndLog();
    void panelsFitTheDefaultWindow_data();
    void panelsFitTheDefaultWindow();
};

///
/// \brief Keeps each window test independent of layouts saved by earlier close events.
///
void TestMainWindow::init()
{
    SettingsStore().remove(QStringLiteral("ui/mainWindow"));
}

void TestMainWindow::hasAllPages()
{
    MainWindow window;
    const auto *tabs = child<QTabWidget>(window, "tabWidget");
    const QStringList expected = { QStringLiteral("Overview"), QStringLiteral("Objects"), QStringLiteral("Types"),
                                   QStringLiteral("Namespaces"), QStringLiteral("Endpoints"),
                                   QStringLiteral("Certificates"), QStringLiteral("Sessions"), QStringLiteral("Log") };
    QCOMPARE(tabs->count(), expected.size());
    for (int i = 0; i < expected.size(); ++i)
        QCOMPARE(tabs->tabText(i), expected.at(i));
    QCOMPARE(window.windowTitle(), QStringLiteral("OpenUaSim"));
    QCOMPARE(window.size(), QSize(1400, 930));
    QCOMPARE(window.minimumSize(), QSize(1000, 600));
}

///
/// \brief Opens the product information window through Help and releases it on close.
///
void TestMainWindow::opensAboutDialog()
{
    MainWindow window;
    child<QAction>(window, "actionAbout")->trigger();
    QPointer<AboutDialog> dialog = window.findChild<AboutDialog *>();
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->isModal());
    QVERIFY(dialog->testAttribute(Qt::WA_DeleteOnClose));
    child<QPushButton>(*dialog, "okButton")->click();
    QTRY_VERIFY(dialog.isNull());
}

void TestMainWindow::showsSnapshot()
{
    const ServerSnapshot snapshot = MockData::snapshot();
    MainWindow window;
    window.setSnapshot(snapshot);

    QCOMPARE(child<ElidedLineEdit>(window, "endpointEdit")->text(), snapshot.status.primaryEndpoint);
    const QList<StatusIndicator *> indicators
        = window.findChildren<StatusIndicator *>(QStringLiteral("serverIndicator"));
    QCOMPARE(indicators.size(), 1);
    QVERIFY(qobject_cast<MainStatusBarWidget *>(indicators.first()->parentWidget()));
    QCOMPARE(indicators.first()->status(), StatusKind::Good);
    QVERIFY(!child<QPushButton>(window, "startButton")->isEnabled());
    QVERIFY(child<QPushButton>(window, "stopButton")->isEnabled());
    QCOMPARE(window.logModel()->rowCount(), snapshot.log.size());
}

void TestMainWindow::statusRefreshKeepsEndpointSelection()
{
    const ServerSnapshot snapshot = MockData::snapshot();
    MainWindow window;
    window.setSnapshot(snapshot);
    auto *endpoint = child<QLineEdit>(window, "endpointEdit");
    endpoint->selectAll();

    window.setSnapshot(snapshot);
    QCOMPARE(endpoint->selectedText(), snapshot.status.primaryEndpoint);
}

///
/// \brief Returning from the full log reveals script entries received while the panel was hidden.
///
void TestMainWindow::eventLogShowsScriptMessages()
{
    auto config = TestProject::create();
    config.endpoints.first().port = TestPort::freePort();
    ScriptDefinition script;
    script.enabled = true;
    script.name = "Tank";
    script.trigger = ScriptDefinition::Manual;
    script.source = "for (let i = 0; i < 30; ++i) log.info('Step ' + i);";
    config.scripts = { script };
    ServerController controller;
    controller.setProject(config);
    MainWindow window;
    window.setController(&controller);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(controller.start());
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    auto *panel = child<EventLogWidget>(window, "eventLog");
    auto *view = child<QTableView>(*panel, "logView");
    tabs->setCurrentWidget(child<QWidget>(window, "logPage"));
    QVERIFY(!panel->isVisible());
    QVERIFY(controller.runScript(script.id).isEmpty());
    tabs->setCurrentIndex(0);
    QVERIFY(panel->isVisible());
    const auto *model = view->model();
    const int row = model->rowCount() - 1;
    const auto message = model->index(row, LogModel::ColMessage);
    QCOMPARE(message.data().toString(), QStringLiteral("[Tank] Step 29"));
    QTRY_VERIFY(view->viewport()->rect().intersects(view->visualRect(message)));
    QVERIFY(!view->isColumnHidden(LogModel::ColCategory));
    QCOMPARE(model->index(row, LogModel::ColCategory).data().toString(), QStringLiteral("Script"));
    QVERIFY(controller.runScript(script.id).isEmpty());
    const auto latest = model->index(model->rowCount() - 1, LogModel::ColMessage);
    QVERIFY(latest.row() > row);
    QCOMPARE(latest.data().toString(), QStringLiteral("[Tank] Step 29"));
    QTRY_VERIFY(view->viewport()->rect().intersects(view->visualRect(latest)));
}

void TestMainWindow::eventLogFollowsTab()
{
    MainWindow window;
    window.setSnapshot(MockData::snapshot());
    window.show();
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    auto *eventLog = child<EventLogWidget>(window, "eventLog");

    for (int index : { 0, 1 }) {
        tabs->setCurrentIndex(index);
        QVERIFY(eventLog->isVisible());
        QCOMPARE(eventLog->title(), QStringLiteral("Event Log"));
    }

    tabs->setCurrentWidget(child<QWidget>(window, "logPage"));
    QVERIFY(!eventLog->isVisible());
}

///
/// \brief Covers compact and tall windows when allocating space to the event log.
///
void TestMainWindow::eventLogGetsItsShareOnFirstShow_data()
{
    QTest::addColumn<int>("height");
    QTest::newRow("compact") << 614;
    QTest::newRow("laptop") << 768;
    QTest::newRow("tall") << 930;
}

///
/// \brief Leaves most of the workspace for pages and respects the log's minimum height.
///
void TestMainWindow::eventLogGetsItsShareOnFirstShow()
{
    QFETCH(int, height);
    MainWindow window;
    window.setSnapshot(MockData::snapshot());
    window.resize(1068, height);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    const QList<int> sizes = child<QSplitter>(window, "contentSplitter")->sizes();
    QCOMPARE(sizes.size(), 2);
    const int total = sizes.at(0) + sizes.at(1);
    const auto *eventLog = child<EventLogWidget>(window, "eventLog");
    const int targetHeight = qMax(total / 5, eventLog->minimumSizeHint().height());
    QVERIFY2(sizes.at(1) <= targetHeight,
             qPrintable(QStringLiteral("pages %1, log %2").arg(sizes.at(0)).arg(sizes.at(1))));

    const auto *logView = eventLog->findChild<QTableView *>();
    const int rowHeight = logView->verticalHeader()->defaultSectionSize();
    QVERIFY(sizes.at(1) > targetHeight - rowHeight);
    QVERIFY(logView->viewport()->height() >= rowHeight);
    if (sizes.at(1) > eventLog->minimumSizeHint().height())
        QCOMPARE(logView->viewport()->height() % rowHeight, 0);
}

void TestMainWindow::pagesDoNotBlockTheEventLog()
{
    MainWindow window;
    window.setSnapshot(MockData::snapshot());
    const auto *tabs = child<QTabWidget>(window, "tabWidget");
    for (int i = 0; i < tabs->count(); ++i) {
        QVERIFY2(tabs->widget(i)->minimumSizeHint().height() <= 300,
                 qPrintable(QStringLiteral("%1: %2").arg(tabs->tabText(i))
                                .arg(tabs->widget(i)->minimumSizeHint().height())));
    }
}

void TestMainWindow::statusBarNoteFollowsTab()
{
    const ServerSnapshot snapshot = MockData::snapshot();
    MainWindow window;
    window.setSnapshot(snapshot);
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    auto *bar = window.findChild<MainStatusBarWidget *>();

    QVERIFY(bar->trailingText().isEmpty());
    tabs->setCurrentWidget(child<QWidget>(window, "logPage"));
    QCOMPARE(bar->trailingText(), QStringLiteral("Log entries: %1").arg(snapshot.log.size()));

    window.logModel()->clear();
    QCOMPARE(bar->trailingText(), QStringLiteral("Log entries: 0"));

    tabs->setCurrentIndex(0);
    QVERIFY(bar->trailingText().isEmpty());
}

void TestMainWindow::themeButtonHiddenWithoutTheme()
{
    MainWindow window;
    QVERIFY(child<QToolButton>(window, "themeButton")->isHidden());
    QVERIFY(!child<QMenu>(window, "menuTheme")->menuAction()->isVisible());
}

void TestMainWindow::themeMenuSwitchesTheme()
{
    AppTheme theme;
    theme.setMode(AppTheme::Mode::Light);
    MainWindow window(&theme);

    auto *button = child<QToolButton>(window, "themeButton");
    QVERIFY(!button->isHidden());
    QCOMPARE(button->menu(), child<QMenu>(window, "menuTheme"));
    QVERIFY(button->menu()->menuAction()->isVisible());
    QCOMPARE(button->menu()->actions().size(), 3);
    QVERIFY(child<QAction>(window, "actionThemeLight")->isChecked());

    child<QAction>(window, "actionThemeDark")->trigger();
    QCOMPARE(theme.mode(), AppTheme::Mode::Dark);
    QVERIFY(AppPalette::isDark(QApplication::palette()));
    QVERIFY(!child<QAction>(window, "actionThemeLight")->isChecked());

    child<QAction>(window, "actionThemeSystem")->trigger();
    QCOMPARE(theme.mode(), AppTheme::Mode::System);
}

///
/// \brief Covers both palettes and layout directions of the theme menu button.
///
void TestMainWindow::themeButtonAppearance_data()
{
    QTest::addColumn<bool>("dark");
    QTest::addColumn<bool>("rtl");
    QTest::newRow("light") << false << false;
    QTest::newRow("dark") << true << false;
    QTest::newRow("light-rtl") << false << true;
    QTest::newRow("dark-rtl") << true << true;
}

///
/// \brief Checks icon spacing and distinct interaction feedback without changing menu behaviour.
///
void TestMainWindow::themeButtonAppearance()
{
    QFETCH(bool, dark);
    QFETCH(bool, rtl);
    AppTheme theme;
    MainWindow window(&theme);
    AppStyle style;
    auto *button = child<QToolButton>(window, "themeButton");
    button->setStyle(&style);
    button->setPalette(AppPalette::build(dark));
    button->setLayoutDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
    button->resize(button->sizeHint());
    QCOMPARE(button->iconSize(), QSize(20, 20));
    QVERIFY(button->width() >= button->iconSize().width() + 32);
    QVERIFY(button->height() >= 34);
    QCOMPARE(button->popupMode(), QToolButton::InstantPopup);

    QStyleOptionToolButton option;
    option.initFrom(button);
    option.rect = button->rect();
    option.icon = button->icon();
    option.iconSize = button->iconSize();
    option.features = QStyleOptionToolButton::HasMenu;
    const QList<QStyle::State> states = { QStyle::State_Enabled,
        QStyle::State_Enabled | QStyle::State_MouseOver,
        QStyle::State_Enabled | QStyle::State_Sunken,
        QStyle::State_Enabled | QStyle::State_HasFocus, QStyle::State_None };
    QList<QImage> images;
    for (QStyle::State state : states) {
        QImage image(button->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        option.state = state;
        style.drawComplexControl(QStyle::CC_ToolButton, &option, &painter, button);
        painter.end();
        images.append(image);
    }
    QVERIFY(images[0] != images[1]);
    QVERIFY(images[1] != images[2]);
    QVERIFY(images[0] != images[3]);
    QVERIFY(images[0] != images[4]);
    QVERIFY(images[0].pixelColor(0, 0).alpha() < 20);
    button->setStyle(nullptr);
}

void TestMainWindow::menuBarListsMenus()
{
    MainWindow window;
    QStringList titles;
    for (const QAction *action : window.menuBar()->actions())
        titles.append(action->text());
    QCOMPARE(titles, QStringList({ QStringLiteral("&File"), QStringLiteral("&Server"),
                                   QStringLiteral("&View"), QStringLiteral("&Help") }));
}

void TestMainWindow::viewMenuSwitchesPages()
{
    MainWindow window;
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    const QList<QAction *> actions = child<QMenu>(window, "menuView")->actions().mid(0, tabs->count());

    for (int i = 0; i < tabs->count(); ++i) {
        QCOMPARE(actions.at(i)->text(), tabs->tabText(i));
        QCOMPARE(actions.at(i)->shortcut(), QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + i)));
    }
    QVERIFY(actions.at(0)->isChecked());

    actions.at(2)->trigger();
    QCOMPARE(tabs->currentIndex(), 2);

    tabs->setCurrentIndex(5);
    QVERIFY(actions.at(5)->isChecked());
    QVERIFY(!actions.at(2)->isChecked());
}

void TestMainWindow::eventLogActionTogglesPanel()
{
    MainWindow window;
    window.show();
    auto *eventLog = child<EventLogWidget>(window, "eventLog");
    auto *action = child<QAction>(window, "actionEventLog");
    auto *tabs = child<QTabWidget>(window, "tabWidget");

    action->setChecked(false);
    QVERIFY(!eventLog->isVisible());
    tabs->setCurrentIndex(1);
    QVERIFY(!eventLog->isVisible());

    action->setChecked(true);
    QVERIFY(eventLog->isVisible());

    eventLog->findChild<QToolButton *>(QStringLiteral("closeButton"))->click();
    QVERIFY(!eventLog->isVisible());
    QVERIFY(!action->isChecked());
    action->setChecked(true);

    tabs->setCurrentWidget(child<QWidget>(window, "logPage"));
    QVERIFY(!eventLog->isVisible());
    QVERIFY(!action->isEnabled());
}

///
/// \brief Exercises initial choice, repeat, editor changes and replacement of a running project.
///
void TestMainWindow::runScriptButton()
{
    auto config = TestProject::create();
    config.endpoints.first().port = TestPort::freePort();
    ScriptDefinition first;
    first.name = "Fill & drain";
    first.description = "Reverse the flow";
    first.enabled = true;
    first.source = "log.info('reversed')";
    ScriptDefinition second;
    second.name = "Reset";
    second.enabled = true;
    second.source = "state.set('count', 0)";
    ScriptDefinition automatic;
    automatic.name = "Startup";
    automatic.enabled = true;
    automatic.trigger = ScriptDefinition::OnStart;
    ScriptDefinition disabled;
    disabled.name = "Disabled";
    config.scripts = { first, second, automatic, disabled };
    ServerController controller;
    controller.setProject(config);
    MainWindow window;
    window.setController(&controller);
    window.show();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    auto *button = child<QToolButton>(window, "runScriptButton");
    auto *run = child<QAction>(window, "actionRunScript");
    auto *menu = button->menu();
    auto *manage = child<QAction>(window, "actionScripts");
    QVERIFY(child<QMenu>(window, "menuServer")->actions().contains(run));
    QCOMPARE(run->shortcut(), QKeySequence(Qt::Key_F6));
    QVERIFY(!run->autoRepeat());
    QVERIFY(!run->isEnabled());
    QCOMPARE(button->popupMode(), QToolButton::MenuButtonPopup);
    QVERIFY(button->isEnabled());
    QVERIFY(button->property(AppStyle::menuOnlyProperty).toBool());
    QVERIFY(!menu->actions().first()->isEnabled());
    QVERIFY(manage->isEnabled());
    button->click();
    QVERIFY(!menu->isVisible());
    QVERIFY(controller.start());
    QVERIFY(button->isEnabled());
    QVERIFY(!button->property(AppStyle::menuOnlyProperty).toBool());
    QVERIFY(menu->actions().first()->isEnabled());
    QCOMPARE(menu->actions().size(), 4);
    QCOMPARE(manage->text(), QStringLiteral("Manage Scripts..."));
    const auto serverActions = child<QMenu>(window, "menuServer")->actions();
    const auto index = serverActions.indexOf(manage);
    QVERIFY(index > 0 && index + 2 < serverActions.size());
    QCOMPARE(serverActions.at(index - 1), run);
    QVERIFY(serverActions.at(index + 1)->isSeparator());
    QCOMPARE(serverActions.at(index + 2), child<QAction>(window, "actionServerSettings"));
    QCOMPARE(menu->actions().last(), manage);
    QCOMPARE(menu->actions().first()->toolTip(), first.description);
    QVERIFY(menu->toolTipsVisible());
    button->click();
    QTRY_VERIFY(menu->isVisible());
    QTest::mouseClick(menu, Qt::LeftButton, {}, menu->actionGeometry(menu->actions().first()).center());
    QTRY_VERIFY(!menu->isVisible());
    QCOMPARE(controller.log().last().displayMessage(), QStringLiteral("[Fill & drain] reversed"));
    QVERIFY(button->toolTip().contains(first.name));
    const auto count = controller.log().size();
    button->click();
    QCOMPARE(controller.log().size(), count + 1);
    QTest::keyClick(&window, Qt::Key_F6);
    QTRY_COMPARE(controller.log().size(), count + 2);
    run->trigger();
    QCOMPARE(controller.log().size(), count + 3);
    QCOMPARE(controller.log().last().displayMessage(), QStringLiteral("[Fill & drain] reversed"));
    first.name = "Renamed";
    controller.setScripts({ second, first });
    QVERIFY(button->toolTip().contains(first.name));
    controller.setScripts({ second });
    button->click();
    QCOMPARE(controller.log().last().displayMessage(), QStringLiteral("[Reset] Completed."));
    second.source = "throw 'invalid input'";
    controller.setScripts({ second });
    button->click();
    QCOMPARE(controller.log().last().level, LogEntry::Level::Error);
    QVERIFY(controller.log().last().message.contains("invalid input"));
    QVERIFY(!QApplication::activeModalWidget());
    controller.setScripts({ disabled, automatic });
    QVERIFY(!run->isEnabled());
    QVERIFY(button->isEnabled());
    QVERIFY(button->property(AppStyle::menuOnlyProperty).toBool());
    QCOMPARE(menu->actions().size(), 1);
    QCOMPARE(menu->actions().first(), manage);
    QVERIFY(manage->isEnabled());
    QCOMPARE(button->toolTip(), manage->text());
    button->click();
    QVERIFY(!menu->isVisible());
    menu->actions().first()->trigger();
    QTRY_VERIFY(window.findChild<ScriptsDialog *>());
    window.findChild<ScriptsDialog *>()->reject();
    controller.setProject(config);
    QVERIFY(button->isEnabled());
    QVERIFY(!button->property(AppStyle::menuOnlyProperty).toBool());
    QVERIFY(!menu->defaultAction());
    menu->actions().last()->trigger();
    QTRY_VERIFY(window.findChild<ScriptsDialog *>());
    window.findChild<ScriptsDialog *>()->reject();
    controller.stop();
    QVERIFY(!run->isEnabled());
    QVERIFY(button->isEnabled());
    QVERIFY(button->property(AppStyle::menuOnlyProperty).toBool());
    QVERIFY(!menu->actions().first()->isEnabled());
    QVERIFY(manage->isEnabled());
}

void TestMainWindow::toolbarButtonsTriggerMenuActions()
{
    MainWindow window;
    const QList<QPair<const char *, const char *>> pairs = {
        { "addNodeButton", "actionAddNode" },
        { "importModelButton", "actionImportModel" },
        { "saveButton", "actionSaveProject" },
    };
    for (const auto &pair : pairs) {
        QSignalSpy triggered(child<QAction>(window, pair.second), &QAction::triggered);
        child<QPushButton>(window, pair.first)->click();
        QVERIFY2(triggered.count() == 1, pair.first);
    }
}

void TestMainWindow::serverActionsFollowRunningState()
{
    ServerSnapshot snapshot = MockData::snapshot();
    snapshot.status.running = true;
    MainWindow window;
    window.setSnapshot(snapshot);

    QSignalSpy stopped(child<QAction>(window, "actionStopServer"), &QAction::triggered);
    child<QPushButton>(window, "stopButton")->click();
    QCOMPARE(stopped.count(), 1);
    QVERIFY(!child<QAction>(window, "actionStartServer")->isEnabled());
    QVERIFY(child<QAction>(window, "actionRestartServer")->isEnabled());

    snapshot.status.running = false;
    window.setSnapshot(snapshot);
    QVERIFY(child<QPushButton>(window, "startButton")->isEnabled());
    QVERIFY(!child<QPushButton>(window, "stopButton")->isEnabled());
    QVERIFY(!child<QAction>(window, "actionStopServer")->isEnabled());
    QVERIFY(!child<QAction>(window, "actionRestartServer")->isEnabled());
}

void TestMainWindow::controllerDrivesWindow()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    QCOMPARE(child<QLineEdit>(window, "endpointEdit")->text(), project.endpoints.first().url());
    const auto *variables = child<QTreeView>(window, "variablesView");
    QCOMPARE(variables->model()->rowCount(), 3);
    const QString initial = variables->model()->index(0, 1).data().toString();

    child<QPushButton>(window, "startButton")->click();
    QVERIFY(controller.isRunning());
    QVERIFY(!child<QAction>(window, "actionStartServer")->isEnabled());
    QVERIFY(child<QAction>(window, "actionStopServer")->isEnabled());
    QTRY_VERIFY(variables->model()->index(0, 1).data().toString() != initial);
    QVERIFY(window.logModel()->rowCount() > 0);

    child<QAction>(window, "actionRestartServer")->trigger();
    QVERIFY(controller.isRunning());

    child<QPushButton>(window, "stopButton")->click();
    QVERIFY(!controller.isRunning());
    QVERIFY(child<QAction>(window, "actionStartServer")->isEnabled());
}

void TestMainWindow::startFailureShowsMessage()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.clear();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    child<QAction>(window, "actionStartServer")->trigger();
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QCOMPARE(messageText(box), QStringLiteral("No endpoint is enabled"));
    box->close();
}

void TestMainWindow::serverActionsRememberState()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    child<QAction>(window, "actionStartServer")->trigger();
    QVERIFY(controller.isRunning());
    QVERIFY(ServerLaunch::shouldStart());

    child<QAction>(window, "actionStopServer")->trigger();
    QVERIFY(!controller.isRunning());
    QVERIFY(!ServerLaunch::shouldStart());

    child<QAction>(window, "actionStartServer")->trigger();
    QVERIFY(ServerLaunch::shouldStart());
}

void TestMainWindow::failedStartRemembersStopped()
{
    ServerLaunch::remember(true);
    ProjectConfig project = TestProject::create();
    project.endpoints.clear();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    child<QAction>(window, "actionStartServer")->trigger();
    QVERIFY(!ServerLaunch::shouldStart());
    if (auto *box = window.findChild<MessageDialog *>())
        box->close();
}

void TestMainWindow::restoreActionFollowsSetting()
{
    ServerLaunch::setRestoreEnabled(true);
    {
        MainWindow window;
        auto *action = child<QAction>(window, "actionRestoreServerState");
        QVERIFY(action->isCheckable());
        QVERIFY(action->isChecked());
        action->trigger();
        QVERIFY(!ServerLaunch::isRestoreEnabled());
    }
    MainWindow window;
    auto *action = child<QAction>(window, "actionRestoreServerState");
    QVERIFY(!action->isChecked());
    action->trigger();
    QVERIFY(ServerLaunch::isRestoreEnabled());
}

void TestMainWindow::startWarningShowsMessage()
{
    ServerController controller;
    MainWindow window;
    window.setController(&controller);

    emit controller.startWarning(QStringLiteral("Secure endpoints dropped"));
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QCOMPARE(messageText(box), QStringLiteral("Secure endpoints dropped"));
    box->close();
}

void TestMainWindow::addNodeThroughDialog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");
    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Tank_01.Level")));

    child<QAction>(window, "actionAddNode")->trigger();
    auto *dialog = window.findChild<AddNodeDialog *>();
    QVERIFY(dialog);
    QCOMPARE(dialog->parentId(), QStringLiteral("ns=1;s=Tank_01"));
    child<QComboBox>(*dialog, "kindCombo")->setCurrentIndex(2);
    child<QLineEdit>(*dialog, "browseNameEdit")->setText(QStringLiteral("Outlet"));
    dialog->accept();

    const QString id = QStringLiteral("ns=1;s=FactoryLine_01.Tank_01.Outlet");
    QVERIFY(ProjectNodes::find(controller.project().nodes, id));
    QCOMPARE(page->currentNodeId(), id);
}

void TestMainWindow::deleteNodeAfterConfirmation()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    QVERIFY(child<ObjectsPage>(window, "objectsPage")->selectNode(QStringLiteral("ns=1;s=Pump_01")));

    child<QAction>(window, "actionDeleteNode")->trigger();
    auto *question = window.findChild<MessageDialog *>();
    QVERIFY(question);
    child<QPushButton>(*question, "cancelButton")->click();
    QVERIFY(ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Pump_01")));

    QTRY_VERIFY(!window.findChild<MessageDialog *>());
    child<QAction>(window, "actionDeleteNode")->trigger();
    child<QPushButton>(*window.findChild<MessageDialog *>(), "actionButton")->click();
    QVERIFY(!ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Pump_01")));
}

void TestMainWindow::deleteNodeFollowsSelection()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    QVERIFY(!child<QAction>(window, "actionDeleteNode")->isEnabled());
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");

    QVERIFY(page->selectNode(QStringLiteral("i=85")));
    QVERIFY(!child<QAction>(window, "actionDeleteNode")->isEnabled());
    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Motor_01")));
    QVERIFY(child<QAction>(window, "actionDeleteNode")->isEnabled());
    QVERIFY(child<QAction>(window, "actionRenameNode")->isEnabled());
    QVERIFY(page->selectNode(QStringLiteral("i=85")));
    QVERIFY(!child<QAction>(window, "actionRenameNode")->isEnabled());
}

void TestMainWindow::duplicatesAndPastesNodes()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");
    auto *paste = child<QAction>(window, "actionPasteNode");
    QVERIFY(!paste->isEnabled());

    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Motor_01")));
    child<QAction>(window, "actionDuplicateNode")->trigger();
    const QString duplicate = page->currentNodeId();
    QCOMPARE(ProjectNodes::find(controller.project().nodes, duplicate)->browseName, QStringLiteral("Motor_01_copy"));
    QCOMPARE(ProjectNodes::parentId(controller.project().nodes, duplicate), QStringLiteral("ns=1;s=FactoryLine_01"));

    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Motor_01.Speed")));
    child<QAction>(window, "actionCopyNode")->trigger();
    QVERIFY(paste->isEnabled());
    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Pump_01")));
    paste->trigger();
    const QString pasted = page->currentNodeId();
    QCOMPARE(ProjectNodes::parentId(controller.project().nodes, pasted), QStringLiteral("ns=1;s=Pump_01"));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, pasted)->browseName, QStringLiteral("Speed"));
}

void TestMainWindow::deletesSelectedNodes()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");
    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Motor_01")));
    auto *tree = child<QTreeView>(window, "addressTree");
    const QModelIndexList pump = tree->model()->match(tree->model()->index(0, 0), ItemRoles::Id,
                                                      QStringLiteral("ns=1;s=Pump_01"), 1,
                                                      Qt::MatchExactly | Qt::MatchRecursive);
    QCOMPARE(pump.size(), 1);
    tree->selectionModel()->select(pump.first(), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QCOMPARE(page->selectedNodeIds().size(), 2);

    child<QAction>(window, "actionDeleteNode")->trigger();
    auto *question = window.findChild<MessageDialog *>();
    QVERIFY(question);
    QVERIFY(messageText(question).contains(QStringLiteral("2 nodes")));
    child<QPushButton>(*question, "actionButton")->click();
    QVERIFY(!ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Motor_01")));
    QVERIFY(!ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Pump_01")));
    QVERIFY(ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Tank_01")));
}

void TestMainWindow::renamesNodeFromDialog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");
    const QString motor = QStringLiteral("ns=1;s=Motor_01");
    QVERIFY(page->selectNode(motor));

    child<QAction>(window, "actionRenameNode")->trigger();
    auto *dialog = window.findChild<RenameNodeDialog *>();
    QVERIFY(dialog);
    QCOMPARE(dialog->browseName(), QStringLiteral("Motor_01"));
    child<QLineEdit>(*dialog, "nameEdit")->setText(QStringLiteral(" Drive "));
    dialog->accept();
    QCOMPARE(ProjectNodes::find(controller.project().nodes, motor)->browseName, QStringLiteral("Drive"));
    QCOMPARE(page->currentNodeId(), motor);

    QTRY_VERIFY(!window.findChild<RenameNodeDialog *>());
    child<QAction>(window, "actionRenameNode")->trigger();
    dialog = window.findChild<RenameNodeDialog *>();
    child<QLineEdit>(*dialog, "nameEdit")->setText(QStringLiteral("Pump_01"));
    dialog->accept();
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QVERIFY(messageText(box).contains(QStringLiteral("Pump_01")));
    box->close();
    QCOMPARE(ProjectNodes::find(controller.project().nodes, motor)->browseName, QStringLiteral("Drive"));
}

void TestMainWindow::switchesLanguageWithoutRestart()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    window.show();
    QVERIFY(child<ObjectsPage>(window, "objectsPage")->selectNode(QStringLiteral("ns=1;s=Motor_01")));
    auto *variablesTitle = child<QLabel>(window, "variablesTitle");
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    auto *running = child<StatusIndicator>(window, "serverStatusIndicator");
    QCOMPARE(variablesTitle->text(), QStringLiteral("Variables in 'Motor_01'"));

    child<QAction>(window, "actionLanguageRussian")->trigger();
    QCOMPARE(AppLanguage::saved(), AppLanguage::Language::Russian);
    QTRY_COMPARE(child<QMenu>(window, "menuFile")->title(), QStringLiteral("&Файл"));
    QTRY_COMPARE(variablesTitle->text(), QStringLiteral("Переменные «Motor_01»"));
    QCOMPARE(tabs->tabText(tabs->indexOf(child<ObjectsPage>(window, "objectsPage"))), QStringLiteral("Объекты"));
    QTRY_COMPARE(running->text(), QStringLiteral("Остановлен"));
    QVERIFY(child<QAction>(window, "actionLanguageRussian")->isChecked());

    child<QAction>(window, "actionLanguageEnglish")->trigger();
    QTRY_COMPARE(child<QMenu>(window, "menuFile")->title(), QStringLiteral("&File"));
    QTRY_COMPARE(variablesTitle->text(), QStringLiteral("Variables in 'Motor_01'"));
    QTRY_COMPARE(running->text(), QStringLiteral("Stopped"));
    QCOMPARE(AppLanguage::saved(), AppLanguage::Language::English);
}

void TestMainWindow::configuresAlarmFromDialog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    const QString speed = QStringLiteral("ns=1;s=Motor_01.Speed");
    QVERIFY(child<ObjectsPage>(window, "objectsPage")->selectNode(speed));
    const QVariant initialValue = ProjectNodes::find(controller.project().nodes, speed)->initialValue;

    child<QPushButton>(window, "alarmButton")->click();
    auto *dialog = window.findChild<AlarmDialog *>();
    QVERIFY(dialog);
    child<QGroupBox>(*dialog, "alarmGroup")->setChecked(true);
    child<QCheckBox>(*dialog, "highCheck")->setChecked(true);
    child<QDoubleSpinBox>(*dialog, "highSpin")->setValue(1400.0);
    dialog->accept();

    const NodeDefinition *node = ProjectNodes::find(controller.project().nodes, speed);
    QVERIFY(node->alarm.enabled);
    QCOMPARE(node->alarm.high, 1400.0);
    QCOMPARE(node->initialValue, initialValue);
    QCOMPARE(node->simulation.function, SimulationFunction::Sine);
}

void TestMainWindow::appliesUsersFromDialog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);

    child<QAction>(window, "actionUserAccounts")->trigger();
    auto *dialog = window.findChild<UsersDialog *>();
    QVERIFY(dialog);
    child<QPushButton>(*dialog, "addUserButton")->click();
    auto *table = child<QTableWidget>(*dialog, "usersTable");
    table->item(0, 0)->setText(QStringLiteral("operator"));
    table->item(0, 1)->setText(QStringLiteral("secret"));
    dialog->accept();

    QCOMPARE(controller.project().users.size(), 1);
    QCOMPARE(controller.project().users.first().username, QStringLiteral("operator"));
    QVERIFY(!window.findChild<MessageDialog *>());
}

void TestMainWindow::endpointsPageOpensUsersDialog()
{
    ProjectConfig project = TestProject::create();
    project.users = { { QStringLiteral("operator"), QStringLiteral("secret") } };
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    child<QPushButton>(window, "usersButton")->click();
    auto *dialog = window.findChild<UsersDialog *>();
    QVERIFY(dialog);
    QCOMPARE(dialog->users().size(), 1);
    QCOMPARE(dialog->users().first().username, QStringLiteral("operator"));
}

void TestMainWindow::appliesServerSettingsFromDialog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);

    child<QAction>(window, "actionServerSettings")->trigger();
    auto *dialog = window.findChild<ServerSettingsDialog *>();
    QVERIFY(dialog);
    child<QLineEdit>(*dialog, "applicationUriEdit")->setText(QStringLiteral("urn:test:line"));
    child<QSpinBox>(*dialog, "maxSessionsSpin")->setValue(7);
    dialog->accept();

    QCOMPARE(controller.project().server.applicationUri, QStringLiteral("urn:test:line"));
    QCOMPARE(controller.project().server.maxSessions, 7);
    QVERIFY(!window.findChild<MessageDialog *>());
}

void TestMainWindow::serverSettingsOfferRestartWhileRunning()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);
    QVERIFY(controller.start());

    child<QAction>(window, "actionServerSettings")->trigger();
    auto *dialog = window.findChild<ServerSettingsDialog *>();
    QVERIFY(dialog);
    child<QSpinBox>(*dialog, "maxSessionsSpin")->setValue(7);
    dialog->accept();

    QCOMPARE(controller.project().server.maxSessions, 7);
    auto *offer = restartOffer(window);
    QVERIFY(offer);
    child<QPushButton>(*offer, "cancelButton")->click();
    QVERIFY(controller.isRunning());
    QVERIFY(controller.isRestartRequired());
}

void TestMainWindow::usersOfferRestartWhileRunning()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);
    QVERIFY(controller.start());

    child<QAction>(window, "actionUserAccounts")->trigger();
    auto *dialog = window.findChild<UsersDialog *>();
    QVERIFY(dialog);
    child<QPushButton>(*dialog, "addUserButton")->click();
    auto *table = child<QTableWidget>(*dialog, "usersTable");
    table->item(0, 0)->setText(QStringLiteral("operator"));
    table->item(0, 1)->setText(QStringLiteral("secret"));
    dialog->accept();

    QCOMPARE(controller.project().users.size(), 1);
    QVERIFY(restartOffer(window));
}

void TestMainWindow::refusedVariableChangeShowsMessage()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    auto *page = child<ObjectsPage>(window, "objectsPage");
    QVERIFY(page->selectNode(QStringLiteral("ns=1;s=Motor_01.Speed")));

    child<QLineEdit>(*page, "displayNameEdit")->setText(QStringLiteral("Running"));
    child<QPushButton>(*page, "applyButton")->click();
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QCOMPARE(messageText(box), QStringLiteral("A sibling is already named 'Running'"));
    box->close();
}

void TestMainWindow::endpointChangesOfferRestart()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);
    window.show();
    QVERIFY(controller.start());

    auto *endpoints = child<EndpointsPage>(window, "endpointsPage");
    const quint16 port = TestPort::freePort();
    child<QSpinBox>(*endpoints, "portSpin")->setValue(port);
    child<QPushButton>(*endpoints, "applyButton")->click();

    QCOMPARE(controller.project().endpoints.first().port, int(port));
    auto *offer = restartOffer(window);
    QVERIFY(offer);
    child<QPushButton>(*offer, "actionButton")->click();
    QVERIFY(controller.isRunning());
    QVERIFY(!controller.isRestartRequired());
    QCOMPARE(child<QLineEdit>(window, "endpointEdit")->text(), QStringLiteral("opc.tcp://%1:%2").arg(project.endpoints.first().hostname).arg(port));
}

void TestMainWindow::refusedEndpointChangeShowsMessage()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.append(project.endpoints.first());
    project.endpoints.last().securityPolicy = QStringLiteral("Basic256Sha256");
    project.endpoints.last().securityMode = QStringLiteral("None");
    ServerController controller;
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);

    auto *endpoints = child<EndpointsPage>(window, "endpointsPage");
    ViewSetup::selectRow(child<QTableView>(*endpoints, "endpointsView"), 1);
    child<QSpinBox>(*endpoints, "portSpin")->setValue(4999);
    child<QPushButton>(*endpoints, "applyButton")->click();

    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QVERIFY(messageText(box).contains(QStringLiteral("pairs security policy")));
    box->close();
    QCOMPARE(controller.project().endpoints.first().port, project.endpoints.first().port);
}

void TestMainWindow::titleShowsDocumentAndChanges()
{
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);

    QCOMPARE(window.windowTitle(), QStringLiteral("OpenUaSim — Untitled[*]"));
    QVERIFY(!window.isWindowModified());
    QVERIFY(controller.removeNode(QStringLiteral("ns=1;s=Pump_01")));
    QVERIFY(window.isWindowModified());

    QTemporaryDir directory;
    QVERIFY(window.saveProjectTo(directory.filePath(QStringLiteral("line.ouasim"))));
    QCOMPARE(window.windowTitle(), QStringLiteral("OpenUaSim — line.ouasim[*]"));
    QVERIFY(!window.isWindowModified());
}

void TestMainWindow::savesAndOpensProjectFiles()
{
    QTemporaryDir directory;
    const QString fileName = directory.filePath(QStringLiteral("line.ouasim"));
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);

    QVERIFY(controller.removeNode(QStringLiteral("ns=1;s=Pump_01")));
    QVERIFY(window.saveProjectTo(fileName));
    document.newProject();
    window.openProjectFile(fileName);
    QTRY_COMPARE(document.fileName(), fileName);
    QVERIFY(!ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Pump_01")));
    QCOMPARE(child<QTreeView>(window, "variablesView")->model()->rowCount(), 3);
}

///
/// \brief Verifies history ordering, failed opens and reopening a path with a menu mnemonic.
///
void TestMainWindow::recentProjects()
{
    SettingsStore().remove(QStringLiteral("project/recentFiles"));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    auto *file = child<QMenu>(window, "menuFile");
    auto *recent = child<QMenu>(window, "menuRecent");
    emit file->aboutToShow();
    QVERIFY(!recent->isEnabled());
    for (int i = 0; i <= 10; ++i)
        QVERIFY(document.saveAs(directory.filePath(QStringLiteral("A&B%1.ouasim").arg(i))));
    QVERIFY(document.save());
    QVERIFY(!document.open(directory.filePath("missing.ouasim")));
    emit file->aboutToShow();
    QVERIFY(recent->isEnabled());
    QCOMPARE(recent->actions().size(), 10);
    QVERIFY(recent->actions().first()->text().endsWith("A&&B10.ouasim"));
    QVERIFY(recent->actions().last()->text().endsWith("A&&B1.ouasim"));
    recent->actions().last()->trigger();
    QTRY_COMPARE(document.fileName(), directory.filePath("A&B1.ouasim"));
    emit file->aboutToShow();
    QCOMPARE(recent->actions().size(), 10);
    QVERIFY(recent->actions().first()->text().endsWith("A&&B1.ouasim"));
}

void TestMainWindow::openFailureShowsMessage()
{
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);

    window.openProjectFile(QStringLiteral("missing.ouasim"));
    QTRY_VERIFY(window.findChild<MessageDialog *>());
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QVERIFY(messageText(box).startsWith(QStringLiteral("Cannot open")));
    box->close();
}

void TestMainWindow::closingAsksAboutUnsavedChanges()
{
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    window.show();
    QVERIFY(controller.removeNode(QStringLiteral("ns=1;s=Pump_01")));

    QTimer::singleShot(0, &window, [&window] {
        child<QPushButton>(*window.findChild<MessageDialog *>(), "cancelButton")->click();
    });
    QVERIFY(!window.close());
    QVERIFY(window.isVisible());

    QTimer::singleShot(0, &window, [&window] {
        child<QPushButton>(*window.findChild<MessageDialog *>(), "alternativeButton")->click();
    });
    QVERIFY(window.close());
}

void TestMainWindow::importsAndExportsModels()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);

    QTemporaryDir directory;
    const QString exported = directory.filePath(QStringLiteral("model.xml"));
    QVERIFY(window.modelActions()->exportModelTo(exported));
    QVERIFY(QFile::exists(exported));

    window.modelActions()->importModelFrom(directory.filePath(QStringLiteral("missing.xml")));
    QTRY_VERIFY(window.findChild<MessageDialog *>());
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QVERIFY(!messageText(box).isEmpty());
    QCOMPARE(box->windowTitle(), QStringLiteral("Model not imported"));
    QVERIFY(child<QProgressBar>(window, "operationProgress")->isHidden());
    QVERIFY(window.centralWidget()->isEnabled());
    QVERIFY(window.menuBar()->isEnabled());
    box->close();
}

void TestMainWindow::removesModelAfterConfirmation()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    QVERIFY(controller.importNodeSet(QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml")));
    MainWindow window;
    window.setController(&controller);
    auto *view = child<QTableView>(window, "namespacesView");
    ViewSetup::selectRow(view, view->model()->rowCount() - 1);

    child<QPushButton>(window, "removeModelButton")->click();
    auto *question = window.findChild<MessageDialog *>();
    QVERIFY(question);
    child<QPushButton>(*question, "cancelButton")->click();
    QCOMPARE(controller.project().nodeSetFiles.size(), 1);

    QTRY_VERIFY(!window.findChild<MessageDialog *>());
    child<QPushButton>(window, "removeModelButton")->click();
    child<QPushButton>(*window.findChild<MessageDialog *>(), "actionButton")->click();
    QVERIFY(controller.project().nodeSetFiles.isEmpty());
    QCOMPARE(view->model()->rowCount(), controller.snapshot().namespaces.size());
}

void TestMainWindow::deletesCertificateAfterConfirmation()
{
    QTemporaryDir directory;
    ServerController controller;
    controller.pki().store().setRoot(directory.path());
    controller.setProject(TestProject::create());
    QVERIFY(controller.pki().importCertificate(QStringLiteral(OUASIM_TEST_DATA_DIR "/pki/client.der"),
                                               CertificateInfo::Category::Trusted));
    const CertificateInfo certificate = controller.pki().certificates().first();
    MainWindow window;
    window.setController(&controller);

    child<QPushButton>(window, "deleteButton")->click();
    auto *question = window.findChild<MessageDialog *>();
    QVERIFY(question);
    QCOMPARE(question->windowTitle(), QStringLiteral("Delete Certificate"));
    QCOMPARE(child<QLabel>(*question, "textLabel")->text(),
             QStringLiteral("Delete the certificate '%1'?").arg(certificate.commonName));
    QCOMPARE(child<QLabel>(*question, "detailsLabel")->text(), QStringLiteral("The client will no longer be trusted."));
    QCOMPARE(child<QPushButton>(*question, "actionButton")->text(), QStringLiteral("Delete"));
    child<QPushButton>(*question, "cancelButton")->click();
    QCOMPARE(controller.pki().certificates().size(), 1);

    QTRY_VERIFY(!window.findChild<MessageDialog *>());
    child<QPushButton>(window, "deleteButton")->click();
    child<QPushButton>(*window.findChild<MessageDialog *>(), "actionButton")->click();
    QVERIFY(controller.pki().certificates().isEmpty());
}

void TestMainWindow::serverCertificateOffersRestartWhileRunning()
{
    QTemporaryDir directory;
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.pki().store().setRoot(directory.path());
    controller.setProject(project);
    MainWindow window;
    window.setController(&controller);
    QVERIFY(controller.start());

    QVERIFY(controller.pki().importCertificate(QStringLiteral(OUASIM_TEST_DATA_DIR "/pki/client.der"),
                                               CertificateInfo::Category::Trusted));
    QVERIFY(!window.findChild<MessageDialog *>());

    QVERIFY(controller.pki().installServerCertificate(QStringLiteral(OUASIM_TEST_DATA_DIR "/pki/server.cert.pem"),
                                                      QStringLiteral(OUASIM_TEST_DATA_DIR "/pki/server.key.pem")));
    QVERIFY(restartOffer(window));
}

void TestMainWindow::exportsNamespaceAndLog()
{
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);

    QTemporaryDir directory;
    const QString model = directory.filePath(QStringLiteral("namespace.xml"));
    QVERIFY(window.modelActions()->exportNamespaceTo(model, controller.snapshot().namespaces.value(1).uri));
    QVERIFY(QFile::exists(model));

    const QString log = directory.filePath(QStringLiteral("log.csv"));
    QVERIFY(window.exportLogTo(log, controller.log()));
    QVERIFY(QFile::exists(log));

    QVERIFY(!window.exportLogTo(directory.filePath(QStringLiteral("no/such/dir/log.csv")), controller.log()));
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QCOMPARE(box->windowTitle(), QStringLiteral("Log not exported"));
    box->close();
}

void TestMainWindow::panelsFitTheDefaultWindow_data()
{
    QTest::addColumn<int>("language");
    QTest::addColumn<QFont>("font");
    QFont font = QApplication::font();
    if (QFontDatabase::families().contains(QStringLiteral("Segoe UI")))
        font = QFont(QStringLiteral("Segoe UI"), 9);
    QTest::newRow("English") << int(AppLanguage::Language::English) << font;
    QTest::newRow("Russian") << int(AppLanguage::Language::Russian) << font;
    if (QFontDatabase::families().contains(QStringLiteral("DejaVu Sans"))) {
        QFont linuxFont(QStringLiteral("DejaVu Sans"));
        linuxFont.setPixelSize(13);
        QTest::newRow("Russian-DejaVu") << int(AppLanguage::Language::Russian) << linuxFont;
    }
}

void TestMainWindow::panelsFitTheDefaultWindow()
{
    QFETCH(int, language);
    AppLanguage::apply(*QCoreApplication::instance(), AppLanguage::Language(language));
    QCoreApplication::processEvents();
    QFETCH(QFont, font);

    // Last in the suite: the application style and font change for every widget.
    const QString previousStyle = QApplication::style()->name();
    const QFont previousFont = QApplication::font();
    QApplication::setStyle(new AppStyle);
    QApplication::setFont(font);

    QStringList overflowing;
    {
        MainWindow window;
        window.setSnapshot(MockData::snapshot());
        QVERIFY(child<ObjectsPage>(window, "objectsPage")->selectNode(QStringLiteral("ns=2;s=Motor_01.Speed")));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *tabs = child<QTabWidget>(window, "tabWidget");
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            const QList<QScrollArea *> bodies = tabs->widget(i)->findChildren<QScrollArea *>();
            for (const QScrollArea *body : bodies) {
                if (!body->property(AppStyle::panelBodyProperty).toBool() || !body->isVisible())
                    continue;
                const QSize needed = body->widget()->minimumSizeHint();
                const QSize shown = body->viewport()->size();
                if (needed.height() > shown.height() || needed.width() > shown.width())
                    overflowing.append(QStringLiteral("%1/%2: needs %3x%4, shows %5x%6")
                                           .arg(tabs->tabText(i), body->objectName())
                                           .arg(needed.width()).arg(needed.height())
                                           .arg(shown.width()).arg(shown.height()));
            }
        }
        auto *endpoint = child<ElidedLineEdit>(window, "endpointEdit");
        endpoint->setText(QStringLiteral("opc.tcp://DESKTOP-ABC1234:48400"));
        if (endpoint->isElided() || endpoint->width() < 280)
            overflowing.append(QStringLiteral("endpointEdit: %1 px").arg(endpoint->width()));
    }

    QApplication::setFont(previousFont);
    QApplication::setStyle(previousStyle);
    AppLanguage::apply(*QCoreApplication::instance(), AppLanguage::Language::English);
    QVERIFY2(overflowing.isEmpty(), qPrintable(overflowing.join(QStringLiteral("; "))));
}

///
/// \brief Covers every page that has resizable panes.
///
void TestMainWindow::pagesKeepSidePaneWidths_data()
{
    QTest::addColumn<QString>("pageName");
    QTest::newRow("Objects") << QStringLiteral("objectsPage");
    QTest::newRow("Types") << QStringLiteral("typesPage");
    QTest::newRow("Namespaces") << QStringLiteral("namespacesPage");
    QTest::newRow("Endpoints") << QStringLiteral("endpointsPage");
    QTest::newRow("Certificates") << QStringLiteral("certificatesPage");
    QTest::newRow("Sessions") << QStringLiteral("sessionsPage");
    QTest::newRow("Log") << QStringLiteral("logPage");
}

///
/// \brief Checks that only the middle panes, or the first of two, absorb extra window width.
///
void TestMainWindow::pagesKeepSidePaneWidths()
{
    QFETCH(QString, pageName);

    MainWindow window;
    window.setSnapshot(MockData::snapshot());
    window.resize(1333, 842);
    auto *tabs = child<QTabWidget>(window, "tabWidget");
    auto *page = window.findChild<QWidget *>(pageName);
    QVERIFY(page);
    tabs->setCurrentWidget(page);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *splitter = child<QSplitter>(*page, "splitter");
    QCoreApplication::processEvents();
    const QList<int> initial = splitter->sizes();
    window.resize(1900, 1000);
    QTRY_VERIFY(splitter->sizes() != initial);
    const QList<int> grown = splitter->sizes();
    QCOMPARE(grown.last(), initial.last());
    if (grown.size() > 2)
        QCOMPARE(grown.first(), initial.first());

    window.resize(1333, 842);
    QTRY_COMPARE(splitter->sizes(), initial);
}

///
/// \brief A shell request takes precedence over session restoration and can be followed by another.
///
void TestMainWindow::shellProjectOverridesLast()
{
    QTemporaryDir directory;
    const QString last = directory.filePath(QStringLiteral("last.ouasim"));
    const QString selected = directory.filePath(QStringLiteral("Линия 1.ouasim"));
    QVERIFY(ProjectFile::save(TestProject::create(), last));
    QVERIFY(ProjectFile::save(TestProject::create(), selected));
    SettingsStore().setValue(QStringLiteral("project/lastFile"), last);
    ServerLaunch::remember(false);
    MainWindow window;
    window.requestProject(selected);
    window.loadStartupProject();
    QTRY_VERIFY_WITH_TIMEOUT(window.modelActions(), 15000);
    QVERIFY(window.windowTitle().contains(QStringLiteral("Линия 1.ouasim")));
    QCOMPARE(SettingsStore().value(QStringLiteral("project/lastFile")).toString(), selected);
    window.requestProject(last);
    QTRY_VERIFY(window.windowTitle().contains(QStringLiteral("last.ouasim")));
}

///
/// \brief A failed explicit launch reports the error and keeps the fallback server stopped.
///
void TestMainWindow::missingShellProject()
{
    QTemporaryDir directory;
    ServerLaunch::setRestoreEnabled(true);
    ServerLaunch::remember(true);
    MainWindow window;
    window.requestProject(directory.filePath(QStringLiteral("missing.ouasim")));
    window.loadStartupProject();
    QTRY_VERIFY_WITH_TIMEOUT(window.modelActions(), 15000);
    QVERIFY(window.windowTitle().contains(QStringLiteral("Untitled")));
    QVERIFY(child<QAction>(window, "actionStartServer")->isEnabled());
    auto *box = window.findChild<MessageDialog *>();
    QVERIFY(box);
    QVERIFY(messageText(box).startsWith(QStringLiteral("Cannot open")));
    box->close();
    ServerLaunch::remember(false);
}

///
/// \brief Cancelling an external open preserves edits to the current project.
///
void TestMainWindow::cancelShellProject()
{
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("other.ouasim"));
    QVERIFY(ProjectFile::save(TestProject::create(), path));
    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    QVERIFY(controller.removeNode(QStringLiteral("ns=1;s=Pump_01")));
    window.requestProject(path);
    bool cancelled = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<MessageDialog *>();
        if (dialog)
            cancelled = dialog->close();
    });
    QTRY_VERIFY(cancelled);
    QVERIFY(document.isModified());
    QVERIFY(document.fileName().isEmpty());
}

///
/// \brief Checks the loading indicator, GUI responsiveness and server restoration with the saved endpoints.
///
void TestMainWindow::startupRestoresProject()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = directory.filePath(QStringLiteral("startup.ouasim"));
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    project.nodeSetFiles = { qEnvironmentVariable("OUASIM_TEST_LARGE_NODESET",
                                                 QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml")) };
    QVERIFY(ProjectFile::save(project, fileName));
    SettingsStore().setValue(QStringLiteral("project/lastFile"), fileName);
    ServerLaunch::setRestoreEnabled(true);
    ServerLaunch::remember(true);
    QTest::failOnWarning(QRegularExpression(QStringLiteral("QObject::(startTimer|killTimer|moveToThread).*")));
    MainWindow window;
    window.show();
    QElapsedTimer clock;
    clock.start();
    window.loadStartupProject();
    const qint64 indicatorDelay = clock.elapsed();
    window.loadStartupProject();
    QVERIFY(!window.findChild<QProgressDialog *>());
    auto *bar = window.findChild<MainStatusBarWidget *>();
    QVERIFY(bar);
    auto *progress = child<QProgressBar>(*bar, "operationProgress");
    QVERIFY(progress->isVisible());
    QCOMPARE(progress->minimum(), progress->maximum());
    QVERIFY(progress->width() <= 120);
    QCOMPARE(child<QLabel>(*bar, "progressLabel")->text(), QStringLiteral("Loading project…"));
    QVERIFY(child<QToolButton>(*bar, "cancelImportButton")->isHidden());
    QVERIFY(!window.centralWidget()->isEnabled());
    QVERIFY(!window.menuBar()->isEnabled());
    QVERIFY(!window.modelActions());
    QTimer heartbeat;
    qint64 longestPause = 0;
    connect(&heartbeat, &QTimer::timeout, &window, [&] { longestPause = qMax(longestPause, clock.restart()); });
    heartbeat.start(10);
    QTRY_VERIFY_WITH_TIMEOUT(window.modelActions(), 180000);
    longestPause = qMax(longestPause, clock.elapsed());
    if (qEnvironmentVariableIsSet("OUASIM_TEST_LARGE_NODESET"))
        qInfo() << "Indicator delay (ms)" << indicatorDelay << "Longest GUI pause (ms)" << longestPause;
    QVERIFY(longestPause < 3000);
    QVERIFY(progress->isHidden());
    QVERIFY(window.centralWidget()->isEnabled());
    QVERIFY(window.menuBar()->isEnabled());
    QVERIFY(window.windowTitle().contains(QStringLiteral("startup.ouasim")));
    QVERIFY(!window.isWindowModified());
    QVERIFY(child<QLineEdit>(window, "endpointEdit")->text().contains(QString::number(project.endpoints.first().port)));
    QVERIFY(child<QAction>(window, "actionStopServer")->isEnabled());
    ServerLaunch::remember(false);
    QVERIFY(window.close());
}

///
/// \brief A missing last file must leave the default project usable.
///
void TestMainWindow::startupFallsBackToDefault()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SettingsStore().setValue(QStringLiteral("project/lastFile"), directory.filePath(QStringLiteral("missing.ouasim")));
    ServerLaunch::remember(false);
    MainWindow window;
    window.show();
    window.loadStartupProject();
    QTRY_VERIFY_WITH_TIMEOUT(window.modelActions(), 15000);
    QVERIFY(window.windowTitle().contains(QStringLiteral("Untitled")));
    QVERIFY(child<QAction>(window, "actionStartServer")->isEnabled());
    QVERIFY(window.saveProjectTo(directory.filePath(QStringLiteral("default.ouasim"))));
}

///
/// \brief Shutdown can precede delivery of the queued startup completion.
///
void TestMainWindow::closeDuringStartup()
{
    SettingsStore().remove(QStringLiteral("project/lastFile"));
    MainWindow window;
    window.show();
    window.loadStartupProject();
    QCoreApplication::processEvents();
    QVERIFY(window.close());
}

///
/// \brief Opening any project runs in the background with the same status bar indicator as startup.
///
void TestMainWindow::openProjectRunsInBackground()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = directory.filePath(QStringLiteral("opened.ouasim"));
    ProjectConfig next = TestProject::create();
    next.endpoints.first().port = TestPort::freePort();
    next.nodeSetFiles = { qEnvironmentVariable("OUASIM_TEST_LARGE_NODESET",
                                               QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml")) };
    QVERIFY(ProjectFile::save(next, fileName));

    ProjectConfig initial = TestProject::create();
    initial.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(initial);
    QVERIFY(controller.start());
    ProjectDocument document(&controller);

    QTest::failOnWarning(QRegularExpression(QStringLiteral("QObject::(startTimer|killTimer|moveToThread).*")));
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    window.show();
    QCoreApplication::processEvents();

    QSignalSpy finished(&document, &ProjectDocument::openFinished);
    QElapsedTimer clock;
    clock.start();
    qint64 longestPause = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &window, [&] { longestPause = qMax(longestPause, clock.restart()); });
    heartbeat.start(10);

    window.openProjectFile(fileName);
    QVERIFY(!window.findChild<QProgressDialog *>());
    auto *bar = window.findChild<MainStatusBarWidget *>();
    QVERIFY(bar);
    auto *progress = child<QProgressBar>(*bar, "operationProgress");
    QVERIFY(progress->isVisible());
    QCOMPARE(progress->minimum(), progress->maximum());
    QCOMPARE(progress->width(), 120);
    QCOMPARE(child<QLabel>(*bar, "progressLabel")->text(), QStringLiteral("Loading project…"));
    QVERIFY(child<QToolButton>(*bar, "cancelImportButton")->isHidden());
    QVERIFY(!window.centralWidget()->isEnabled());
    QVERIFY(!window.menuBar()->isEnabled());

    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 180000);
    longestPause = qMax(longestPause, clock.elapsed());
    QVERIFY(longestPause < 3000);
    QCOMPARE(finished.first().first().toString(), QString());
    QVERIFY(progress->isHidden());
    QVERIFY(window.centralWidget()->isEnabled());
    QVERIFY(window.menuBar()->isEnabled());
    QVERIFY(window.windowTitle().contains(QStringLiteral("opened.ouasim")));
    QVERIFY(!window.isWindowModified());
    QVERIFY(controller.isRunning());
    QVERIFY(child<QLineEdit>(window, "endpointEdit")->text().contains(QString::number(next.endpoints.first().port)));
    const QString oldPort = QString::number(initial.endpoints.first().port);
    for (int row = 0; row < window.logModel()->rowCount(); ++row)
        QVERIFY(!window.logModel()->index(row, LogModel::ColMessage).data().toString().contains(oldPort));
    controller.stop();
}

///
/// \brief Closing the window while a project is loading in the background must not stall.
///
void TestMainWindow::closeDuringProjectOpen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString fileName = directory.filePath(QStringLiteral("closing.ouasim"));
    ProjectConfig next = TestProject::create();
    next.nodeSetFiles = { QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml") };
    QVERIFY(ProjectFile::save(next, fileName));

    ServerController controller;
    ProjectDocument document(&controller);
    document.newProject();
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    window.show();
    window.openProjectFile(fileName);
    QCoreApplication::processEvents();
    QVERIFY(window.close());
}

class ProgressPaintProbe : public QObject
{
public:
    QRegion firstPaint;

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

///
/// \brief Record the first paint region without forcing a render through grab().
///
bool ProgressPaintProbe::eventFilter(QObject *, QEvent *event)
{
    if (event->type() == QEvent::Paint && firstPaint.isEmpty())
        firstPaint = static_cast<QPaintEvent *>(event)->region();
    return false;
}

///
/// \brief Verify the whole indicator is painted before loading the next project.
///
void TestMainWindow::reopeningProjectPaintsFullProgress()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString first = dir.filePath(QStringLiteral("first.ouasim"));
    const QString next = dir.filePath(QStringLiteral("next.ouasim"));
    const ProjectConfig project = TestProject::create();
    QVERIFY(ProjectFile::save(project, first));
    QVERIFY(ProjectFile::save(project, next));

    ServerController controller;
    ProjectDocument document(&controller);
    MainWindow window;
    window.setController(&controller);
    window.setDocument(&document);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.openProjectFile(first);
    QTRY_COMPARE(document.fileName(), first);

    auto *progress = child<QProgressBar>(window, "operationProgress");
    auto *label = child<QLabel>(window, "progressLabel");
    QVERIFY(progress->isHidden());
    ProgressPaintProbe probe;
    progress->installEventFilter(&probe);
    window.openProjectFile(next);
    QCOMPARE(progress->size(), QSize(120, 14));
    QCOMPARE(progress->x() - label->geometry().right() - 1, 14);
    QCOMPARE(probe.firstPaint, QRegion(progress->rect()));
    QTRY_COMPARE(document.fileName(), next);
}

///
/// \brief Exercise both ways to cancel without a modal dialog.
///
void TestMainWindow::cancelImportFromStatusBar_data()
{
    QTest::addColumn<bool>("keyboard");
    QTest::newRow("button") << false;
    QTest::newRow("escape") << true;
}

///
/// \brief Cancellation keeps the project locked until the worker has rolled back.
///
void TestMainWindow::cancelImportFromStatusBar()
{
    QFETCH(bool, keyboard);
    ServerController controller;
    controller.setProject(TestProject::create());
    MainWindow window;
    window.setController(&controller);
    window.show();
    QCoreApplication::processEvents();
    auto *bar = window.findChild<MainStatusBarWidget *>();
    QVERIFY(bar);
    auto *cancel = child<QToolButton>(*bar, "cancelImportButton");
    auto *progress = child<QProgressBar>(*bar, "operationProgress");
    auto *label = child<QLabel>(*bar, "progressLabel");
    QSignalSpy finished(&controller, &ServerController::importFinished);
    window.modelActions()->importModelFrom(QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml"));
    QVERIFY(cancel->isVisible() && cancel->isEnabled());
    bar->layout()->activate();
    QCOMPARE(cancel->geometry().left() - progress->geometry().right() - 1, 2);
    QVERIFY(!cancel->icon().isNull());
    QVERIFY(cancel->text().isEmpty());
    QCOMPARE(cancel->toolTip(), QStringLiteral("Cancel import (Esc)"));
    QCOMPARE(cancel->accessibleName(), QStringLiteral("Cancel import"));
    QVERIFY(label->text().contains(QStringLiteral("mixer.NodeSet2.xml")));
    QVERIFY(child<QLabel>(*bar, "trailingLabel")->isHidden());
    QSignalSpy newProject(child<QAction>(window, "actionNewProject"), &QAction::triggered);
    QTest::keyClick(&window, Qt::Key_N, Qt::ControlModifier);
    QVERIFY(newProject.isEmpty());
    if (keyboard)
        QTest::keyClick(&window, Qt::Key_Escape);
    else
        cancel->click();
    QVERIFY(cancel->isHidden());
    QVERIFY(progress->isVisible());
    QCOMPARE(label->text(), QStringLiteral("Cancelling…"));
    QVERIFY(!window.centralWidget()->isEnabled());
    QVERIFY(!window.close());
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(controller.project().nodeSetFiles.isEmpty());
    QVERIFY(progress->isHidden());
    QVERIFY(child<QLabel>(*bar, "trailingLabel")->isVisible());
    QVERIFY(window.centralWidget()->isEnabled());
    QVERIFY(window.menuBar()->isEnabled());
}

void TestMainWindow::importWhileRunning()
{
    ProjectConfig project = TestProject::create();
    project.endpoints.first().port = TestPort::freePort();
    ServerController controller;
    controller.setProject(project);
    QVERIFY(controller.start());
    MainWindow window;
    window.setController(&controller);
    window.show();
    QSignalSpy finished(&controller, &ServerController::importFinished);
    const QString path = qEnvironmentVariable("OUASIM_TEST_LARGE_NODESET",
                                              QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml"));
    QElapsedTimer clock;
    clock.start();
    qint64 longestPause = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &window, [&] { longestPause = qMax(longestPause, clock.restart()); });
    heartbeat.start(50);
    window.modelActions()->importModelFrom(path);
    QVERIFY(!window.findChild<QProgressDialog *>());
    auto *progress = child<QProgressBar>(window, "operationProgress");
    QVERIFY(progress->isVisible());
    QVERIFY(!window.menuBar()->isEnabled());
    QVERIFY(!window.centralWidget()->isEnabled());
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 180000);
    longestPause = qMax(longestPause, clock.elapsed());
    if (qEnvironmentVariableIsSet("OUASIM_TEST_LARGE_NODESET"))
        qInfo() << "Longest GUI pause (ms)" << longestPause;
    QVERIFY(longestPause < 3000);
    QCOMPARE(finished.first().first().toString(), QString());
    QVERIFY(controller.isRunning());
    QCOMPARE(controller.project().nodeSetFiles.size(), 1);
    QVERIFY(progress->isHidden());
    QVERIFY(window.centralWidget()->isEnabled());
    QVERIFY(window.menuBar()->isEnabled());
    controller.stop();
}

QTEST_MAIN(TestMainWindow)
#include "test_mainwindow.moc"
