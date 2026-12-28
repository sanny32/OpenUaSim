// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include <QTest>
#include "project/projectfile.h"
#include "scripting/scriptruntime.h"

class TestScriptRuntime : public QObject
{
    Q_OBJECT

private slots:
    ///
    /// \brief Exercises the tank example with the variable values stored in the project.
    ///
    void tankCycle()
    {
        const auto loaded = ProjectFile::load(QFINDTESTDATA("../../examples/tank-cycle.ouasim"));
        QVERIFY2(loaded.ok(), qPrintable(loaded.error));
        QCOMPARE(loaded.project.nodes.size(), 1);
        ScriptRuntime::Context context;
        for (const auto &node : loaded.project.nodes.first().children)
            context.values.insert(node.nodeId, node.initialValue);
        QMap<int, QString> scripts;
        for (const auto &script : loaded.project.scripts) {
            QVERIFY(script.enabled);
            scripts.insert(script.trigger, script.source);
            if (script.trigger == ScriptDefinition::OnChange)
                QCOMPARE(script.nodeId, QStringLiteral("ns=1;s=Tank.Running"));
        }

        const auto cycle = scripts.value(ScriptDefinition::Periodic);
        context.dt = 0.5;
        auto step = ScriptRuntime::run(cycle, context);
        QVERIFY2(step.error.isEmpty(), qPrintable(step.error));
        QCOMPARE(step.writes.value("ns=1;s=Tank.LevelPercent").toDouble(), 23.0);
        context.values.insert(step.writes);
        const auto reverse = ScriptRuntime::run(scripts.value(ScriptDefinition::Manual), context);
        QCOMPARE(reverse.writes.value("ns=1;s=Tank.Filling"), QVariant(false));
        context.values.insert(reverse.writes);
        context.dt = 1;
        step = ScriptRuntime::run(cycle, context);
        QCOMPARE(step.writes.value("ns=1;s=Tank.LevelPercent").toDouble(), 20.0);
        QCOMPARE(step.writes.value("ns=1;s=Tank.Filling"), QVariant(true));
        context.values.insert(step.writes);
        context.dt = 11;
        step = ScriptRuntime::run(cycle, context);
        QCOMPARE(step.writes.value("ns=1;s=Tank.LevelPercent").toDouble(), 80.0);
        QCOMPARE(step.writes.value("ns=1;s=Tank.Filling"), QVariant(false));

        context.values["ns=1;s=Tank.Running"] = false;
        context.value = false;
        QCOMPARE(ScriptRuntime::run(scripts.value(ScriptDefinition::OnChange), context).messages.size(), 1);
        const auto paused = ScriptRuntime::run(cycle, context);
        QVERIFY2(paused.error.isEmpty(), qPrintable(paused.error));
        QVERIFY(paused.writes.isEmpty());
    }

    void events()
    {
        ScriptRuntime::Context context;
        context.values["speed"] = 3;
        context.dt = 2;
        const auto result = ScriptRuntime::run(R"(
            ua.write('speed', ua.read('speed') * dt);
            state.set('last', ua.read('speed'));
            log.info('ok');
            return { outputs: [ua.exists('speed')] };
        )", context);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.writes.value("speed").toInt(), 6);
        QCOMPARE(context.values.value("speed").toInt(), 3);
        QCOMPARE(result.state.value("last").toInt(), 6);
        QCOMPARE(result.messages.size(), 1);
        QCOMPARE(result.response.toMap().value("outputs").toList(), QVariantList { true });
    }

    void failures()
    {
        QVERIFY(ScriptRuntime::check("while (true) {}").isEmpty());
        QVERIFY(!ScriptRuntime::check("const = ;").isEmpty());
        ScriptRuntime::Context context;
        context.values["x"] = 1;
        for (const auto *source : { "ua.write('x', 2); ua.read('missing')", "ua.write('x', NaN)",
                                   "throw 'error'", "while (true) {}" }) {
            const auto result = ScriptRuntime::run(source, context);
            QVERIFY2(!result.error.isEmpty(), source);
            QVERIFY(result.writes.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(TestScriptRuntime)
#include "test_scriptruntime.moc"
