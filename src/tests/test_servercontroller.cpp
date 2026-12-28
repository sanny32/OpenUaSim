// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include <QSignalSpy>
#include <QTest>

#include "project/projectnodes.h"
#include "server/servercontroller.h"
#include "server/snapshotbuilder.h"
#include "testport.h"
#include "testproject.h"
#include "uatestclient.h"

Q_DECLARE_METATYPE(LogEntry)
Q_DECLARE_METATYPE(VariableInfo)

namespace {

using Values = QHash<QString, QVariant>;

ProjectConfig project()
{
    ProjectConfig config = TestProject::create();
    config.endpoints.first().port = TestPort::freePort();
    return config;
}

bool logContains(const QList<LogEntry> &log, LogEntry::Category category, const QString &text)
{
    for (const LogEntry &entry : log) {
        if (entry.category == category && entry.displayMessage().contains(text))
            return true;
    }
    return false;
}

}

class TestServerController : public QObject
{
    Q_OBJECT

private slots:
    void scriptSession()
    {
        ServerController controller;
        auto config = project();
        ScriptDefinition script;
        script.name = "Valve";
        script.enabled = true;
        script.trigger = ScriptDefinition::OnStart;
        script.source = "ua.write('ns=1;s=Tank_01.InletValve', true)";
        config.scripts.append(script);
        script.id = QUuid::createUuid();
        script.trigger = ScriptDefinition::OnStop;
        script.source = "ua.write('ns=1;s=Tank_01.InletValve', false)";
        config.scripts.append(script);
        script.id = QUuid::createUuid();
        script.trigger = ScriptDefinition::Manual;
        script.source = "log.info('manual')";
        config.scripts.append(script);
        controller.setProject(config);
        const QString valve = "ns=1;s=Tank_01.InletValve";
        QVERIFY(!controller.runScript(script.id).isEmpty());
        QVERIFY(controller.start());
        QVERIFY(controller.addressSpace().value(valve).toBool());
        auto *manager = controller.addressSpace().scriptManager();
        QCOMPARE(manager->statuses().value(config.scripts.first().id).runs, 1u);
        QCOMPARE(manager->statuses().value(script.id).runs, 0u);
        const auto initial = controller.status().scripts;
        QCOMPARE(initial.total, 3);
        QCOMPARE(initial.completed, 1);
        QCOMPARE(initial.ready, 1);
        QCOMPARE(initial.waiting, 1);
        QVERIFY(controller.runScript(script.id).isEmpty());
        QCOMPARE(manager->statuses().value(script.id).runs, 1u);
        QCOMPARE(controller.status().scripts.completed, 2);
        QCOMPARE(controller.status().scripts.ready, 0);
        QVERIFY(logContains(controller.log(), LogEntry::Category::Script, "[Valve] manual"));
        QVERIFY(controller.restart());
        QVERIFY(controller.addressSpace().value(valve).toBool());
        controller.stop();
        QVERIFY(manager->statuses().isEmpty());
        QCOMPARE(controller.status().scripts.total, 3);
        QCOMPARE(controller.status().scripts.completed, 0);
        QVERIFY(!controller.addressSpace().value(valve).toBool());
        QVERIFY(!controller.runScript(script.id).isEmpty());
    }

    ///
    /// \brief Replacing project scripts on a running server must not replay startup handlers.
    ///
    void replaceActiveScripts()
    {
        ServerController controller;
        auto config = project();
        controller.setProject(config);
        QVERIFY(controller.start());
        ScriptDefinition manual;
        manual.enabled = true;
        manual.name = "Manual";
        manual.source = "log.info('active')";
        ScriptDefinition startup;
        startup.enabled = true;
        startup.name = "Startup";
        startup.trigger = ScriptDefinition::OnStart;
        startup.source = "log.info('started')";
        config.scripts = { manual, startup };
        controller.setProject(config);
        QVERIFY(controller.runScript(manual.id).isEmpty());
        manual.enabled = false;
        controller.setScripts({ manual, startup });
        QVERIFY(!controller.runScript(manual.id).isEmpty());
        QVERIFY(!logContains(controller.log(), LogEntry::Category::Script, "[Startup] started"));
        controller.setScripts(config.scripts);
        QVERIFY(controller.runScript(manual.id).isEmpty());
        controller.setProject(project());
        QVERIFY(!controller.runScript(manual.id).isEmpty());
    }

    void periodicAndWriteScripts()
    {
        ServerController controller;
        auto config = project();
        ScriptDefinition script;
        script.name = "Timer";
        script.enabled = true;
        script.trigger = ScriptDefinition::Periodic;
        script.intervalMs = 20;
        script.source = "if (state.get('ready')) log.info('tick'); state.set('ready', true)";
        config.scripts.append(script);
        script.id = QUuid::createUuid();
        script.trigger = ScriptDefinition::OnWrite;
        script.nodeId = "ns=1;s=Tank_01.InletValve";
        script.source = "if (value && !oldValue) log.info('client')";
        config.scripts.append(script);
        script.id = QUuid::createUuid();
        script.trigger = ScriptDefinition::OnChange;
        script.source = "log.info('changed'); ua.write(nodeId, !value)";
        config.scripts.append(script);
        controller.setProject(config);
        QVERIFY(controller.start());
        QTRY_VERIFY(logContains(controller.log(), LogEntry::Category::Script, "[Timer] tick"));
        UaTestClient client;
        QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
        QSignalSpy updates(&controller, &ServerController::valuesChanged);
        QCOMPARE(client.writeValue(script.nodeId, true), UA_STATUSCODE_GOOD);
        QTRY_VERIFY(logContains(controller.log(), LogEntry::Category::Script, "[Timer] client"));
        QTRY_VERIFY(logContains(controller.log(), LogEntry::Category::Script, "[Timer] changed"));
        QVERIFY(!controller.addressSpace().value(script.nodeId).toBool());
        QVariant lastPublished;
        for (const auto &event : updates) {
            const auto values = event.first().value<Values>();
            if (values.contains(script.nodeId))
                lastPublished = values.value(script.nodeId);
        }
        QCOMPARE(lastPublished, controller.addressSpace().value(script.nodeId));
        controller.setScripts({});
        QCOMPARE(client.writeValue(script.nodeId, true), UA_STATUSCODE_GOOD);
        QVERIFY(controller.addressSpace().value(script.nodeId).toBool());
    }

    ///
    /// \brief A failed timer stops contributing to the active count while other timers keep running.
    ///
    void scriptOverview()
    {
        ServerController controller;
        auto config = project();
        ScriptDefinition timer;
        timer.name = "Active";
        timer.trigger = ScriptDefinition::Periodic;
        timer.enabled = true;
        timer.intervalMs = 1000;
        timer.source = "return 1;";
        ScriptDefinition failing = timer;
        failing.id = QUuid::createUuid();
        failing.name = "Failing";
        failing.source = "throw new Error('test')";
        failing.intervalMs = 20;
        config.scripts = { timer, failing };
        controller.setProject(config);
        QVERIFY(controller.start());
        QTRY_COMPARE(controller.status().scripts.failed, 1);
        QCOMPARE(controller.status().scripts.periodic, 1);
        QCOMPARE(controller.snapshot().status.scripts.failed, 1);
        controller.setScripts({ timer });
        QCOMPARE(controller.status().scripts.failed, 0);
        QCOMPARE(controller.status().scripts.periodic, 1);
        controller.setScripts({});
        QCOMPARE(controller.status().scripts.total, 0);
        QCOMPARE(controller.status().scripts.periodic, 0);
    }

    void setProjectBuildsNodes();
    void setProjectAsyncReplacesProjectAndRestarts();
    void setProjectAssignsMissingIds();
    void setProjectLogsSkippedNodes();
    void startRunsSimulation();
    void stopFreezesSimulation();
    void restartAppliesChangedEndpoints();
    void startFailureIsReported();
    void clientWriteIsLoggedAndAnnounced();
    void sessionsAreForwarded();
    void snapshotIncludesLog();
    void logIsBounded();
    void addNodeRebuildsAddressSpace();
    void addNodeReportsRefusal();
    void removeNodeRebuildsAddressSpace();
    void removeNodesRebuildsOnce();
    void copyNodeDuplicatesSubtree();
    void updateVariableAppliesLiveSettings();
    void updateVariableRenameRebuilds();
    void updateVariableReportsRefusal();
    void updateVariableAppliesInitialValueAndQuality();
    void updateVariableRejectsInvalidInitialValue();
    void updateVariableTogglesHistorizing();
    void alarmChangesAreLoggedAndAnnounced();
    void renameNodeRebuilds();
    void setServerSettingsRequiresRestartWhileRunning();
    void setServerSettingsRejectsInvalidValues_data();
    void setServerSettingsRejectsInvalidValues();
    void setUsersValidatesAndRequiresRestart();
    void setEndpointsWhileStopped();
    void setEndpointsWhileRunningRequiresRestart();
    void setEndpointsRejectsConflicts();
    void setEndpointsAcceptsAllDisabled();
};

void TestServerController::setEndpointsWhileStopped()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy changed(&controller, &ServerController::endpointsChanged);
    QList<EndpointInfo> endpoints = controller.project().endpoints;
    endpoints.first().hostname = QStringLiteral("renamed-host");
    QVERIFY(controller.setEndpoints(endpoints));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(controller.project().endpoints.first().hostname, QStringLiteral("renamed-host"));
    QVERIFY(!controller.isRestartRequired());
}

void TestServerController::setEndpointsWhileRunningRequiresRestart()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy required(&controller, &ServerController::restartRequiredChanged);

    QList<EndpointInfo> endpoints = controller.project().endpoints;
    endpoints.first().port = TestPort::freePort();
    QVERIFY(controller.setEndpoints(endpoints));
    QVERIFY(controller.isRestartRequired());
    QCOMPARE(required.count(), 1);

    QVERIFY(controller.restart());
    QVERIFY(!controller.isRestartRequired());
    QCOMPARE(controller.server().endpointUrl(), endpoints.first().url());
    QCOMPARE(required.count(), 2);
}

void TestServerController::setEndpointsRejectsConflicts()
{
    ServerController controller;
    controller.setProject(project());
    QList<EndpointInfo> endpoints = controller.project().endpoints;
    endpoints.append(endpoints.first());
    endpoints.last().port = endpoints.first().port + 1;
    QString error;
    QVERIFY(!controller.setEndpoints(endpoints, &error));
    QVERIFY(error.contains(QStringLiteral("must share one port")));
    QCOMPARE(controller.project().endpoints.size(), 1);
}

void TestServerController::setEndpointsAcceptsAllDisabled()
{
    ServerController controller;
    controller.setProject(project());
    QList<EndpointInfo> endpoints = controller.project().endpoints;
    endpoints.first().enabled = false;
    QVERIFY(controller.setEndpoints(endpoints));
    QVERIFY(controller.setEndpoints({}));
    QVERIFY(!controller.start());
}

void TestServerController::addNodeRebuildsAddressSpace()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy changed(&controller, &ServerController::projectChanged);

    NodeDefinition outlet;
    outlet.kind = NodeDefinition::Kind::Variable;
    outlet.browseName = QStringLiteral("Outlet");
    const QString id = controller.addNode(QStringLiteral("ns=1;s=Tank_01"), outlet);
    QCOMPARE(id, QStringLiteral("ns=1;s=FactoryLine_01.Tank_01.Outlet"));
    QCOMPARE(changed.count(), 1);
    QVERIFY(controller.addressSpace().hasVariable(id));
    QCOMPARE(controller.addressSpace().nodeCount(), 18);
}

void TestServerController::addNodeReportsRefusal()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy changed(&controller, &ServerController::projectChanged);
    NodeDefinition unnamed;
    QString error;
    QVERIFY(controller.addNode(QString(), unnamed, &error).isEmpty());
    QCOMPARE(error, QStringLiteral("The browse name is empty"));
    QCOMPARE(changed.count(), 0);
}

void TestServerController::removeNodeRebuildsAddressSpace()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.removeNode(QStringLiteral("ns=1;s=Motor_01")));
    QVERIFY(!controller.addressSpace().hasVariable(QStringLiteral("ns=1;s=Motor_01.Speed")));
    QCOMPARE(controller.addressSpace().nodeCount(), 13);
    QVERIFY(!controller.removeNode(QStringLiteral("ns=1;s=Motor_01")));
}

void TestServerController::removeNodesRebuildsOnce()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    QVERIFY(controller.removeNodes({ QStringLiteral("ns=1;s=Motor_01"), QStringLiteral("ns=1;s=Motor_01.Speed"),
                                     QStringLiteral("ns=1;s=Pump_01") }));
    QCOMPARE(structure.count(), 1);
    QCOMPARE(controller.addressSpace().nodeCount(), 9);
    QVERIFY(!controller.removeNodes({ QStringLiteral("ns=1;s=Motor_01") }));
    QCOMPARE(structure.count(), 1);
}

void TestServerController::copyNodeDuplicatesSubtree()
{
    ServerController controller;
    controller.setProject(project());
    const QString line = QStringLiteral("ns=1;s=FactoryLine_01");
    const QString motor = QStringLiteral("ns=1;s=Motor_01");

    const QString copyId = controller.copyNode(motor, line);
    QVERIFY(!copyId.isEmpty());
    QVERIFY(copyId != motor);
    const NodeDefinition *copy = ProjectNodes::find(controller.project().nodes, copyId);
    QCOMPARE(copy->browseName, QStringLiteral("Motor_01_copy"));
    QCOMPARE(ProjectNodes::parentId(controller.project().nodes, copyId), line);
    QCOMPARE(copy->children.size(), ProjectNodes::find(controller.project().nodes, motor)->children.size());
    QVERIFY(controller.addressSpace().hasVariable(copy->children.first().nodeId));
    QCOMPARE(controller.addressSpace().nodeCount(), 17 + 1 + int(copy->children.size()));

    const QString intoPump = controller.copyNode(QStringLiteral("ns=1;s=Motor_01.Speed"), QStringLiteral("ns=1;s=Pump_01"));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, intoPump)->browseName, QStringLiteral("Speed"));

    QString error;
    QVERIFY(controller.copyNode(QStringLiteral("ns=1;s=None"), line, &error).isEmpty());
    QCOMPARE(error, QStringLiteral("There is no node 'ns=1;s=None'"));
    QVERIFY(controller.copyNode(motor, QStringLiteral("ns=1;s=Motor_01.Speed"), &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("cannot hold child nodes")));
}

void TestServerController::updateVariableAppliesLiveSettings()
{
    ServerController controller;
    controller.addressSpace().setIconImages([](const QString &icon) { return icon.toLatin1(); });
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    QSignalSpy variable(&controller, &ServerController::variableChanged);

    VariableInfo valve = SnapshotBuilder::variableInfo(
        *ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Tank_01.InletValve")),
        controller.addressSpace());
    valve.icon = QStringLiteral("droplet");
    valve.access = QStringLiteral("Read");
    valve.simulation.function = SimulationFunction::Square;
    valve.simulation.intervalMs = 50;
    QVERIFY(controller.updateVariable(valve));

    QCOMPARE(structure.count(), 0);
    QCOMPARE(variable.count(), 1);
    QCOMPARE(variable.first().first().value<VariableInfo>().access, QStringLiteral("Read"));
    QCOMPARE(variable.first().first().value<VariableInfo>().icon, QStringLiteral("droplet"));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, valve.nodeId)->icon, QStringLiteral("droplet"));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, valve.nodeId)->simulation.function,
             SimulationFunction::Square);

    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
    QVERIFY(client.writeValue(valve.nodeId, true) != UA_STATUSCODE_GOOD);
    QVariant icon;
    QCOMPARE(client.readValue(valve.nodeId + QStringLiteral(".Icon"), icon), UA_STATUSCODE_GOOD);
    QCOMPARE(icon.toByteArray(), QByteArrayLiteral("droplet"));
    QVERIFY(controller.snapshot().variables.value(valve.nodeId).isEmpty());
}

void TestServerController::updateVariableRenameRebuilds()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy structure(&controller, &ServerController::projectChanged);

    VariableInfo level;
    level.nodeId = QStringLiteral("ns=1;s=Tank_01.Level");
    level.displayName = QStringLiteral("FillLevel");
    level.dataType = QStringLiteral("Float");
    level.access = QStringLiteral("Read/Write");
    QVERIFY(controller.updateVariable(level));
    QCOMPARE(structure.count(), 1);
    QCOMPARE(controller.addressSpace().value(level.nodeId).typeId(), int(QMetaType::Float));

    level.arrayLength = 2;
    QVERIFY(controller.updateVariable(level));
    QCOMPARE(structure.count(), 2);
    QCOMPARE(controller.addressSpace().value(level.nodeId).toList().size(), 2);
}

void TestServerController::updateVariableReportsRefusal()
{
    ServerController controller;
    controller.setProject(project());
    VariableInfo unknown;
    unknown.nodeId = QStringLiteral("ns=1;s=None");
    QString error;
    QVERIFY(!controller.updateVariable(unknown, &error));
    QCOMPARE(error, QStringLiteral("'ns=1;s=None' is not a variable"));
}

void TestServerController::updateVariableAppliesInitialValueAndQuality()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    const QString nodeId = QStringLiteral("ns=1;s=Tank_01.Level");

    VariableInfo level = SnapshotBuilder::variableInfo(*ProjectNodes::find(controller.project().nodes, nodeId),
                                                       controller.addressSpace());
    level.simulation.function = SimulationFunction::None;
    level.initialValue = QStringLiteral("75.5");
    level.configuredQuality = VariableInfo::Quality::Uncertain;
    QVERIFY(controller.updateVariable(level));

    QCOMPARE(structure.count(), 0);
    const NodeDefinition *stored = ProjectNodes::find(controller.project().nodes, nodeId);
    QCOMPARE(stored->initialValue, QVariant(75.5));
    QCOMPARE(stored->quality, VariableInfo::Quality::Uncertain);
    QCOMPARE(controller.addressSpace().value(nodeId), QVariant(75.5));
    QCOMPARE(controller.addressSpace().quality(nodeId), VariableInfo::Quality::Uncertain);

    level.initialValue = QVariant();
    level.configuredQuality = VariableInfo::Quality::Good;
    QVERIFY(controller.updateVariable(level));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, nodeId)->initialValue, QVariant(75.5));
    QCOMPARE(controller.addressSpace().quality(nodeId), VariableInfo::Quality::Good);
}

void TestServerController::updateVariableRejectsInvalidInitialValue()
{
    ServerController controller;
    controller.setProject(project());
    const QString nodeId = QStringLiteral("ns=1;s=Tank_01.Level");
    VariableInfo level = SnapshotBuilder::variableInfo(*ProjectNodes::find(controller.project().nodes, nodeId),
                                                       controller.addressSpace());
    level.dataType = QStringLiteral("Int16");
    level.initialValue = QStringLiteral("40000");
    QString error;
    QVERIFY(!controller.updateVariable(level, &error));
    QCOMPARE(error, QStringLiteral("'40000' is not a Int16 value"));
    QCOMPARE(ProjectNodes::find(controller.project().nodes, nodeId)->dataType, QStringLiteral("Double"));
}

void TestServerController::updateVariableTogglesHistorizing()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    QSignalSpy changed(&controller, &ServerController::variableChanged);
    const QString nodeId = QStringLiteral("ns=1;s=Tank_01.Level");

    VariableInfo level = SnapshotBuilder::variableInfo(*ProjectNodes::find(controller.project().nodes, nodeId),
                                                       controller.addressSpace());
    QVERIFY(level.historizing);
    level.simulation.function = SimulationFunction::None;
    level.historizing = false;
    QVERIFY(controller.updateVariable(level));
    QCOMPARE(structure.count(), 0);
    QVERIFY(!ProjectNodes::find(controller.project().nodes, nodeId)->historizing);
    QVERIFY(!changed.last().first().value<VariableInfo>().historizing);
    QTest::qWait(5);
    QVERIFY(controller.addressSpace().setValue(nodeId, 61.0));

    level.historizing = true;
    QVERIFY(controller.updateVariable(level));
    QVERIFY(ProjectNodes::find(controller.project().nodes, nodeId)->historizing);
    QVERIFY(changed.last().first().value<VariableInfo>().historizing);
    QTest::qWait(5);
    QVERIFY(controller.addressSpace().setValue(nodeId, 62.0));
    QTest::qWait(5);
    QVERIFY(controller.addressSpace().setValue(nodeId, 63.0));

    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
    QVariantList history;
    QCOMPARE(client.readHistory(nodeId, history), UA_STATUSCODE_GOOD);
    QVERIFY(history.size() >= 2);
    QVERIFY(!history.contains(61.0));
    QCOMPARE(history.mid(history.size() - 2), QVariantList({ 62.0, 63.0 }));
}

void TestServerController::alarmChangesAreLoggedAndAnnounced()
{
    ServerController controller;
    controller.setProject(project());
    const QString nodeId = QStringLiteral("ns=1;s=Tank_01.Level");
    VariableInfo level = SnapshotBuilder::variableInfo(*ProjectNodes::find(controller.project().nodes, nodeId),
                                                       controller.addressSpace());
    level.simulation.function = SimulationFunction::None;
    level.alarm.enabled = true;
    level.alarm.highEnabled = true;
    level.alarm.high = 90.0;
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    QVERIFY(controller.updateVariable(level));
    QCOMPARE(structure.count(), 1);
    QVERIFY(ProjectNodes::find(controller.project().nodes, nodeId)->alarm == level.alarm);

    QSignalSpy changed(&controller, &ServerController::variableChanged);
    QVERIFY(controller.addressSpace().setValue(nodeId, 95.0));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().first().value<VariableInfo>().alarmState, QStringLiteral("High"));
    QVERIFY(logContains(controller.log(), LogEntry::Category::DataChanges, QStringLiteral("Alarm of Level is active: High")));

    QVERIFY(controller.addressSpace().setValue(nodeId, 20.0));
    QVERIFY(changed.last().first().value<VariableInfo>().alarmState.isEmpty());
    QVERIFY(logContains(controller.log(), LogEntry::Category::DataChanges, QStringLiteral("returned to normal")));

    level.alarm.high = -1.0;
    level.alarm.lowEnabled = true;
    level.alarm.low = 0.0;
    QString error;
    QVERIFY(!controller.updateVariable(level, &error));
    QVERIFY(error.contains(QStringLiteral("must rise")));
}

void TestServerController::renameNodeRebuilds()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy structure(&controller, &ServerController::projectChanged);
    QSignalSpy edited(&controller, &ServerController::projectEdited);

    QVERIFY(controller.renameNode(QStringLiteral("ns=1;s=Motor_01"), QStringLiteral("Drive")));
    QCOMPARE(structure.count(), 1);
    QCOMPARE(edited.count(), 1);
    QCOMPARE(ProjectNodes::find(controller.project().nodes, QStringLiteral("ns=1;s=Motor_01"))->browseName,
             QStringLiteral("Drive"));
    QVERIFY(controller.addressSpace().hasVariable(QStringLiteral("ns=1;s=Motor_01.Speed")));

    QString error;
    QVERIFY(!controller.renameNode(QStringLiteral("ns=1;s=Motor_01"), QStringLiteral("Pump_01"), &error));
    QCOMPARE(error, QStringLiteral("A sibling is already named 'Pump_01'"));
    QCOMPARE(structure.count(), 1);
}

void TestServerController::setServerSettingsRequiresRestartWhileRunning()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy edited(&controller, &ServerController::projectEdited);

    ServerSettings settings = controller.project().server;
    settings.applicationName = QStringLiteral("Line Simulator");
    settings.maxSessions = 5;
    QVERIFY(controller.setServerSettings(settings));
    QCOMPARE(edited.count(), 1);
    QCOMPARE(controller.project().server.applicationName, QStringLiteral("Line Simulator"));
    QVERIFY(!controller.isRestartRequired());

    QVERIFY(controller.start());
    settings.applicationUri = QStringLiteral("urn:test:line");
    QVERIFY(controller.setServerSettings(settings));
    QVERIFY(controller.isRestartRequired());
    QCOMPARE(controller.status().applicationUri, QStringLiteral("urn:test:line"));
}

void TestServerController::setServerSettingsRejectsInvalidValues_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("uri");
    QTest::addColumn<int>("maxSessions");
    QTest::addColumn<int>("historyValues");
    QTest::addColumn<int>("historyMinutes");
    QTest::addColumn<QString>("error");

    QTest::newRow("name") << " " << "urn:x" << 1 << 1 << 0 << "The application name is empty";
    QTest::newRow("uri") << "Sim" << "" << 1 << 1 << 0 << "The application URI is empty";
    QTest::newRow("zero sessions") << "Sim" << "urn:x" << 0 << 1 << 0
                                   << "The session limit must be between 1 and 65535";
    QTest::newRow("too many") << "Sim" << "urn:x" << 65536 << 1 << 0
                              << "The session limit must be between 1 and 65535";
    QTest::newRow("no history") << "Sim" << "urn:x" << 1 << 0 << 0
                                << "The history must keep between 1 and 1000000 values";
    QTest::newRow("too much history") << "Sim" << "urn:x" << 1 << kMaxHistoryValues + 1 << 0
                                      << "The history must keep between 1 and 1000000 values";
    QTest::newRow("negative retention") << "Sim" << "urn:x" << 1 << 1 << -1
                                        << "The history retention must be between 0 and 10080 minutes";
    QTest::newRow("long retention") << "Sim" << "urn:x" << 1 << 1 << kMaxHistoryAgeMinutes + 1
                                    << "The history retention must be between 0 and 10080 minutes";
}

void TestServerController::setServerSettingsRejectsInvalidValues()
{
    QFETCH(QString, name);
    QFETCH(QString, uri);
    QFETCH(int, maxSessions);
    QFETCH(int, historyValues);
    QFETCH(int, historyMinutes);
    QFETCH(QString, error);

    ServerController controller;
    controller.setProject(project());
    QSignalSpy edited(&controller, &ServerController::projectEdited);
    QString actual;
    QVERIFY(!controller.setServerSettings({ name, uri, maxSessions, { historyValues, historyMinutes } }, &actual));
    QCOMPARE(actual, error);
    QCOMPARE(edited.count(), 0);
    QCOMPARE(controller.project().server.applicationName, QStringLiteral("OpenUaSim"));
}

void TestServerController::setUsersValidatesAndRequiresRestart()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy edited(&controller, &ServerController::projectEdited);

    QString error;
    QVERIFY(!controller.setUsers({ { QStringLiteral("op"), QString() }, { QStringLiteral("op"), QString() } }, &error));
    QCOMPARE(error, QStringLiteral("The user name 'op' is used more than once"));
    QVERIFY(!controller.setUsers({ { QStringLiteral(" "), QString() } }, &error));
    QCOMPARE(error, QStringLiteral("A user account has no user name"));
    QCOMPARE(edited.count(), 0);

    QVERIFY(controller.setUsers({ { QStringLiteral("op"), QStringLiteral("pw") } }));
    QCOMPARE(edited.count(), 1);
    QCOMPARE(controller.project().users.size(), 1);
    QVERIFY(!controller.isRestartRequired());

    QVERIFY(controller.start());
    QVERIFY(controller.setUsers({}));
    QVERIFY(controller.isRestartRequired());
}

void TestServerController::setProjectBuildsNodes()
{
    ServerController controller;
    QSignalSpy changed(&controller, &ServerController::projectChanged);
    controller.setProject(project());

    QCOMPARE(changed.count(), 1);
    QCOMPARE(controller.addressSpace().nodeCount(), 17);
    QCOMPARE(controller.snapshot().variables.size(), 4);
    QVERIFY(!controller.isRunning());
}

void TestServerController::setProjectAssignsMissingIds()
{
    ProjectConfig config = project();
    config.nodes.first().children.first().children.first().nodeId.clear();
    ServerController controller;
    controller.setProject(config);
    QCOMPARE(controller.project().nodes.first().children.first().children.first().nodeId,
             QStringLiteral("ns=1;s=FactoryLine_01.Motor_01.Speed"));
    QVERIFY(controller.addressSpace().hasVariable(QStringLiteral("ns=1;s=FactoryLine_01.Motor_01.Speed")));
}

void TestServerController::setProjectLogsSkippedNodes()
{
    ProjectConfig config = project();
    config.nodes.first().children.first().children.first().dataType = QStringLiteral("Guid");
    ServerController controller;
    controller.setProject(config);
    QVERIFY(logContains(controller.log(), LogEntry::Category::Server,
                        QStringLiteral("Node skipped: FactoryLine_01/Motor_01/Speed: unsupported data type 'Guid'")));
}

void TestServerController::startRunsSimulation()
{
    ServerController controller;
    controller.setProject(project());
    QSignalSpy running(&controller, &ServerController::runningChanged);
    QSignalSpy values(&controller, &ServerController::valuesChanged);

    QVERIFY(controller.start());
    QVERIFY(controller.isRunning());
    QCOMPARE(running.count(), 1);
    QTRY_VERIFY(values.count() > 0);
    QVERIFY(controller.status().running);
}

void TestServerController::stopFreezesSimulation()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy values(&controller, &ServerController::valuesChanged);
    QTRY_VERIFY(values.count() > 0);

    controller.stop();
    QVERIFY(!controller.isRunning());
    values.clear();
    QTest::qWait(300);
    QCOMPARE(values.count(), 0);
}

void TestServerController::restartAppliesChangedEndpoints()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());

    ProjectConfig changed = controller.project();
    changed.endpoints.first().port = TestPort::freePort();
    controller.setProject(changed);
    QVERIFY(controller.restart());
    QCOMPARE(controller.server().endpointUrl(), changed.endpoints.first().url());

    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
}

void TestServerController::startFailureIsReported()
{
    ProjectConfig config = project();
    config.endpoints.clear();
    ServerController controller;
    controller.setProject(config);
    QSignalSpy failed(&controller, &ServerController::startFailed);

    QVERIFY(!controller.start());
    QCOMPARE(failed.count(), 1);
    QVERIFY(logContains(controller.log(), LogEntry::Category::Server, QStringLiteral("No endpoint is enabled")));
}

void TestServerController::clientWriteIsLoggedAndAnnounced()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy values(&controller, &ServerController::valuesChanged);

    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
    QCOMPARE(client.writeValue(QStringLiteral("ns=1;s=Tank_01.InletValve"), true), UA_STATUSCODE_GOOD);

    QTRY_VERIFY(logContains(controller.log(), LogEntry::Category::DataChanges,
                            QStringLiteral("to ns=1;s=Tank_01.InletValve")));
    bool announced = false;
    for (const QList<QVariant> &arguments : std::as_const(values))
        announced = announced || arguments.first().value<Values>().contains(QStringLiteral("ns=1;s=Tank_01.InletValve"));
    QVERIFY(announced);
}

void TestServerController::sessionsAreForwarded()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    QSignalSpy sessions(&controller, &ServerController::sessionsChanged);

    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
    QTRY_VERIFY(sessions.count() > 0);
    QCOMPARE(controller.sessions().size(), 1);
    QCOMPARE(controller.status().clientsConnected, 1);
}

void TestServerController::snapshotIncludesLog()
{
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    const ServerSnapshot snapshot = controller.snapshot();
    QCOMPARE(snapshot.log.size(), controller.log().size());
    QVERIFY(logContains(snapshot.log, LogEntry::Category::Server, QStringLiteral("Server started")));
}

void TestServerController::logIsBounded()
{
    ProjectConfig config = project();
    config.endpoints.clear();
    ServerController controller;
    controller.setProject(config);
    for (int i = 0; i < ServerController::kLogLimit + 10; ++i)
        controller.start();
    QCOMPARE(controller.log().size(), ServerController::kLogLimit);
}

void TestServerController::setProjectAsyncReplacesProjectAndRestarts()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral("QObject::(startTimer|killTimer|moveToThread).*")));
    ServerController controller;
    controller.setProject(project());
    QVERIFY(controller.start());
    const QString oldUrl = controller.server().endpointUrl();
    QVERIFY(logContains(controller.log(), LogEntry::Category::Server, oldUrl));

    ProjectConfig next = project();
    next.nodes.first().browseName = QStringLiteral("Line_Async");
    next.endpoints.first().port = TestPort::freePort();
    next.nodeSetFiles = { QStringLiteral(OUASIM_TEST_DATA_DIR "/mixer.NodeSet2.xml") };
    QSignalSpy changed(&controller, &ServerController::projectChanged);
    QSignalSpy loaded(&controller, &ServerController::projectLoaded);
    QSignalSpy cleared(&controller, &ServerController::logCleared);

    controller.setProjectAsync(next);
    QCOMPARE(cleared.size(), 1);
    QVERIFY(loaded.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(loaded.size(), 1, 15000);
    QCOMPARE(changed.size(), 1);
    QVERIFY(controller.isRunning());
    QCOMPARE(controller.project().nodes.first().browseName, QStringLiteral("Line_Async"));
    QCOMPARE(controller.server().endpointUrl(), next.endpoints.first().url());
    QCOMPARE(controller.project().nodeSetFiles.size(), 1);
    QVERIFY(!logContains(controller.log(), LogEntry::Category::Server, oldUrl));
    QVERIFY(!logContains(controller.log(), LogEntry::Category::Server, QStringLiteral("Server stopped")));
    QVERIFY(logContains(controller.log(), LogEntry::Category::Server, next.endpoints.first().url()));

    // Unloading models recreates QUaServer on the owner thread so restarting and client writes still work.
    ProjectConfig plain = project();
    plain.endpoints.first().port = TestPort::freePort();
    loaded.clear();
    controller.setProjectAsync(plain);
    QTRY_COMPARE_WITH_TIMEOUT(loaded.size(), 1, 15000);
    QVERIFY(controller.isRunning());
    QVERIFY(controller.project().nodeSetFiles.isEmpty());
    UaTestClient client;
    QCOMPARE(client.connect(controller.server().endpointUrl()), UA_STATUSCODE_GOOD);
}

QTEST_GUILESS_MAIN(TestServerController)

#include "test_servercontroller.moc"
