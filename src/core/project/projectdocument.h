// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file projectdocument.h
/// \brief Declares the project file the controller serves: its name, unsaved changes and persistence.
///

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include "projectfile.h"

class QThread;
class ServerController;
struct ProjectConfig;

///
/// \brief Ties the served project to a file and remembers the last one opened or saved.
///
class ProjectDocument : public QObject
{
    Q_OBJECT

public:
    ///
    /// \brief Creates a document for a controller.
    /// \param controller Controller serving the document's project; must outlive the document.
    /// \param parent Owning QObject.
    ///
    explicit ProjectDocument(ServerController *controller, QObject *parent = nullptr);

    ///
    /// \brief Waits for any pending background file read before destruction.
    ///
    ~ProjectDocument() override;

    ///
    /// \brief Serves the default project without a file.
    ///
    void newProject();

    ///
    /// \brief Serves a project file; a running server restarts with it.
    /// \param fileName File to read.
    /// \param error Receives the reason on failure; may be null.
    /// \return False when the file cannot be read; the served project is kept then.
    ///
    bool open(const QString &fileName, QString *error = nullptr);

    ///
    /// \brief Reads and serves a project file on worker threads; reports the outcome via openFinished().
    /// \param fileName File to read.
    ///
    void openAsync(const QString &fileName);

    ///
    /// \brief Opens the file opened or saved last, or serves the default project.
    /// \return True when the last file was opened.
    ///
    bool openLast();

    ///
    /// \brief Returns absolute project paths in most recently used order.
    ///
    static QStringList recentFiles();

    ///
    /// \brief Writes the served project to the document's file.
    /// \param error Receives the reason on failure; may be null.
    /// \return False when the document has no file or the file cannot be written.
    ///
    bool save(QString *error = nullptr);

    ///
    /// \brief Writes the served project to a new file and makes it the document's file; the imported models are
    ///        copied into the models directory next to it.
    /// \param fileName Target path.
    /// \param error Receives the reason on failure; may be null.
    /// \return False when the models or the file cannot be written.
    ///
    bool saveAs(const QString &fileName, QString *error = nullptr);

    ///
    /// \brief Returns the document's file.
    /// \return Path, or empty for a project never saved.
    ///
    QString fileName() const;

    ///
    /// \brief Returns the name to show in the window title.
    /// \return File name without directory, or "Untitled".
    ///
    QString displayName() const;

    ///
    /// \brief Tells whether the project has edits not written to its file.
    /// \return True after an edit until the next save, open or new project.
    ///
    bool isModified() const;

signals:
    ///
    /// \brief Announces a new file name, e.g. after Open or Save As.
    /// \param fileName New path; empty for a new project.
    ///
    void fileNameChanged(const QString &fileName);

    ///
    /// \brief Announces that unsaved changes appeared or were saved.
    /// \param modified New state.
    ///
    void modifiedChanged(bool modified);

    ///
    /// \brief Reports the outcome of openAsync(): empty on success, else the reason it failed.
    /// \param error Reason reading failed, or empty on success.
    ///
    void openFinished(const QString &error);

private:
    void runFileLoad(const QString &fileName);
    void finishFileLoad();
    void finishOpen();
    void serve(const QString &fileName, const ProjectConfig &project);
    void setFileName(const QString &fileName);
    void setModified(bool modified);
    void markModified();
    void rememberFile(const QString &fileName) const;

    ServerController *_controller;
    QString _fileName;
    bool _modified = false;
    QThread *_loadThread = nullptr;
    ProjectFile::LoadResult _loadResult;
    QString _openingFileName;
    bool _servingAsync = false;
    bool _restartAfterOpen = false;
};
