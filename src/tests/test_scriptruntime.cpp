// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include <QTest>
#include "scripting/scriptruntime.h"

class TestScriptRuntime : public QObject
{
    Q_OBJECT

private slots:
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
