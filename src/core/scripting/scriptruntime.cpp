// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptruntime.cpp
/// \brief Executes synchronous script bodies against private copies of server data.
///

#include "scriptruntime.h"

#include <QJSEngine>
#include <QJsonDocument>
#include <QSemaphore>
#include <thread>

namespace {

const char program[] = R"JS(
(function(source, context) {
    const body = new Function("ua", "log", "state", "nodeId", "value", "oldValue",
                              "inputs", "dt", "elapsed", '"use strict";\n' + source);
    if (!context) return;
    const values = context.values, writes = Object.create(null), messages = [];
    const exists = id => Object.prototype.hasOwnProperty.call(values, id);
    function read(id) {
        if (!exists(id)) throw new Error("Unknown variable " + id);
        return values[id];
    }
    function write(id, value) {
        read(id);
        if (typeof value !== "string" && typeof value !== "boolean" && !Number.isFinite(value))
            throw new TypeError("Expected a finite number, boolean or string");
        writes[id] = values[id] = value;
    }
    function message(level, text) {
        if (messages.length >= 100) throw new Error("Too many log messages");
        messages.push([level, String(text).slice(0, 2048)]);
    }
    const log = { info: s => message("info", s), warn: s => message("warn", s),
                  error: s => message("error", s) };
    const state = { get: key => context.state[key], set: (key, v) => context.state[key] = v };
    const stringify = JSON.stringify;
    try {
        const response = body({read, write, exists}, log, state, context.nodeId, context.value,
                          context.oldValue, context.inputs, context.dt, context.elapsed);
        return stringify({ writes, messages, state: context.state, response });
    } catch (error) {
        throw new Error(String(error) + " (line " + (error && error.lineNumber || "?") + ")");
    }
})
)JS";

///
/// \brief Interrupt from outside the engine thread because a busy script cannot process timer events.
///
ScriptRuntime::Result evaluate(const QString &source, const ScriptRuntime::Context *context)
{
    QJSEngine engine;
    QJSValueList args { source };
    if (context) {
        const QVariantMap data {
            { "values", context->values }, { "state", context->state }, { "nodeId", context->nodeId },
            { "value", context->value }, { "oldValue", context->oldValue }, { "inputs", context->inputs },
            { "dt", context->dt }, { "elapsed", context->elapsed }
        };
        args.append(engine.toScriptValue(data));
    }
    QSemaphore finished;
    std::thread watchdog([&] {
        if (!finished.tryAcquire(1, 100))
            engine.setInterrupted(true);
    });
    ScriptRuntime::Result result;
    QJSValue function = engine.evaluate(QString::fromLatin1(program));
    const auto value = function.call(args);
    if (value.isError()) {
        result.error = value.toString();
    } else if (context && !value.isString()) {
        result.error = QStringLiteral("Script threw: %1").arg(value.toString());
    } else if (context) {
        const auto data = QJsonDocument::fromJson(value.toString().toUtf8()).toVariant().toMap();
        if (data.isEmpty())
            result.error = QStringLiteral("Invalid script result");
        result.writes = data.value("writes").toMap();
        result.state = data.value("state").toMap();
        result.messages = data.value("messages").toList();
        result.response = data.value("response");
    }
    finished.release();
    watchdog.join();
    if (engine.isInterrupted()) {
        result = {};
        result.error = QStringLiteral("Script exceeded 100 ms");
    }
    return result;
}

}

///
/// \brief Compiles a function body without invoking it.
///
QString ScriptRuntime::check(const QString &source)
{
    return evaluate(source, nullptr).error;
}

///
/// \brief Evaluates one event with a fresh global scope and a 100 ms execution budget.
///
ScriptRuntime::Result ScriptRuntime::run(const QString &source, const Context &context)
{
    return evaluate(source, &context);
}
