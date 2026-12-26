// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptruntime.h
/// \brief Value-only boundary between JavaScript and the server.
///

#pragma once

#include <QVariant>

namespace ScriptRuntime {

struct Context
{
    QVariantMap values;
    QVariantMap state;
    QString nodeId;
    QVariant value;
    QVariant oldValue;
    QVariantList inputs;
    double dt = 0;
    double elapsed = 0;
};

struct Result
{
    QString error;
    QVariantMap writes;
    QVariantMap state;
    QVariantList messages;
    QVariant response;
};

///
/// \brief Compiles a function body without invoking it.
///
QString check(const QString &source);

///
/// \brief Evaluates one event with a fresh global scope and a 100 ms execution budget.
///
Result run(const QString &source, const Context &context);

}
