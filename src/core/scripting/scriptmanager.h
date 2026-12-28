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
#include <QTime>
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
    /// \brief Activity since the most recent activation of a script.
    struct Status
    {
        ScriptDefinition::Trigger trigger = ScriptDefinition::Manual;
        quint64 runs = 0;
        QTime lastRun;
        QString error;
        bool running = false;
    };

    ///
    /// \brief Returns active bindings keyed by script ID without sampling server variables.
    ///
    QHash<QUuid, Status> statuses() const;

    ///
    /// \brief Answers a bound method or leaves the declarative scenario in control.
    ///
    std::optional<quint32> call(const MethodInfo &method, const QVariantList &inputs, QVariantList &outputs, QString &error);

    ///
    /// \brief Observes writes to managed variables for active script bindings.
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
    /// \brief Notifies observers that runtime activity has changed.
    ///
    void activityChanged();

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
        Status status;
        QVariantMap state;
        QVariant previous;
        qint64 last = 0;
        QTimer *timer = nullptr;
        QFutureWatcher<ScriptRuntime::Result> *pending = nullptr;
    };

    quint32 invoke(Binding &handler, const MethodInfo &method, const QVariantList &inputs, QVariantList &outputs, QString &error);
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
