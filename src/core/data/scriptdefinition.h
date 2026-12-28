// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptdefinition.h
/// \brief Persistent JavaScript source and event binding.
///

#pragma once

#include <QObject>
#include <QUuid>

struct ScriptDefinition
{
    Q_GADGET
public:
    enum Trigger { Manual, Periodic, OnStart, OnStop, OnWrite, OnChange, OnCall };
    Q_ENUM(Trigger)

    QUuid id = QUuid::createUuid();
    QString name;
    QString description;
    bool enabled = false;
    Trigger trigger = Manual;
    int intervalMs = 1000;
    QString nodeId;
    QString source;
};
