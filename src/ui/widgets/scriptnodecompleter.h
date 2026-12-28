// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scriptnodecompleter.h
/// \brief Bounded script node suggestions shared by the read and trigger fields.
///

#pragma once

#include <QCompleter>
#include "data/scriptnode.h"

class QStandardItemModel;

class ScriptNodeCompleter : public QCompleter
{
public:
    ///
    /// \brief Keeps display names separate from the references inserted into scripts.
    /// \param parent Owner of the shared popup.
    ///
    explicit ScriptNodeCompleter(QObject *parent);

    ///
    /// \brief Limits the popup model to 50 matches without copying the full catalog.
    /// \param nodes Eligible targets for the active field.
    /// \param query Substring of the name, server id or portable reference.
    ///
    void search(const ScriptNodes &nodes, const QString &query);

private:
    void insertReference(const QModelIndex &index);

    QStandardItemModel *_results;
};
