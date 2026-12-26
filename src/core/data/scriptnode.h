// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnode.h
/// \brief Searchable script target without a live value.
///

#pragma once

#include <QHash>
#include <QString>

struct ScriptNode
{
    QString name;
    QString reference;
};

/// \brief Script targets keyed by the server NodeId used in the address tree.
using ScriptNodes = QHash<QString, ScriptNode>;
