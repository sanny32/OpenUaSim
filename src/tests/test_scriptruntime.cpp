// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include <QFile>
#include <QTest>
#include "scripting/scriptruntime.h"

class TestScriptRuntime : public QObject
{
    Q_OBJECT

private slots:
    void guideExample()
    {
        QFile guide(QFINDTESTDATA("../../docs/scripts.html"));
        QVERIFY2(guide.open(QIODevice::ReadOnly), qPrintable(guide.errorString()));
        const auto html = QString::fromUtf8(guide.readAll());
        const auto source = html.section("<pre><code>", 1, 1).section("</code></pre>", 0, 0);
        const QString valve = "ns=1;s=Tank_01.InletValve";
        ScriptRuntime::Context context;
        for (bool open : { false, true }) {
            context.values[valve] = open;
            const auto result = ScriptRuntime::run(source, context);
            QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
            QCOMPARE(result.writes.value(valve), QVariant(!open));
            QCOMPARE(result.messages.size(), 1);
            QCOMPARE(result.messages.first().toList().value(1).toString(), open ? "Inlet closed" : "Inlet open");
        }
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
