// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scripthighlighter.h
/// \brief Palette-aware JavaScript formatting for the script editor.
///

#pragma once

#include <QSyntaxHighlighter>

class QPlainTextEdit;

class ScriptHighlighter final : public QSyntaxHighlighter
{
public:
    ///
    /// \brief Tracks the editor palette so existing code follows theme changes.
    ///
    explicit ScriptHighlighter(QPlainTextEdit *editor);

private:
    // Capture indices in the token expression must match these values.
    enum Token { Normal, Comment, Template, String, Keyword, Number, Global, Function };

    bool eventFilter(QObject *watched, QEvent *event) override;
    void highlightBlock(const QString &text) override;
    void colorize(int start, int length, Token token);

    QPlainTextEdit *_editor;
};
