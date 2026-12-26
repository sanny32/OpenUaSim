// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnodecompleter.cpp
/// \brief Filters script targets before allocating popup rows.
///

#include "scriptnodecompleter.h"
#include <QLineEdit>
#include <QStandardItemModel>

///
/// \brief Keeps display names separate from the references inserted into scripts.
/// \param parent Owner of the shared popup.
///
ScriptNodeCompleter::ScriptNodeCompleter(QObject *parent)
    : QCompleter(parent)
    , _results(new QStandardItemModel(this))
{
    setModel(_results);
    setCompletionMode(UnfilteredPopupCompletion);
    connect(this, qOverload<const QModelIndex &>(&QCompleter::activated), this, &ScriptNodeCompleter::insertReference);
}

///
/// \brief Limits the popup model to 50 matches without copying the full catalog.
/// \param nodes Eligible targets for the active field.
/// \param query Substring of the name, server id or portable reference.
///
void ScriptNodeCompleter::search(const ScriptNodes &nodes, const QString &query)
{
    _results->clear();
    if (query.isEmpty())
        return;
    constexpr int limit = 50;
    for (auto it = nodes.cbegin(); it != nodes.cend(); ++it) {
        const auto &node = it.value();
        if (!node.name.contains(query, Qt::CaseInsensitive) && !it.key().contains(query, Qt::CaseInsensitive)
            && (node.reference == it.key() || !node.reference.contains(query, Qt::CaseInsensitive)))
            continue;
        const auto label = node.name.isEmpty() ? node.reference : node.name + QStringLiteral(" — ") + node.reference;
        auto *item = new QStandardItem(label);
        item->setData(node.reference, Qt::UserRole);
        _results->appendRow(item);
        if (_results->rowCount() == limit)
            break;
    }
}

///
/// \brief Inserts the stable identifier even when the user searched by browse name.
///
void ScriptNodeCompleter::insertReference(const QModelIndex &index)
{
    if (auto *field = qobject_cast<QLineEdit *>(widget()))
        field->setText(index.data(Qt::UserRole).toString());
}
