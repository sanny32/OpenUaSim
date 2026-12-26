// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file application.cpp
/// \brief Implements the application class.
///

#include <utility>

#include <QFileInfo>
#include <QFileOpenEvent>
#include <QIcon>

#include "applanguage.h"
#include "application.h"
#include "appstyle.h"

///
/// \brief Constructs the application, installs the style, and applies the saved theme.
/// \param argc Argument count passed to main.
/// \param argv Argument vector passed to main.
///
Application::Application(int &argc, char **argv)
    : QApplication(argc, argv)
{
    const QStringList args = arguments();
    if (args.size() == 2 && !args.last().startsWith(QLatin1Char('-')) && !args.last().isEmpty())
        _startupProject = QFileInfo(args.last()).absoluteFilePath();

    setOrganizationName(QStringLiteral(APP_ORGANIZATION_NAME));
    setApplicationName(QStringLiteral(APP_NAME));
    setApplicationVersion(QStringLiteral(APP_VERSION));
#ifdef Q_OS_WIN
    setWindowIcon(QIcon(QStringLiteral(":/icons/app.ico")));
#else
    setWindowIcon(QIcon(QStringLiteral(":/icons/app.svg")));
#endif
    AppLanguage::apply(*this, AppLanguage::saved());

    // AppStyle draws on top of Fusion, which renders entirely from the palette: that is what
    // makes both themes possible without style sheets.
    setStyle(new AppStyle);
    _theme.applySavedMode();
}

///
/// \brief Gives access to the theme manager.
/// \return Application theme manager.
///
AppTheme &Application::theme()
{
    return _theme;
}

///
/// \brief Hands off the initial document and enables subsequent file requests.
/// \return Absolute path requested before the window was ready, or an empty string.
///
QString Application::takeStartupProject()
{
    _ready = true;
    return std::exchange(_startupProject, QString());
}

///
/// \brief Routes local documents from Finder even during application startup.
/// \param event Event delivered to the application.
/// \return True when the event was handled.
///
bool Application::event(QEvent *event)
{
    if (event->type() != QEvent::FileOpen)
        return QApplication::event(event);

    const QString path = static_cast<QFileOpenEvent *>(event)->file();
    if (path.isEmpty())
        return false;
    const QString fileName = QFileInfo(path).absoluteFilePath();
    if (_ready)
        emit projectRequested(fileName);
    else
        _startupProject = fileName;
    return true;
}
