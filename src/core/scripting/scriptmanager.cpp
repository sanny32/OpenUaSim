// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptmanager.cpp
/// \brief Dispatches script events without exposing server objects to worker threads.
///

#include "scriptmanager.h"
#include "server/addressspace.h"
#include "data/methodinfo.h"
#include "project/methodstatuses.h"
#include "simulation/valuecast.h"
#include <QUaServer>
#include "server/logmapper.h"
#include <QScopedValueRollback>
#include <QtConcurrentRun>

///
/// \brief Observes writes to managed variables for active script bindings.
///
ScriptManager::ScriptManager(AddressSpace *space)
    : _space(space)
{
    connect(space, &AddressSpace::variableWritten, this, &ScriptManager::written);
}

///
/// \brief Returns active bindings keyed by script ID without sampling server variables.
///
QHash<QUuid, ScriptManager::Status> ScriptManager::statuses() const
{
    QHash<QUuid, Status> result;
    result.reserve(_bindings.size());
    for (const auto &binding : _bindings)
        result.insert(binding.script.id, binding.status);
    return result;
}

///
/// \brief Starts enabled bindings and optionally delivers the server start event.
///
void ScriptManager::activate(const QList<ScriptDefinition> &scripts, bool starting)
{
    reset();
    _clock.start();
    for (const auto &script : scripts) {
        if (!script.enabled)
            continue;
        Binding &binding = _bindings.emplaceBack();
        binding.script = script;
        binding.status.trigger = script.trigger;
        if (script.trigger == ScriptDefinition::Periodic) {
            binding.timer = new QTimer(this);
            connect(binding.timer, &QTimer::timeout, this, &ScriptManager::scheduled);
            binding.timer->start(qMax(10, script.intervalMs));
        } else if (script.trigger == ScriptDefinition::OnWrite || script.trigger == ScriptDefinition::OnChange) {
            binding.previous = _space->value(_space->scriptTarget(script.nodeId));
        }
    }
    emit activityChanged();
    if (starting) {
        for (auto &binding : _bindings) {
            if (binding.script.trigger == ScriptDefinition::OnStart)
                execute(binding);
        }
    }
}

///
/// \brief Drops pending results and in-memory script state.
///
void ScriptManager::reset()
{
    for (auto &binding : _bindings) {
        delete binding.timer;
        delete binding.pending;
    }
    _bindings.clear();
    emit activityChanged();
}

///
/// \brief Delivers the stop event before releasing the session.
///
void ScriptManager::stop()
{
    for (auto &binding : _bindings) {
        if (binding.script.trigger == ScriptDefinition::OnStop)
            execute(binding);
    }
    reset();
}

///
/// \brief Runs an enabled manual script and returns its diagnostic.
///
QString ScriptManager::runManual(const QUuid &id)
{
    for (auto &binding : _bindings) {
        if (binding.script.id == id && binding.script.trigger == ScriptDefinition::Manual)
            return execute(binding);
    }
    return tr("No enabled manual script with this ID.");
}

///
/// \brief Samples elapsed time at dispatch, skipping overlapping timer ticks.
///
ScriptRuntime::Context ScriptManager::context(Binding &binding)
{
    ++binding.status.runs;
    binding.status.lastRun = QTime::currentTime();
    binding.status.running = true;
    binding.status.error.clear();
    emit activityChanged();
    ScriptRuntime::Context event;
    event.values = _space->scriptValues();
    event.state = binding.state;
    event.nodeId = binding.script.nodeId;
    const auto now = _clock.elapsed();
    event.elapsed = now / 1000.0;
    event.dt = (now - binding.last) / 1000.0;
    binding.last = now;
    return event;
}

///
/// \brief Dispatches at most one worker per periodic binding.
///
void ScriptManager::scheduled()
{
    for (auto &binding : _bindings) {
        if (binding.timer != sender() || binding.pending)
            continue;
        binding.pending = new QFutureWatcher<ScriptRuntime::Result>(this);
        connect(binding.pending, &QFutureWatcherBase::finished, this, &ScriptManager::completed);
        binding.pending->setFuture(QtConcurrent::run(ScriptRuntime::run, binding.script.source, context(binding)));
        return;
    }
}

///
/// \brief Publishes a worker result on the owning server thread.
///
void ScriptManager::completed()
{
    for (auto &binding : _bindings) {
        if (binding.pending != sender())
            continue;
        const auto result = binding.pending->result();
        binding.pending->deleteLater();
        binding.pending = nullptr;
        if (!publish(binding, result).isEmpty())
            binding.timer->stop();
        return;
    }
}

///
/// \brief Tracks previous values even for script writes, suppressing recursive triggers.
///
void ScriptManager::written(const QString &id, const QVariant &value, bool client)
{
    for (auto &binding : _bindings) {
        const auto type = binding.script.trigger;
        if ((type != ScriptDefinition::OnWrite && type != ScriptDefinition::OnChange)
            || _space->scriptTarget(binding.script.nodeId) != id)
            continue;
        const QVariant previous = binding.previous;
        binding.previous = value;
        if (_publishing || (type == ScriptDefinition::OnWrite ? !client : previous == value))
            continue;
        auto event = context(binding);
        event.value = value;
        event.oldValue = previous;
        publish(binding, ScriptRuntime::run(binding.script.source, event));
    }
}

///
/// \brief Runs a synchronous lifecycle or manual event.
///
QString ScriptManager::execute(Binding &binding)
{
    return publish(binding, ScriptRuntime::run(binding.script.source, context(binding)));
}

///
/// \brief Rejects the entire write set on a missing target or failed type conversion.
///
QString ScriptManager::publish(Binding &binding, const ScriptRuntime::Result &result)
{
    QString error = result.error;
    QHash<QString, QVariant> changes;
    for (auto it = result.writes.cbegin(); it != result.writes.cend(); ++it) {
        const auto target = _space->scriptTarget(it.key());
        const auto typed = _space->scriptValue(target, it.value());
        if (!typed.isValid()) {
            error = tr("Invalid value or target %1").arg(it.key());
            break;
        }
        changes.insert(target, typed);
    }
    binding.status.running = false;
    binding.status.error = error;
    emit activityChanged();
    if (!error.isEmpty()) {
        log(binding, LogEntry::Level::Error, error);
        return error;
    }
    binding.state = result.state;
    QScopedValueRollback<bool> guard(_publishing, true);
    for (auto it = changes.cbegin(); it != changes.cend(); ++it)
        _space->setValue(it.key(), it.value());
    if (!changes.isEmpty())
        emit valuesChanged(changes);
    if (binding.script.trigger == ScriptDefinition::Manual && result.messages.isEmpty())
        log(binding, LogEntry::Level::Info, tr("Completed."));
    for (const auto &item : result.messages) {
        const auto fields = item.toList();
        const auto severity = fields.value(0).toString();
        const auto level = severity == "error" ? LogEntry::Level::Error
            : severity == "warn" ? LogEntry::Level::Warning : LogEntry::Level::Info;
        log(binding, level, fields.value(1).toString());
    }
    return {};
}

///
/// \brief Identifies the script in the shared log.
///
void ScriptManager::log(const Binding &binding, LogEntry::Level level, const QString &message)
{
    auto entry = LogMapper::entry(level, LogEntry::Category::Script, message);
    entry.source = binding.script.name;
    emit logged(entry);
}

///
/// \brief Answers a bound method or leaves the declarative scenario in control.
///
std::optional<quint32> ScriptManager::call(const MethodInfo &method, const QVariantList &inputs, QVariantList &outputs, QString &error)
{
    Binding *handler = nullptr;
    for (auto &binding : _bindings) {
        if (binding.script.trigger != ScriptDefinition::OnCall
            || _space->scriptTarget(binding.script.nodeId) != method.nodeId)
            continue;
        if (handler) {
            error = tr("Multiple scripts handle this method.");
            handler->status.error = error;
            binding.status.error = error;
            emit activityChanged();
            return UA_STATUSCODE_BADCONFIGURATIONERROR;
        }
        handler = &binding;
    }
    if (!handler)
        return std::nullopt;

    error.clear();
    const auto status = invoke(*handler, method, inputs, outputs, error);
    handler->status.running = false;
    handler->status.error = error;
    emit activityChanged();
    return status;
}

///
/// \brief Validates the method response before publishing the script's writes.
///
quint32 ScriptManager::invoke(Binding &handler, const MethodInfo &method, const QVariantList &inputs,
                              QVariantList &outputs, QString &error)
{
    auto event = context(handler);
    event.inputs = inputs;
    const auto result = ScriptRuntime::run(handler.script.source, event);
    if (!result.error.isEmpty()) {
        error = result.error;
        log(handler, LogEntry::Level::Error, error);
        return UA_STATUSCODE_BADINTERNALERROR;
    }
    const auto response = result.response.toMap();
    quint32 status = UA_STATUSCODE_GOOD;
    if (response.contains("status") && !MethodStatuses::fromName(response.value("status").toString(), status)) {
        error = tr("Unknown method status.");
        return UA_STATUSCODE_BADCONFIGURATIONERROR;
    }
    if (status & 0x80000000u)
        return status;
    const auto values = response.value("outputs").toList();
    if (values.size() != method.outputs.size()) {
        error = tr("Script output count does not match the method signature.");
        return UA_STATUSCODE_BADTYPEMISMATCH;
    }
    QVariantList typed;
    for (int i = 0; i < values.size(); ++i) {
        const auto &argument = method.outputs.at(i);
        const auto value = ValueCast::fromText(values.at(i).toString(), argument.valueType);
        if (argument.array || !value.isValid() || values.at(i).isNull() || ValueCast::isArray(values.at(i))
            || values.at(i).typeId() == QMetaType::QVariantMap) {
            error = tr("Invalid scalar output for %1").arg(argument.name);
            return UA_STATUSCODE_BADTYPEMISMATCH;
        }
        typed.append(value);
    }
    error = publish(handler, result);
    if (!error.isEmpty())
        return UA_STATUSCODE_BADCONFIGURATIONERROR;
    outputs = typed;
    return status;
}
