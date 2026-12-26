// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptmanager.h
/// \brief Session-scoped script scheduling and publication of validated changes.
///

#pragma once

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QTimer>
#include <optional>

struct MethodInfo;
#include "data/logentry.h"
#include "data/scriptdefinition.h"
#include "scriptruntime.h"

class AddressSpace;

class ScriptManager : public QObject
{
    Q_OBJECT

public:
    ///
    /// \brief Answers a bound method or leaves the declarative scenario in control.
    ///
    std::optional<quint32> call(const MethodInfo &method, const QVariantList &inputs, QVariantList &outputs, QString &error);

    ///
    /// \brief Observes writes to managed variables while execution is allowed.
    ///
    explicit ScriptManager(AddressSpace *space);

    ///
    /// \brief Starts enabled bindings and optionally delivers the server start event.
    ///
    void activate(const QList<ScriptDefinition> &scripts, bool starting);

    ///
    /// \brief Drops pending results and in-memory script state.
    ///
    void reset();

    ///
    /// \brief Delivers the stop event before releasing the session.
    ///
    void stop();

    ///
    /// \brief Runs an enabled manual script and returns its diagnostic.
    ///
    QString runManual(const QUuid &id);

signals:
    ///
    /// \brief Reports script diagnostics in the server log.
    ///
    void logged(const LogEntry &entry);

    ///
    /// \brief Publishes the typed values accepted by the address space.
    ///
    void valuesChanged(const QHash<QString, QVariant> &values);

private:
    struct Binding
    {
        ScriptDefinition script;
        QVariantMap state;
        QVariant previous;
        qint64 last = 0;
        QTimer *timer = nullptr;
        QFutureWatcher<ScriptRuntime::Result> *pending = nullptr;
    };

    void scheduled();
    void completed();
    void written(const QString &id, const QVariant &value, bool client);
    ScriptRuntime::Context context(Binding &binding);
    QString execute(Binding &binding);
    QString publish(Binding &binding, const ScriptRuntime::Result &result);
    void log(const Binding &binding, LogEntry::Level level, const QString &message);

    AddressSpace *_space;
    QList<Binding> _bindings;
    QElapsedTimer _clock;
    bool _publishing = false;
};
