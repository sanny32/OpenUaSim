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

///
/// \brief Resolves a script binding against the eligible nodes in the current project.
/// \param targets Nodes available to the selected trigger.
/// \param binding Server NodeId or portable reference.
/// \return Server NodeId, or an empty string when the target is unavailable.
///
inline QString scriptNodeId(const ScriptNodes &targets, const QString &binding)
{
    if (targets.contains(binding))
        return binding;
    if (!binding.startsWith(QLatin1String("nsu=")))
        return {};
    for (auto it = targets.cbegin(); it != targets.cend(); ++it) {
        if (it->reference == binding)
            return it.key();
    }
    return {};
}
