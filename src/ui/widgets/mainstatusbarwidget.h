// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file mainstatusbarwidget.h
/// \brief Declares the content of the main window status bar.
///

#pragma once

#include <QWidget>

namespace Ui {
class MainStatusBarWidget;
}

struct ServerStatus;

///
/// \brief Status bar content: server state and a trailing note.
///
class MainStatusBarWidget : public QWidget
{
    Q_OBJECT

public:
    ///
    /// \brief Builds the status bar content.
    /// \param parent Parent widget.
    ///
    explicit MainStatusBarWidget(QWidget *parent = nullptr);

    ///
    /// \brief Destroys the widget.
    ///
    ~MainStatusBarWidget() override;

    ///
    /// \brief Shows whether the server is running.
    /// \param status Server summary.
    ///
    void setServerStatus(const ServerStatus &status);

    ///
    /// \brief Sets the right-aligned note, e.g. the log entry count.
    /// \param text Note text.
    ///
    void setTrailingText(const QString &text);

    ///
    /// \brief Returns the right-aligned note.
    /// \return Note text.
    ///
    QString trailingText() const;

    ///
    /// \brief Temporarily replaces the trailing note with activity and optional cancellation.
    /// \param text Operation description, empty when idle.
    /// \param cancellable Whether the user can request cancellation.
    ///
    void setProgress(const QString &text, bool cancellable);

signals:
    ///
    /// \brief Requests cancellation of the active import.
    ///
    void cancelRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void showRunning();

    Ui::MainStatusBarWidget *ui;
    bool _running = false;
};
