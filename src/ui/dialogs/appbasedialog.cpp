// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file appbasedialog.cpp
/// \brief Implements shared modal window behavior.
///

#include "appbasedialog.h"
#include <QLayout>

#ifdef Q_OS_MAC
#include "macwindowbuttons.h"
#endif

///
/// \brief Constructs a dialog owned by the given widget.
/// \param parent Owning widget.
///
AppBaseDialog::AppBaseDialog(QWidget *parent)
    : QDialog(parent)
{
}

///
/// \brief Separates the dialog body from its full-width action bar using the current palette.
/// \param contentArea Form or editor above the buttons.
/// \param footer Container for standard or custom dialog actions.
///
void AppBaseDialog::setupButtonBar(QWidget *contentArea, QWidget *footer)
{
    layout()->setContentsMargins(0, 0, 0, 0);
    layout()->setSpacing(0);
    contentArea->setBackgroundRole(QPalette::Base);
    contentArea->setAutoFillBackground(true);
    footer->setBackgroundRole(QPalette::Window);
    footer->setAutoFillBackground(true);
    footer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    footer->layout()->setContentsMargins(20, 14, 20, 14);
    footer->layout()->setSpacing(10);
}

///
/// \brief Opens asynchronously, using a standalone modal window on macOS.
///
void AppBaseDialog::open()
{
#ifdef Q_OS_MAC
    // QDialog::open() forces WindowModal, which Cocoa presents as a sheet.
    setWindowModality(Qt::ApplicationModal);
    show();
#else
    QDialog::open();
#endif
}

///
/// \brief Keeps only the close button in the macOS title bar.
/// \param event Show event being handled.
///
void AppBaseDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
#ifdef Q_OS_MAC
    MacWindowButtons::hideMinimizeAndZoomButtons(this);
#endif
}
