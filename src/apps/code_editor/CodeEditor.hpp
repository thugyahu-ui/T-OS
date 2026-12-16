#pragma once

#include "OSWindow.hpp"
#include "sandbox_core.h"
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSplitter>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>
#include <QVector>
#include <functional>
#include <unistd.h>

class CodeSyntaxHighlighter : public QSyntaxHighlighter {
public:
    explicit CodeSyntaxHighlighter(QTextDocument* parent = nullptr)
        : QSyntaxHighlighter(parent) {}

    void configure(const QString& lang, bool darkMode) {
        m_lang = lang;
        m_dark = darkMode;
        m_rules.clear();

        QTextCharFormat kwFmt;
        kwFmt.setForeground(QColor(darkMode ? "#c084fc" : "#7c3aed"));
        kwFmt.setFontWeight(QFont::Bold);

        QTextCharFormat typeFmt;
        typeFmt.setForeground(QColor(darkMode ? "#38bdf8" : "#0284c7"));

        QTextCharFormat numFmt;
        numFmt.setForeground(QColor(darkMode ? "#fb923c" : "#ea580c"));

        QTextCharFormat strFmt;
        strFmt.setForeground(QColor(darkMode ? "#4ade80" : "#15803d"));

        QTextCharFormat cmtFmt;
        cmtFmt.setForeground(QColor("#71717a"));
        cmtFmt.setFontItalic(true);

        QTextCharFormat preFmt;
        preFmt.setForeground(QColor(darkMode ? "#f472b6" : "#db2777"));

        QTextCharFormat tagFmt;
        tagFmt.setForeground(QColor(darkMode ? "#f472b6" : "#be185d"));
        tagFmt.setFontWeight(QFont::Bold);

        QTextCharFormat attrFmt;
        attrFmt.setForeground(QColor(darkMode ? "#38bdf8" : "#0369a1"));

        auto addWords = [&](const QStringList& words, const QTextCharFormat& fmt) {
            for (const QString& w : words) {
                m_rules.push_back({QRegularExpression("\\b" + w + "\\b"), fmt});
            }
        };

        if (lang == "cpp") {
            addWords({"alignas", "alignof", "auto", "bool", "break", "case", "catch", "char",
                      "class", "const", "constexpr", "continue", "default", "delete", "do",
                      "double", "else", "enum", "explicit", "export", "extern", "false", "float",
                      "for", "friend", "goto", "if", "inline", "int", "long", "mutable",
                      "namespace", "new", "noexcept", "nullptr", "operator", "override", "private",
                      "protected", "public", "return", "short", "signed", "sizeof", "static",
                      "struct", "switch", "template", "this", "throw", "true", "try", "typedef",
                      "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while"}, kwFmt);
            addWords({"std", "string", "vector", "map", "set", "cout", "cin", "endl",
                      "QString", "QWidget", "QVector", "QList", "size_t", "int64_t", "uint32_t"}, typeFmt);
            m_rules.push_back({QRegularExpression("^\\s*#\\w+.*"), preFmt});
            m_rules.push_back({QRegularExpression("\\b\\d+(\\.\\d+)?\\b"), numFmt});
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'([^'\\\\]|\\\\.)*'"), strFmt});
            m_rules.push_back({QRegularExpression("//[^\n]*"), cmtFmt});
        } else if (lang == "py") {
            addWords({"and", "as", "assert", "async", "await", "break", "class", "continue",
                      "def", "del", "elif", "else", "except", "False", "finally", "for", "from",
                      "global", "if", "import", "in", "is", "lambda", "None", "nonlocal", "not",
                      "or", "pass", "raise", "return", "True", "try", "while", "with", "yield"}, kwFmt);
            addWords({"print", "input", "len", "range", "int", "str", "float", "list",
                      "dict", "set", "tuple", "bool", "open", "enumerate", "zip", "self"}, typeFmt);
            m_rules.push_back({QRegularExpression("\\b\\d+(\\.\\d+)?\\b"), numFmt});
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'([^'\\\\]|\\\\.)*'"), strFmt});
            m_rules.push_back({QRegularExpression("#[^\n]*"), cmtFmt});
        } else if (lang == "tos") {
            addWords({"window", "open", "close", "theme", "css", "style", "drip",
                      "row", "col", "sidebar", "card", "pages", "page", "nav", "goto",
                      "spacer", "divider", "to", "do", "dont", "allow", "if", "otherwise",
                      "repeat", "times", "set", "add", "take", "multiply", "divide",
                      "save", "read", "into", "delete", "slime", "copy", "yoink", "pick",
                      "color", "clear", "launch", "stack", "bring", "use", "import",
                      "thug", "say_again", "fuckyeah", "fuckno", "niggasay", "say",
                      "halal", "haram", "nuffin", "above", "below", "is", "not"}, kwFmt);
            addWords({"text", "input", "textarea", "slider", "button", "box", "checkbox", "dropdown",
                      "put", "text_nigga", "input_nigga", "button_nigga", "area_nigga",
                      "slider_nigga", "box_nigga", "check_nigga", "pick_nigga",
                      "margin", "gap", "spacing", "volume", "brightness", "rgb"}, typeFmt);
            m_rules.push_back({QRegularExpression("\\$[A-Za-z_][A-Za-z0-9_]*"), preFmt});
            m_rules.push_back({QRegularExpression("#[0-9a-fA-F]{3,8}\\b"), numFmt});
            m_rules.push_back({QRegularExpression("\\b\\d+(\\.\\d+)?\\b"), numFmt});
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'([^'\\\\]|\\\\.)*'"), strFmt});
            m_rules.push_back({QRegularExpression("//[^\n]*"), cmtFmt});
        } else if (lang == "html") {
            m_rules.push_back({QRegularExpression("</?[A-Za-z0-9_\\-]+"), tagFmt});
            m_rules.push_back({QRegularExpression("/?>"), tagFmt});
            m_rules.push_back({QRegularExpression("\\b[A-Za-z_\\-]+(?=\\s*=)"), attrFmt});
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'([^'\\\\]|\\\\.)*'"), strFmt});
            m_rules.push_back({QRegularExpression("<!--[^>]*-->"), cmtFmt});
        } else if (lang == "js") {
            addWords({"async", "await", "break", "case", "catch", "class", "const", "continue",
                      "default", "delete", "do", "else", "export", "extends", "false", "finally",
                      "for", "from", "function", "if", "import", "in", "instanceof", "let", "new",
                      "null", "of", "return", "static", "super", "switch", "this", "throw", "true",
                      "try", "typeof", "undefined", "var", "void", "while", "yield"}, kwFmt);
            addWords({"console", "window", "document", "Array", "Object", "String", "Number",
                      "Promise", "JSON", "Math"}, typeFmt);
            m_rules.push_back({QRegularExpression("\\b\\d+(\\.\\d+)?\\b"), numFmt});
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'([^'\\\\]|\\\\.)*'"), strFmt});
            m_rules.push_back({QRegularExpression("`([^`\\\\]|\\\\.)*`"), strFmt});
            m_rules.push_back({QRegularExpression("//[^\n]*"), cmtFmt});
        } else if (lang == "sh") {
            addWords({"if", "then", "else", "elif", "fi", "for", "do", "done", "while",
                      "case", "esac", "in", "function", "return", "exit", "export", "local"}, kwFmt);
            addWords({"echo", "cd", "ls", "mkdir", "rm", "cp", "mv", "cat", "grep", "chmod"}, typeFmt);
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("'[^']*'"), strFmt});
            m_rules.push_back({QRegularExpression("#[^\n]*"), cmtFmt});
        } else if (lang == "json") {
            m_rules.push_back({QRegularExpression("\"([^\"\\\\]|\\\\.)*\"(?=\\s*:)"), typeFmt});
            m_rules.push_back({QRegularExpression(":\\s*\"([^\"\\\\]|\\\\.)*\""), strFmt});
            m_rules.push_back({QRegularExpression("\\b(true|false|null)\\b"), kwFmt});
            m_rules.push_back({QRegularExpression("-?\\b\\d+(\\.\\d+)?\\b"), numFmt});
        }

        rehighlight();
    }

protected:
    void highlightBlock(const QString& text) override {
        for (const auto& rule : m_rules) {
            auto it = rule.pattern.globalMatch(text);
            while (it.hasNext()) {
                auto match = it.next();
                setFormat(match.capturedStart(), match.capturedLength(), rule.format);
            }
        }
    }

private:
    struct Rule {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    QString m_lang = "plain";
    bool m_dark = false;
    QVector<Rule> m_rules;
};

class LineNumberEditor : public QPlainTextEdit {
public:
    std::function<QString()> commentPrefixProvider;

    explicit LineNumberEditor(QWidget* parent = nullptr) : QPlainTextEdit(parent) {
        m_gutter = new GutterWidget(this);

        connect(this, &QPlainTextEdit::blockCountChanged, this, [this](int) {
            setViewportMargins(gutterWidth(), 0, 0, 0);
        });
        connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& rect, int dy) {
            if (dy) m_gutter->scroll(0, dy);
            else m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
            if (rect.contains(viewport()->rect())) {
                setViewportMargins(gutterWidth(), 0, 0, 0);
            }
        });
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this]() {
            highlightCurrentLine();
        });

        setViewportMargins(gutterWidth(), 0, 0, 0);
        setLineWrapMode(QPlainTextEdit::NoWrap);
    }

    void setGutterColors(const QColor& bg, const QColor& fg, const QColor& border, const QColor& activeLine) {
        m_gutterBg = bg;
        m_gutterFg = fg;
        m_gutterBorder = border;
        m_activeLineCol = activeLine;
        highlightCurrentLine();
        m_gutter->update();
    }

    int gutterWidth() const {
        int digits = 1;
        int max = qMax(1, blockCount());
        while (max >= 10) {
            max /= 10;
            ++digits;
        }
        return 14 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * qMax(3, digits);
    }

    void paintGutter(QPaintEvent* event) {
        QPainter p(m_gutter);
        p.fillRect(event->rect(), m_gutterBg);
        p.setPen(m_gutterBorder);
        p.drawLine(m_gutter->width() - 1, event->rect().top(),
                   m_gutter->width() - 1, event->rect().bottom());

        QTextBlock block = firstVisibleBlock();
        int blockNumber = block.blockNumber();
        int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
        int bottom = top + qRound(blockBoundingRect(block).height());

        p.setPen(m_gutterFg);
        while (block.isValid() && top <= event->rect().bottom()) {
            if (block.isVisible() && bottom >= event->rect().top()) {
                p.drawText(0, top, m_gutter->width() - 8, fontMetrics().height(),
                           Qt::AlignRight | Qt::AlignVCenter, QString::number(blockNumber + 1));
            }
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++blockNumber;
        }
    }

    void duplicateCurrentLine() {
        QTextCursor c = textCursor();
        QString line = c.block().text();
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertText("\n" + line);
        setTextCursor(c);
    }

    void deleteCurrentLine() {
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.movePosition(QTextCursor::StartOfBlock);
        if (!c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor)) {
            c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            if (c.block().previous().isValid()) {
                c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
            }
        }
        c.removeSelectedText();
        c.endEditBlock();
        setTextCursor(c);
    }

    void moveCurrentLine(int delta) {
        QTextCursor c = textCursor();
        QTextBlock cur = c.block();
        QTextBlock target = (delta < 0) ? cur.previous() : cur.next();
        if (!target.isValid()) return;

        int col = c.positionInBlock();
        QString curText = cur.text();
        QString tgtText = target.text();

        c.beginEditBlock();
        QTextCursor c1(cur);
        c1.movePosition(QTextCursor::StartOfBlock);
        c1.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        c1.insertText(tgtText);

        QTextCursor c2(target);
        c2.movePosition(QTextCursor::StartOfBlock);
        c2.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        c2.insertText(curText);
        c.endEditBlock();

        QTextCursor next(target);
        next.movePosition(QTextCursor::StartOfBlock);
        next.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qMin(col, curText.length()));
        setTextCursor(next);
    }

    void toggleComment() {
        QString prefix = commentPrefixProvider ? commentPrefixProvider() : "//";
        QTextCursor c = textCursor();
        int startBlock = document()->findBlock(c.selectionStart()).blockNumber();
        int endBlock = document()->findBlock(c.selectionEnd()).blockNumber();

        c.beginEditBlock();
        for (int b = startBlock; b <= endBlock; ++b) {
            QTextBlock blk = document()->findBlockByNumber(b);
            if (!blk.isValid()) continue;
            QString txt = blk.text();
            QString trimmed = txt.trimmed();
            QTextCursor bc(blk);
            if (trimmed.startsWith(prefix)) {
                int idx = txt.indexOf(prefix);
                bc.setPosition(blk.position() + idx);
                int removeLen = prefix.length() + (txt.mid(idx + prefix.length(), 1) == " " ? 1 : 0);
                bc.setPosition(blk.position() + idx + removeLen, QTextCursor::KeepAnchor);
                bc.removeSelectedText();
            } else if (!trimmed.isEmpty()) {
                int lead = 0;
                while (lead < txt.length() && (txt[lead] == ' ' || txt[lead] == '\t')) ++lead;
                bc.setPosition(blk.position() + lead);
                bc.insertText(prefix + " ");
            }
        }
        c.endEditBlock();
    }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QPlainTextEdit::resizeEvent(e);
        QRect cr = contentsRect();
        m_gutter->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
    }

    void keyPressEvent(QKeyEvent* e) override {
        if ((e->modifiers() & Qt::AltModifier) && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down)) {
            moveCurrentLine(e->key() == Qt::Key_Up ? -1 : 1);
            return;
        }

        if (e->key() == Qt::Key_Backtab) {
            QTextCursor c = textCursor();
            QString txt = c.block().text();
            int spaces = 0;
            while (spaces < 4 && spaces < txt.length() && txt[spaces] == ' ') ++spaces;
            if (spaces > 0) {
                c.beginEditBlock();
                c.movePosition(QTextCursor::StartOfBlock);
                c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, spaces);
                c.removeSelectedText();
                c.endEditBlock();
            }
            return;
        }

        if (e->key() == Qt::Key_Tab) {
            insertPlainText("    ");
            return;
        }

        if (e->key() == Qt::Key_Backspace && !(e->modifiers() & Qt::ControlModifier)) {
            QTextCursor c = textCursor();
            if (!c.hasSelection()) {
                QTextBlock curBlock = c.block();
                QString curText = curBlock.text();
                int col = c.positionInBlock();

                if (curText.trimmed().isEmpty() && curBlock.previous().isValid()) {
                    QTextBlock target = curBlock.previous();
                    while (target.isValid() && target.text().trimmed().isEmpty() && target.previous().isValid()) {
                        target = target.previous();
                    }
                    c.beginEditBlock();
                    int endPos = curBlock.position() + curText.length();
                    int startPos = target.text().trimmed().isEmpty()
                        ? target.position()
                        : (target.position() + target.text().length());
                    c.setPosition(endPos);
                    c.setPosition(startPos, QTextCursor::KeepAnchor);
                    c.removeSelectedText();
                    c.endEditBlock();
                    setTextCursor(c);
                    return;
                }

                if (col > 0 && curText.left(col).trimmed().isEmpty()) {
                    int del = (col % 4 == 0) ? 4 : (col % 4);
                    c.beginEditBlock();
                    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, del);
                    c.removeSelectedText();
                    c.endEditBlock();
                    setTextCursor(c);
                    return;
                }
            }
        }

        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            QTextCursor c = textCursor();
            QString line = c.block().text();
            QString indent;
            for (QChar ch : line) {
                if (ch == ' ' || ch == '\t') indent += ch;
                else break;
            }
            if (line.trimmed().endsWith('{') || line.trimmed().endsWith(':')) {
                indent += "    ";
            }
            QPlainTextEdit::keyPressEvent(e);
            insertPlainText(indent);
            return;
        }

        QString t = e->text();
        if (t.length() == 1 && !textCursor().hasSelection()) {
            QChar ch = t[0];
            QChar closeCh;
            if (ch == '(') closeCh = ')';
            else if (ch == '[') closeCh = ']';
            else if (ch == '{') closeCh = '}';
            else if (ch == '"') closeCh = '"';
            else if (ch == '\'') closeCh = '\'';

            if (!closeCh.isNull()) {
                QPlainTextEdit::keyPressEvent(e);
                QTextCursor c = textCursor();
                c.insertText(QString(closeCh));
                c.movePosition(QTextCursor::Left);
                setTextCursor(c);
                return;
            }
        }

        QPlainTextEdit::keyPressEvent(e);
    }

private:
    class GutterWidget : public QWidget {
    public:
        explicit GutterWidget(LineNumberEditor* ed) : QWidget(ed), m_ed(ed) {}
        QSize sizeHint() const override { return QSize(m_ed->gutterWidth(), 0); }
    protected:
        void paintEvent(QPaintEvent* e) override { m_ed->paintGutter(e); }
    private:
        LineNumberEditor* m_ed = nullptr;
    };

    GutterWidget* m_gutter = nullptr;
    QColor m_gutterBg = QColor("#18181b");
    QColor m_gutterFg = QColor("#71717a");
    QColor m_gutterBorder = QColor("#27272a");
    QColor m_activeLineCol = QColor(255, 255, 255, 14);

    void highlightCurrentLine() {
        QList<QTextEdit::ExtraSelection> extra;
        if (!isReadOnly()) {
            QTextEdit::ExtraSelection sel;
            sel.format.setBackground(m_activeLineCol);
            sel.format.setProperty(QTextFormat::FullWidthSelection, true);
            sel.cursor = textCursor();
            sel.cursor.clearSelection();
            extra.append(sel);
        }
        setExtraSelections(extra);
    }
};

class CodeEditorWidget : public QWidget {
public:
    std::function<void(const QString&)> onRunScriptFile;
    std::function<void(const QString&)> onOpenHtmlFile;

    static bool isCodeExtension(const QString& ext) {
        static const QStringList exts = {
            "txt", "md", "py", "tos", "cpp", "cc", "cxx", "c", "h", "hpp", "hxx",
            "js", "ts", "jsx", "tsx", "html", "htm", "css", "json", "sh",
            "bash", "cmake", "yml", "yaml", "toml", "ini", "cfg", "xml", "log"
        };
        return exts.contains(ext.toLower());
    }

    static bool isRunnableExtension(const QString& ext) {
        static const QStringList exts = {"py", "tos", "html", "htm", "cpp", "cc", "cxx", "c", "sh", "js"};
        return exts.contains(ext.toLower());
    }

    CodeEditorWidget(OSWindow* win, const OSTheme& theme, const QString& initialFile = "")
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_toolbar = new QFrame(this);
        auto* tb = new QHBoxLayout(m_toolbar);
        tb->setContentsMargins(10, 6, 10, 6);
        tb->setSpacing(6);

        auto makeSecBtn = [&](const QString& txt) {
            auto* b = new QPushButton(txt, m_toolbar);
            b->setCursor(Qt::PointingHandCursor);
            m_secBtns.push_back(b);
            return b;
        };

        auto* btnNew = makeSecBtn("New");
        auto* btnOpen = makeSecBtn("Open");
        auto* btnSave = makeSecBtn("Save");
        auto* btnSaveAs = makeSecBtn("Save As");
        auto* btnFind = makeSecBtn("Find");
        m_wrapBtn = makeSecBtn("Wrap: Off");

        m_langBadge = new QLabel("PLAIN TEXT", m_toolbar);

        m_runBtn = new QPushButton("Run (F5)", m_toolbar);
        m_runBtn->setCursor(Qt::PointingHandCursor);

        m_stopBtn = new QPushButton("Stop", m_toolbar);
        m_stopBtn->setCursor(Qt::PointingHandCursor);
        m_stopBtn->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; "
            "border-radius: 5px; padding: 5px 12px; font-weight: bold; font-size: 11px; }"
            "QPushButton:hover { background: #b91c1c; }");
        m_stopBtn->hide();

        tb->addWidget(btnNew);
        tb->addWidget(btnOpen);
        tb->addWidget(btnSave);
        tb->addWidget(btnSaveAs);
        tb->addWidget(btnFind);
        tb->addWidget(m_wrapBtn);
        tb->addStretch();
        tb->addWidget(m_langBadge);
        tb->addWidget(m_runBtn);
        tb->addWidget(m_stopBtn);
        root->addWidget(m_toolbar);

        m_findBar = new QFrame(this);
        auto* fb = new QHBoxLayout(m_findBar);
        fb->setContentsMargins(10, 5, 10, 5);
        fb->setSpacing(6);

        m_findEdit = new QLineEdit(m_findBar);
        m_findEdit->setPlaceholderText("Find...");
        m_replaceEdit = new QLineEdit(m_findBar);
        m_replaceEdit->setPlaceholderText("Replace with...");

        auto* btnNext = makeSecBtn("Next");
        auto* btnRep  = makeSecBtn("Replace");
        auto* btnRepAll = makeSecBtn("All");
        auto* btnCloseFind = makeSecBtn("x");

        fb->addWidget(m_findEdit, 1);
        fb->addWidget(m_replaceEdit, 1);
        fb->addWidget(btnNext);
        fb->addWidget(btnRep);
        fb->addWidget(btnRepAll);
        fb->addWidget(btnCloseFind);
        m_findBar->hide();
        root->addWidget(m_findBar);

        m_splitter = new QSplitter(Qt::Vertical, this);
        m_splitter->setHandleWidth(3);

        m_editor = new LineNumberEditor(m_splitter);
        m_editor->viewport()->setAutoFillBackground(false);
        m_editor->commentPrefixProvider = [this]() -> QString {
            QString id = detectLangId();
            if (id == "py" || id == "sh") return "#";
            return "//";
        };
        m_highlighter = new CodeSyntaxHighlighter(m_editor->document());
        m_splitter->addWidget(m_editor);

        m_outPanel = new QFrame(m_splitter);
        auto* outLay = new QVBoxLayout(m_outPanel);
        outLay->setContentsMargins(0, 0, 0, 0);
        outLay->setSpacing(0);

        m_outBar = new QFrame(m_outPanel);
        auto* ob = new QHBoxLayout(m_outBar);
        ob->setContentsMargins(10, 4, 8, 4);
        ob->setSpacing(6);

        auto* outTitle = new QLabel("OUTPUT", m_outBar);
        outTitle->setStyleSheet("color: #71717a; font-size: 10px; font-weight: bold; background: transparent;");
        auto* btnClearOut = makeSecBtn("Clear");
        auto* btnHideOut = makeSecBtn("x");

        ob->addWidget(outTitle);
        ob->addStretch();
        ob->addWidget(btnClearOut);
        ob->addWidget(btnHideOut);
        outLay->addWidget(m_outBar);

        m_output = new QPlainTextEdit(m_outPanel);
        m_output->setReadOnly(true);
        m_output->viewport()->setAutoFillBackground(false);
        outLay->addWidget(m_output, 1);

        m_stdinRow = new QFrame(m_outPanel);
        auto* inLay = new QHBoxLayout(m_stdinRow);
        inLay->setContentsMargins(8, 4, 8, 4);
        inLay->setSpacing(6);
        m_stdinEdit = new QLineEdit(m_stdinRow);
        m_stdinEdit->setPlaceholderText("Send input to running program (Enter)...");
        auto* btnSend = makeSecBtn("Send");
        inLay->addWidget(m_stdinEdit, 1);
        inLay->addWidget(btnSend);
        m_stdinRow->hide();
        outLay->addWidget(m_stdinRow);

        m_outPanel->hide();
        m_splitter->addWidget(m_outPanel);
        m_splitter->setStretchFactor(0, 3);
        m_splitter->setStretchFactor(1, 1);
        root->addWidget(m_splitter, 1);

        m_status = new QLabel("Ready", this);
        root->addWidget(m_status);

        m_proc = new QProcess(this);
        m_proc->setProcessChannelMode(QProcess::MergedChannels);

        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            appendOutput(sanitizeOutput(QString::fromUtf8(m_proc->readAllStandardOutput())), m_theme.textPrimary());
        });
        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int code, QProcess::ExitStatus st) {
            m_stopBtn->hide();
            m_runBtn->show();
            m_stdinRow->hide();
            QString msg = (st == QProcess::NormalExit)
                ? QString("\n[Exited with code %1]\n").arg(code)
                : "\n[Process terminated]\n";
            appendOutput(msg, code == 0 ? "#10b981" : "#ef4444");
            updateStatus();
        });

        connect(btnNew, &QPushButton::clicked, this, &CodeEditorWidget::newFile);
        connect(btnOpen, &QPushButton::clicked, this, &CodeEditorWidget::openFileDialog);
        connect(btnSave, &QPushButton::clicked, this, [this]() { saveFile(); });
        connect(btnSaveAs, &QPushButton::clicked, this, [this]() { saveFileAs(); });
        connect(btnFind, &QPushButton::clicked, this, [this]() {
            m_findBar->setVisible(!m_findBar->isVisible());
            if (m_findBar->isVisible()) { m_findEdit->setFocus(); m_findEdit->selectAll(); }
        });
        connect(m_wrapBtn, &QPushButton::clicked, this, [this]() {
            bool wrap = (m_editor->lineWrapMode() == QPlainTextEdit::NoWrap);
            m_editor->setLineWrapMode(wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
            m_wrapBtn->setText(wrap ? "Wrap: On" : "Wrap: Off");
        });
        connect(btnCloseFind, &QPushButton::clicked, this, [this]() { m_findBar->hide(); m_editor->setFocus(); });
        connect(m_findEdit, &QLineEdit::returnPressed, this, &CodeEditorWidget::findNext);
        connect(btnNext, &QPushButton::clicked, this, &CodeEditorWidget::findNext);
        connect(btnRep, &QPushButton::clicked, this, &CodeEditorWidget::replaceCurrent);
        connect(btnRepAll, &QPushButton::clicked, this, &CodeEditorWidget::replaceAll);

        connect(m_runBtn, &QPushButton::clicked, this, &CodeEditorWidget::runCurrentFile);
        connect(m_stopBtn, &QPushButton::clicked, this, [this]() {
            if (m_proc->state() != QProcess::NotRunning) m_proc->kill();
        });
        connect(btnClearOut, &QPushButton::clicked, this, [this]() { m_output->clear(); });
        connect(btnHideOut, &QPushButton::clicked, this, [this]() { m_outPanel->hide(); });

        auto sendStdin = [this]() {
            if (m_proc->state() != QProcess::NotRunning) {
                QString line = m_stdinEdit->text() + "\n";
                m_proc->write(line.toUtf8());
                appendOutput("> " + line, m_theme.effectiveAccent());
                m_stdinEdit->clear();
            }
        };
        connect(m_stdinEdit, &QLineEdit::returnPressed, this, sendStdin);
        connect(btnSend, &QPushButton::clicked, this, sendStdin);

        connect(m_editor->document(), &QTextDocument::modificationChanged, this, [this](bool) {
            updateWindowTitle();
        });
        connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, [this]() {
            updateStatus();
        });

        auto addShortcut = [&](const QKeySequence& seq, auto fn) {
            auto* sc = new QShortcut(seq, this);
            sc->setContext(Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, fn);
        };
        addShortcut(QKeySequence::Save, [this]() { saveFile(); });
        addShortcut(QKeySequence("Ctrl+Shift+S"), [this]() { saveFileAs(); });
        addShortcut(QKeySequence::Open, [this]() { openFileDialog(); });
        addShortcut(QKeySequence(Qt::Key_F5), [this]() { runCurrentFile(); });
        addShortcut(QKeySequence::Find, [this]() { m_findBar->show(); m_findEdit->setFocus(); m_findEdit->selectAll(); });
        addShortcut(QKeySequence("Ctrl+H"), [this]() { m_findBar->show(); m_replaceEdit->setFocus(); });
        addShortcut(QKeySequence("Ctrl+D"), [this]() { m_editor->duplicateCurrentLine(); });
        addShortcut(QKeySequence("Ctrl+Shift+K"), [this]() { m_editor->deleteCurrentLine(); });
        addShortcut(QKeySequence("Ctrl+/"), [this]() { m_editor->toggleComment(); });
        addShortcut(QKeySequence("Ctrl+="), [this]() { m_zoomDelta = qMin(10, m_zoomDelta + 1); applyTheme(m_theme); });
        addShortcut(QKeySequence("Ctrl+-"), [this]() { m_zoomDelta = qMax(-4, m_zoomDelta - 1); applyTheme(m_theme); });

        m_win->onBeforeClose = [this]() {
            if (m_proc->state() != QProcess::NotRunning) m_proc->kill();
        };

        applyTheme(theme);
        if (!initialFile.isEmpty() && QFileInfo::exists(initialFile)) {
            openFile(initialFile);
        } else {
            updateLanguage();
            updateWindowTitle();
            updateStatus();
        }
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
        m_toolbar->setFixedHeight(theme.scaled(44));

        QString border = theme.borderHex();
        QString barBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(24, 24, 27, 85)" : "#18181b")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 60)" : "#fafafa");
        QString edBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(18, 18, 22, 55)" : "#121215")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 35)" : "#ffffff");
        QString outBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(15, 15, 18, 95)" : "#0f0f12")
            : (theme.glassEnabled ? "rgba(244, 244, 245, 85)" : "#f8fafc");
        QString inputBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(39, 39, 42, 180)" : "#27272a")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 165)" : "#ffffff");

        m_toolbar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_findBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_outBar->setStyleSheet(QString("background-color: %1; border-top: 1px solid %2; border-bottom: 1px solid %2;").arg(barBg, border));
        m_stdinRow->setStyleSheet(QString("background-color: %1; border-top: 1px solid %2;").arg(barBg, border));

        QString secStyle = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 5px; padding: 4px 10px; font-size: %4px; }"
            "QPushButton:hover { background: %5; }")
            .arg(inputBg, theme.textPrimary(), border)
            .arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "#3f3f46" : "#e4e4e7");
        for (auto* b : m_secBtns) b->setStyleSheet(secStyle);

        m_runBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; "
            "border-radius: 5px; padding: 5px 12px; font-weight: bold; font-size: %3px; }"
            "QPushButton:hover { background: %4; }")
            .arg(theme.effectiveAccent(), theme.accentButtonText())
            .arg(theme.scaledFont(11))
            .arg(theme.accentHoverHex()));

        m_langBadge->setStyleSheet(QString(
            "color: %1; background: %2; border: 1px solid %3; border-radius: 4px; "
            "padding: 3px 8px; font-size: %4px; font-weight: bold;")
            .arg(theme.textSecondary(), inputBg, border).arg(theme.scaledFont(10)));

        int fontPx = qMax(9, theme.scaledFont(theme.fontSize) + m_zoomDelta);
        m_editor->setStyleSheet(QString(
            "QPlainTextEdit { background-color: %1; color: %2; border: none; "
            "font-family: 'DejaVu Sans Mono', monospace; font-size: %3px; "
            "selection-background-color: %4; selection-color: %5; }")
            .arg(edBg, theme.textPrimary())
            .arg(fontPx)
            .arg(theme.effectiveAccent(), theme.accentButtonText()));

        m_editor->setGutterColors(
            theme.darkMode ? QColor(20, 20, 24, theme.glassEnabled ? 110 : 255)
                           : QColor(244, 244, 245, theme.glassEnabled ? 110 : 255),
            QColor(theme.textSecondary()),
            theme.darkMode ? QColor("#2e2e34") : QColor("#e4e4e7"),
            theme.darkMode ? QColor(255, 255, 255, 14) : QColor(24, 24, 27, 12));

        m_output->setStyleSheet(QString(
            "QPlainTextEdit { background-color: %1; color: %2; border: none; "
            "font-family: 'DejaVu Sans Mono', monospace; font-size: %3px; padding: 8px; }")
            .arg(outBg, theme.textPrimary())
            .arg(theme.scaledFont(qMax(10, theme.fontSize - 1))));

        QString editCss = QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 8px; font-family: 'DejaVu Sans Mono', monospace; font-size: %4px; }")
            .arg(inputBg, theme.textPrimary(), border).arg(theme.scaledFont(11));
        m_stdinEdit->setStyleSheet(editCss);
        m_findEdit->setStyleSheet(editCss);
        m_replaceEdit->setStyleSheet(editCss);

        m_status->setStyleSheet(QString(
            "background-color: %1; color: %2; border-top: 1px solid %3; font-size: %4px; padding: 4px 12px;")
            .arg(barBg, theme.textSecondary(), border).arg(theme.scaledFont(11)));

        updateLanguage();
    }

    void openFile(const QString& path) {
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(path)) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Access outside /tos_space is restricted while Sandbox Mode is enabled.");
            return;
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QMessageBox::critical(nullptr, "Error", "Cannot open file:\n" + OSPath::toTosSpacePath(path));
            return;
        }
        QTextStream in(&f);
        m_editor->setPlainText(in.readAll());
        m_editor->document()->setModified(false);
        m_filePath = QFileInfo(path).absoluteFilePath();
        updateLanguage();
        updateWindowTitle();
        updateStatus();
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    QFrame* m_toolbar = nullptr;
    QFrame* m_findBar = nullptr;
    QLineEdit* m_findEdit = nullptr;
    QLineEdit* m_replaceEdit = nullptr;
    QPushButton* m_wrapBtn = nullptr;
    QVector<QPushButton*> m_secBtns;
    QLabel* m_langBadge = nullptr;
    QPushButton* m_runBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QSplitter* m_splitter = nullptr;
    LineNumberEditor* m_editor = nullptr;
    CodeSyntaxHighlighter* m_highlighter = nullptr;
    QFrame* m_outPanel = nullptr;
    QFrame* m_outBar = nullptr;
    QPlainTextEdit* m_output = nullptr;
    QFrame* m_stdinRow = nullptr;
    QLineEdit* m_stdinEdit = nullptr;
    QLabel* m_status = nullptr;
    QProcess* m_proc = nullptr;

    QString m_filePath;
    int m_zoomDelta = 0;

    static QString shellQuote(const QString& s) {
        QString escaped = s;
        escaped.replace('\'', "'\\''");
        return "'" + escaped + "'";
    }

    static QString resolveShellBinary() {
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            QString termuxSh = QDir(prefix).filePath("bin/sh");
            if (QFileInfo(termuxSh).isExecutable()) return termuxSh;
        }
        if (QFileInfo("/bin/sh").isExecutable()) return "/bin/sh";
        if (QFileInfo("/system/bin/sh").isExecutable()) return "/system/bin/sh";
        return "sh";
    }

    QString sanitizeOutput(QString out) const {
        if (!m_theme.sandboxMode) return out;
        QString sb = OSPath::sandboxRoot();
        QString rh = OSPath::realHome();
        QString sh = resolveShellBinary();
        out.replace(sh + ":", "sh:");
        out.replace("/bin/sh:", "sh:");
        out.replace("/system/bin/sh:", "sh:");
        if (!sb.isEmpty()) out.replace(sb, "/tos_space");
        if (!rh.isEmpty() && rh != sb) out.replace(rh, "/tos_space");
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            out.replace(prefix + "/bin/", "/usr/bin/");
            out.replace(prefix, "/usr");
        }
        return out;
    }

    QString detectLangId() const {
        QString ext = QFileInfo(m_filePath).suffix().toLower();
        if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c" || ext == "h" || ext == "hpp" || ext == "hxx") return "cpp";
        if (ext == "py") return "py";
        if (ext == "tos") return "tos";
        if (ext == "html" || ext == "htm") return "html";
        if (ext == "js" || ext == "ts" || ext == "jsx" || ext == "tsx") return "js";
        if (ext == "sh" || ext == "bash") return "sh";
        if (ext == "json") return "json";
        return "plain";
    }

    void updateLanguage() {
        QString id = detectLangId();
        m_highlighter->configure(id, m_theme.darkMode);

        QString label = "PLAIN TEXT";
        if (id == "cpp") label = "C / C++";
        else if (id == "py") label = "PYTHON";
        else if (id == "tos") label = "TLANG (.TOS)";
        else if (id == "html") label = "HTML";
        else if (id == "js") label = "JAVASCRIPT";
        else if (id == "sh") label = "SHELL";
        else if (id == "json") label = "JSON";
        m_langBadge->setText(label);
    }

    void updateWindowTitle() {
        QString name = m_filePath.isEmpty() ? "Untitled" : QFileInfo(m_filePath).fileName();
        if (m_editor->document()->isModified()) name += " *";
        m_win->setWindowTitleText("Code Editor — " + name);
    }

    void updateStatus() {
        QTextCursor c = m_editor->textCursor();
        int ln = c.blockNumber() + 1;
        int col = c.columnNumber() + 1;
        int lines = m_editor->blockCount();
        QString vPath = m_filePath.isEmpty() ? "Unsaved buffer" : (m_theme.sandboxMode ? OSPath::toTosSpacePath(m_filePath) : m_filePath);
        QString state = (m_proc && m_proc->state() != QProcess::NotRunning) ? "   |   Running..." : "";
        m_status->setText(QString("Ln %1/%2, Col %3   |   %4%5").arg(ln).arg(lines).arg(col).arg(vPath, state));
    }

    void findNext() {
        QString needle = m_findEdit->text();
        if (needle.isEmpty()) return;
        if (!m_editor->find(needle)) {
            QTextCursor c = m_editor->textCursor();
            c.movePosition(QTextCursor::Start);
            m_editor->setTextCursor(c);
            m_editor->find(needle);
        }
    }

    void replaceCurrent() {
        QString needle = m_findEdit->text();
        if (needle.isEmpty()) return;
        QTextCursor c = m_editor->textCursor();
        if (c.hasSelection() && c.selectedText() == needle) {
            c.insertText(m_replaceEdit->text());
        }
        findNext();
    }

    void replaceAll() {
        QString needle = m_findEdit->text();
        if (needle.isEmpty()) return;
        QString all = m_editor->toPlainText();
        all.replace(needle, m_replaceEdit->text());
        m_editor->setPlainText(all);
    }

    void appendOutput(const QString& text, const QString& colorHex) {
        QTextCursor cursor = m_output->textCursor();
        cursor.movePosition(QTextCursor::End);
        QTextCharFormat fmt;
        fmt.setForeground(QColor(colorHex));
        cursor.setCharFormat(fmt);
        cursor.insertText(text);
        m_output->setTextCursor(cursor);
        m_output->ensureCursorVisible();
    }

    void newFile() {
        if (m_editor->document()->isModified()) {
            auto ans = QMessageBox::question(nullptr, "Unsaved Changes",
                "Discard unsaved changes and start a new file?");
            if (ans != QMessageBox::Yes) return;
        }
        m_filePath.clear();
        m_editor->clear();
        m_editor->document()->setModified(false);
        updateLanguage();
        updateWindowTitle();
        updateStatus();
    }

    void openFileDialog() {
        QString file = pickOpenFile(m_theme, "Open File",
            OSPath::activeHome(m_theme.sandboxMode),
            "Code & Text (*.tos *.py *.cpp *.hpp *.c *.h *.js *.html *.htm *.css *.json *.sh *.txt *.md);;All Files (*)");
        if (!file.isEmpty()) openFile(file);
    }

    bool saveFile() {
        if (m_filePath.isEmpty()) return saveFileAs();
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_filePath)) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Cannot save outside /tos_space while Sandbox Mode is enabled.");
            return false;
        }
        QFile f(m_filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::critical(nullptr, "Save Error", "Failed to write:\n" + OSPath::toTosSpacePath(m_filePath));
            return false;
        }
        QTextStream out(&f);
        out << m_editor->toPlainText();
        m_editor->document()->setModified(false);
        updateWindowTitle();
        updateStatus();
        return true;
    }

    bool saveFileAs() {
        QFileDialog dlg(nullptr, "Save File As", OSPath::activeHome(m_theme.sandboxMode),
                        "All Files (*);;T OS Script (*.tos);;HTML (*.html);;Python (*.py);;C++ (*.cpp);;Shell (*.sh)");
        dlg.setAcceptMode(QFileDialog::AcceptSave);
        dlg.setOption(QFileDialog::DontUseNativeDialog, true);
        dlg.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
        dlg.setStyleSheet(buildGlobalDialogStyle(m_theme));
        fixFileDialog(&dlg, m_theme.darkMode);
        applyFileDialogSandbox(&dlg, m_theme.sandboxMode);

        if (dlg.exec() != QDialog::Accepted || dlg.selectedFiles().isEmpty()) return false;
        QString chosen = dlg.selectedFiles().first();
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(chosen)) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Cannot save outside /tos_space while Sandbox Mode is enabled.");
            return false;
        }
        m_filePath = QFileInfo(chosen).absoluteFilePath();
        updateLanguage();
        return saveFile();
    }

    void runCurrentFile() {
        if (m_proc->state() != QProcess::NotRunning) {
            m_proc->kill();
            return;
        }
        if (!saveFile()) return;

        QFileInfo info(m_filePath);
        QString ext = info.suffix().toLower();
        QString absFile = info.absoluteFilePath();
        QString absDir  = info.absolutePath();

        QString shownFile = m_theme.sandboxMode ? OSPath::toTosSpacePath(absFile) : absFile;

        if (ext == "tos") {
            if (onRunScriptFile) {
                m_outPanel->show();
                m_output->clear();
                appendOutput("[TLang] Running " + shownFile + "\n", m_theme.effectiveAccent());
                onRunScriptFile(absFile);
            } else {
                QMessageBox::warning(nullptr, "TLang", "TLang runner hook is not connected.");
            }
            return;
        }

        if (ext == "html" || ext == "htm") {
            m_outPanel->show();
            m_output->clear();
            appendOutput("[HTML] Opening " + shownFile + "\n", m_theme.effectiveAccent());
            if (onOpenHtmlFile) onOpenHtmlFile(absFile);
            else QDesktopServices::openUrl(QUrl::fromLocalFile(absFile));
            return;
        }

        m_outPanel->show();
        m_output->clear();

        QString sbTmp = QDir(OSPath::sandboxRoot()).filePath("tmp");
        QDir().mkpath(sbTmp);
        QString binPath = m_theme.sandboxMode ? QDir(sbTmp).filePath("tos_run_bin") : (QDir::tempPath() + "/tos_run_bin");
        QString qFile = shellQuote(absFile);
        QString cmd;
        QString shownCmd;

        if (ext == "py") {
            cmd = "python3 -u " + qFile;
            shownCmd = "python3 " + shownFile;
        } else if (ext == "cpp" || ext == "cc" || ext == "cxx") {
            QString bin = shellQuote(binPath);
            cmd = "g++ -std=c++17 " + qFile + " -o " + bin + " && " + bin;
            shownCmd = "g++ -std=c++17 " + shownFile + " && ./tos_run_bin";
        } else if (ext == "c") {
            QString bin = shellQuote(binPath);
            cmd = "gcc " + qFile + " -o " + bin + " && " + bin;
            shownCmd = "gcc " + shownFile + " && ./tos_run_bin";
        } else if (ext == "sh") {
            cmd = "sh " + qFile;
            shownCmd = "sh " + shownFile;
        } else if (ext == "js") {
            cmd = "node " + qFile;
            shownCmd = "node " + shownFile;
        } else {
            appendOutput("Cannot run ." + ext + " files directly. Supported: .tos, .html, .py, .cpp, .c, .sh, .js\n", "#f59e0b");
            return;
        }

        appendOutput("$ " + shownCmd + "\n", m_theme.effectiveAccent());

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("HOME", m_theme.sandboxMode ? OSPath::sandboxRoot() : OSPath::realHome());
        env.insert("PWD", absDir);
        if (m_theme.sandboxMode) {
            env.insert("TMPDIR", sbTmp);
            env.insert("TEMP", sbTmp);
            env.insert("TMP", sbTmp);
        }
        m_proc->setProcessEnvironment(env);
        m_proc->setWorkingDirectory(absDir);
        m_proc->setChildProcessModifier({});

        m_runBtn->hide();
        m_stopBtn->show();
        m_stdinRow->show();
        updateStatus();

        m_proc->start(resolveShellBinary(), {"-c", cmd});
    }
};
