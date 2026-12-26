// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file serverstatus.h
/// \brief Declares the summary of the server state.
///

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

///
/// \brief Project script count and current activity grouped by the last execution state.
///
struct ScriptSummary
{
    int total = 0;
    int periodic = 0;
    int waiting = 0;
    int ready = 0;
    int completed = 0;
    int failed = 0;
};

///
/// \brief Summary of the server state shown on the status page and status bar.
///
struct ServerStatus
{
    /// \brief Whether the server is running.
    bool running = false;
    /// \brief URL of the primary UA TCP endpoint.
    QString primaryEndpoint;
    /// \brief Server application URI.
    QString applicationUri;
    /// \brief Time the server was started.
    QDateTime startTime;
    /// \brief Seconds elapsed since the start.
    qint64 uptimeSeconds = 0;
    /// \brief Enabled message security modes.
    QStringList securityModes;
    /// \brief Number of nodes in the address space.
    int totalNodes = 0;
    /// \brief Number of registered namespaces.
    int namespaces = 0;
    /// \brief Number of connected clients.
    int clientsConnected = 0;
    /// \brief URL of the discovery server the server registers at; empty when registration is off.
    QString discoveryServerUrl;
    /// \brief Status code name of the last registration answer, "Good" when registered; empty while stopped or
    ///        before the first answer.
    QString discoveryStatus;
    ScriptSummary scripts;
};
