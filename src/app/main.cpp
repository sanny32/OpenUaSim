// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

#include "application.h"
#include "mainwindow.h"

///
/// \brief Application entry point.
/// \param argc Argument count passed by the runtime.
/// \param argv Argument vector passed by the runtime.
/// \return Application exit code.
///
int main(int argc, char *argv[])
{
    Application app(argc, argv);

    MainWindow window(&app.theme());
    window.show();
    QObject::connect(&app, &Application::projectRequested, &window, &MainWindow::requestProject);
    window.requestProject(app.takeStartupProject());
    window.loadStartupProject();

    return app.exec();
}
