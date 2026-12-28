// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file scripthighlighter.cpp
/// \brief Token formatting for light and dark script editors.
///

#include "scripthighlighter.h"
#include <QEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>

///
/// \brief Tracks the editor palette so existing code follows theme changes.
///
ScriptHighlighter::ScriptHighlighter(QPlainTextEdit *editor)
    : QSyntaxHighlighter(editor->document())
    , _editor(editor)
{
    editor->installEventFilter(this);
}

///
/// \brief Refreshes existing blocks when the editor background changes.
///
bool ScriptHighlighter::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == _editor && event->type() == QEvent::PaletteChange)
        rehighlight();
    return QSyntaxHighlighter::eventFilter(watched, event);
}

///
/// \brief Keeps token colours legible against the active editor background.
///
void ScriptHighlighter::colorize(int start, int length, Token token)
{
    const bool dark = _editor->palette().base().color().lightness() < 128;
    QTextCharFormat format;
    switch (token) {
    case Comment:
        format.setForeground(dark ? QColor("#a1afbe") : QColor("#596879"));
        format.setFontItalic(true);
        break;
    case Template:
    case String:
        format.setForeground(dark ? QColor("#98db9c") : QColor("#137242"));
        break;
    case Keyword:
        format.setForeground(dark ? QColor("#d8a4ff") : QColor("#7623ae"));
        format.setFontWeight(QFont::Bold);
        break;
    case Number:
        format.setForeground(dark ? QColor("#ffba83") : QColor("#a04000"));
        break;
    case Global:
        format.setForeground(dark ? QColor("#68d9de") : QColor("#00666e"));
        break;
    case Function:
        format.setForeground(dark ? QColor("#87bcff") : QColor("#1956ae"));
        break;
    case Normal:
        return;
    }
    setFormat(start, length, format);
}

///
/// \brief Carries open block comments and template strings across document lines.
///
void ScriptHighlighter::highlightBlock(const QString &text)
{
    static const QRegularExpression tokens(QStringLiteral(
        R"js((//.*|/\*)|(`)|("(?:\\.|[^"\\])*"?|'(?:\\.|[^'\\])*'?)|)js"
        R"js(\b(break|case|catch|class|const|continue|default|delete|do|else|extends|false|finally|for|function|if|in|instanceof|let|new|null|of|return|switch|this|throw|true|try|typeof|undefined|var|void|while|yield)\b|)js"
        R"js(\b(0[xX][\da-fA-F]+|0[bB][01]+|0[oO][0-7]+|\d+(?:\.\d*)?(?:[eE][+-]?\d+)?)\b|)js"
        R"js(\b(ua|state|log|inputs|value|oldValue|dt|elapsed|nodeId|Math|JSON|Number|String|Array|Date)\b|)js"
        R"js(\b([\w$]+)(?=\s*\())js"));
    static const QRegularExpression templateEnd(QStringLiteral(R"((?:\\.|[^\\`])*`)"));
    int offset = 0;
    Token open = previousBlockState() == Comment ? Comment : previousBlockState() == Template ? Template : Normal;
    setCurrentBlockState(Normal);
    while (offset < text.size() || open != Normal) {
        int start = offset;
        if (open == Normal) {
            const auto match = tokens.match(text, offset);
            if (!match.hasMatch())
                break;
            start = match.capturedStart();
            offset = match.capturedEnd();
            const auto token = static_cast<Token>(match.lastCapturedIndex());
            if (token != Template && match.capturedView() != QLatin1String("/*")) {
                colorize(start, offset - start, token);
                continue;
            }
            open = token;
        }
        int end;
        if (open == Comment) {
            const int close = text.indexOf(QLatin1String("*/"), offset);
            end = close < 0 ? -1 : close + 2;
        } else {
            end = templateEnd.match(text, offset, QRegularExpression::NormalMatch,
                                    QRegularExpression::AnchorAtOffsetMatchOption).capturedEnd();
        }
        if (end < 0) {
            colorize(start, text.size() - start, open);
            setCurrentBlockState(open);
            break;
        }
        colorize(start, end - start, open);
        offset = end;
        open = Normal;
    }
}
