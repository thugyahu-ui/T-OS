#pragma once

#include "Theme.hpp"
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QString>
#include <QStringList>
#include <QTextEdit>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

class TLang : public std::enable_shared_from_this<TLang> {
public:
    struct Hooks {
        std::function<void(const QString&)> onPrint;
        std::function<QVBoxLayout*(const QString& title, int w, int h)> onOpenWindow;
        std::function<void()> onCloseWindow;
        std::function<void(const QString& appId)> onLaunchApp;
        std::function<void(int)> onSetVolume;
        std::function<void(int)> onSetBrightness;
    };

    explicit TLang(Hooks hooks = {}, QString sandboxDir = QDir::homePath() + "/TOS_Space")
        : hooks_(std::move(hooks)), sandboxRoot_(QDir::cleanPath(sandboxDir)) {
        QDir().mkpath(sandboxRoot_);
        QString canon = QFileInfo(sandboxRoot_).canonicalFilePath();
        canonSandbox_ = canon.isEmpty() ? sandboxRoot_ : canon;
    }

    bool runFile(const QString& filePath) {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            emitPrint("[TLang] Cannot open: " + filePath);
            return false;
        }
        QFileInfo fi(filePath);
        return runSource(QString::fromUtf8(f.readAll()), fi.absolutePath(), fi.canonicalFilePath());
    }

    bool runSource(const QString& rawSource, const QString& baseDir = {}, const QString& entryFile = {}) {
        loadSyntax();
        stopAllTimers();
        vars_.clear();
        lists_.clear();
        funcs_.clear();
        disabledFuncs_.clear();
        inputs_.clear();
        textareas_.clear();
        sliders_.clear();
        checkboxes_.clear();
        dropdowns_.clear();
        labels_.clear();
        boxes_.clear();
        progressBars_.clear();
        namedWidgets_.clear();
        pageIndices_.clear();
        navButtons_.clear();
        layoutStack_.clear();
        baseCss_.clear();
        quickStyleMap_.clear();
        dialogTimes_.clear();
        activeLayout_ = nullptr;
        activeWindow_ = nullptr;
        activeStack_ = nullptr;
        lastWidget_ = nullptr;
        widgetCounter_ = 0;
        stepCount_ = 0;
        inModal_ = false;
        flow_ = Flow::None;
        returnVal_.clear();

        QString startDir = baseDir.isEmpty() ? sandboxRoot_ : baseDir;
        std::set<QString> included;
        if (!entryFile.isEmpty()) included.insert(entryFile);

        lines_ = normalizeSource(rawSource, startDir, included, 0);
        return execRange(0, static_cast<int>(lines_.size()));
    }

    void callAction(const QString& name, const QStringList& args = {}) {
        if (disabledFuncs_.count(name)) return;
        auto it = funcs_.find(name);
        if (it == funcs_.end()) {
            emitPrint("[TLang] Unknown action: " + name);
            return;
        }
        syncInputsToVars();
        stepCount_ = 0;
        invokeFunc(it->second, args);
    }

    void callBlock(int startLine, int endLine) {
        syncInputsToVars();
        stepCount_ = 0;
        Flow saved = flow_;
        flow_ = Flow::None;
        execRange(startLine, endLine);
        flow_ = saved;
    }

    void switchPage(const QString& pageId) {
        if (!activeStack_) return;
        auto it = pageIndices_.find(pageId);
        if (it == pageIndices_.end()) return;
        activeStack_->setCurrentIndex(it->second);
        for (const auto& [id, btn] : navButtons_) {
            if (btn) btn->setChecked(id == pageId);
        }
    }

private:
    enum class Flow { None, Break, Continue, Return };

    struct FuncDef {
        int start = 0;
        int end = 0;
        QStringList params;
    };

    Hooks hooks_;
    QString sandboxRoot_;
    QString canonSandbox_;
    QStringList lines_;

    std::map<QString, QString> vars_;
    std::map<QString, QStringList> lists_;
    std::map<QString, FuncDef> funcs_;
    std::set<QString> disabledFuncs_;
    std::map<QString, QLineEdit*> inputs_;
    std::map<QString, QTextEdit*> textareas_;
    std::map<QString, QSlider*> sliders_;
    std::map<QString, QCheckBox*> checkboxes_;
    std::map<QString, QComboBox*> dropdowns_;
    std::map<QString, QLabel*> labels_;
    std::map<QString, QFrame*> boxes_;
    std::map<QString, QProgressBar*> progressBars_;
    std::map<QString, QWidget*> namedWidgets_;
    std::map<QString, int> pageIndices_;
    std::map<QString, QPushButton*> navButtons_;
    std::vector<QTimer*> timers_;
    std::deque<qint64> dialogTimes_;

    std::vector<std::pair<QString, QString>> cmdAliases_;
    QString customYes_ = "halal";
    QString customNo_ = "haram";
    QString customNothing_ = "nuffin";
    QString customIs_ = "is";
    QString customIsNot_ = "is not";
    QString customAbove_ = "above";
    QString customBelow_ = "below";

    QVBoxLayout* activeLayout_ = nullptr;
    std::vector<QBoxLayout*> layoutStack_;
    QWidget* activeWindow_ = nullptr;
    QStackedWidget* activeStack_ = nullptr;
    QWidget* lastWidget_ = nullptr;
    QString baseCss_;
    std::map<QString, QString> quickStyleMap_;
    int widgetCounter_ = 0;

    int stepCount_ = 0;
    bool inModal_ = false;
    Flow flow_ = Flow::None;
    QString returnVal_;

    static constexpr int kMaxSteps = 80000;
    static constexpr int kMaxTimers = 16;
    static constexpr int kMaxIncludeDepth = 8;
    static constexpr int kMaxDialogsPerWindow = 4;
    static constexpr qint64 kDialogWindowMs = 5000;

    QBoxLayout* currentLayout() const {
        return layoutStack_.empty() ? activeLayout_ : layoutStack_.back();
    }

    void emitPrint(const QString& msg) const {
        if (hooks_.onPrint) hooks_.onPrint(msg);
    }

    bool allowModalDialog() {
        if (inModal_) return false;
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        while (!dialogTimes_.empty() && (now - dialogTimes_.front()) > kDialogWindowMs) {
            dialogTimes_.pop_front();
        }
        if (static_cast<int>(dialogTimes_.size()) >= kMaxDialogsPerWindow) {
            emitPrint("[TLang] Dialog rate limit reached.");
            return false;
        }
        dialogTimes_.push_back(now);
        return true;
    }

    void showScrollableAlert(const QString& title, const QString& text) {
        QDialog dlg(activeWindow_);
        dlg.setWindowTitle(sanitizeSingleLine(title, 64));
        dlg.resize(440, 260);
        dlg.setMaximumSize(520, 360);
        auto* lay = new QVBoxLayout(&dlg);
        lay->setContentsMargins(14, 14, 14, 12);
        lay->setSpacing(10);

        auto* te = new QPlainTextEdit(&dlg);
        te->setReadOnly(true);
        te->setPlainText(text.left(16384));
        lay->addWidget(te, 1);

        auto* row = new QHBoxLayout();
        row->addStretch();
        auto* okBtn = new QPushButton("OK", &dlg);
        okBtn->setCursor(Qt::PointingHandCursor);
        QObject::connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
        row->addWidget(okBtn);
        lay->addLayout(row);
        dlg.exec();
    }

    void stopAllTimers() {
        for (QTimer* t : timers_) {
            if (t) { t->stop(); t->deleteLater(); }
        }
        timers_.clear();
    }

    void registerWidget(const QString& name, QWidget* w) {
        if (!w) return;
        lastWidget_ = w;
        if (!name.isEmpty()) {
            w->setObjectName(name);
            namedWidgets_[name] = w;
        }
    }

    void syncInputsToVars() {
        for (const auto& [k, e] : inputs_) if (e) vars_[k] = e->text();
        for (const auto& [k, a] : textareas_) if (a) vars_[k] = a->toPlainText();
        for (const auto& [k, s] : sliders_) if (s) vars_[k] = QString::number(s->value());
        for (const auto& [k, c] : checkboxes_) if (c) vars_[k] = c->isChecked() ? "yes" : "no";
        for (const auto& [k, d] : dropdowns_) if (d) vars_[k] = d->currentText();
    }

    void setVar(const QString& name, const QString& val) {
        vars_[name] = val;
        if (auto it = labels_.find(name); it != labels_.end() && it->second) it->second->setText(val);
        if (auto it = inputs_.find(name); it != inputs_.end() && it->second && it->second->text() != val) {
            it->second->setText(val);
        }
        if (auto it = textareas_.find(name); it != textareas_.end() && it->second && it->second->toPlainText() != val) {
            it->second->setPlainText(val);
        }
        if (auto it = sliders_.find(name); it != sliders_.end() && it->second) {
            bool ok = false;
            int iv = val.toInt(&ok);
            if (ok && it->second->value() != iv) {
                QSignalBlocker b(it->second);
                it->second->setValue(iv);
            }
        }
        if (auto it = progressBars_.find(name); it != progressBars_.end() && it->second) {
            bool ok = false;
            int iv = qRound(val.toDouble(&ok));
            if (ok) it->second->setValue(qBound(it->second->minimum(), iv, it->second->maximum()));
        }
        if (auto it = checkboxes_.find(name); it != checkboxes_.end() && it->second) {
            bool chk = (val == "yes" || val == "true" || val == customYes_ || val == "1");
            if (it->second->isChecked() != chk) {
                QSignalBlocker b(it->second);
                it->second->setChecked(chk);
            }
        }
        if (auto it = dropdowns_.find(name); it != dropdowns_.end() && it->second) {
            int idx = it->second->findText(val);
            if (idx >= 0 && it->second->currentIndex() != idx) {
                QSignalBlocker b(it->second);
                it->second->setCurrentIndex(idx);
            }
        }
    }

    void loadSyntax() {
        cmdAliases_.clear();
        customYes_ = "halal";
        customNo_ = "haram";
        customNothing_ = "nuffin";
        customIs_ = "is";
        customIsNot_ = "is not";
        customAbove_ = "above";
        customBelow_ = "below";

        cmdAliases_ = {
            {"thug not",        "if not"},
            {"thug",            "if"},
            {"say_again",       "repeat"},
            {"fuckyeah",        "do"},
            {"fuckno",          "dont do"},
            {"niggasay",        "say"},
            {"slime",           "delete"},
            {"put text_nigga",  "add text"},
            {"put input_nigga", "add input"},
            {"put button_nigga","add button"},
            {"put area_nigga",  "add textarea"},
            {"put slider_nigga","add slider"},
            {"put box_nigga",   "add box"},
            {"put check_nigga", "add checkbox"},
            {"put pick_nigga",  "add dropdown"},
            {"drip",            "style"},
            {"yoink",           "copy"},
            {"bring",           "use"},
            {"stack",           "use"},
            {"import",          "use"},
            {"window",          "open window"},
            {"text",            "add text"},
            {"input",           "add input"},
            {"textarea",        "add textarea"},
            {"slider",          "add slider"},
            {"button",          "add button"},
            {"box",             "add box"},
            {"checkbox",        "add checkbox"},
            {"dropdown",        "add dropdown"},
            {"progress",        "add progress"},
            {"image",           "add image"},
            {"spacing",         "gap"},
            {"fn",              "to"},
            {"func",            "to"},
            {"print",           "say"},
            {"elif",            "otherwise if"},
            {"else",            "otherwise"},
        };

        QFile f(sandboxRoot_ + "/syntax.txt");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&f);
            while (!in.atEnd()) {
                QString line = in.readLine().trimmed();
                if (line.isEmpty() || line.startsWith('#') || line.startsWith("//")) continue;
                int eq = line.indexOf('=');
                if (eq <= 0) continue;
                QString canon = line.left(eq).trimmed();
                QString cust = line.mid(eq + 1).trimmed();
                if (canon.isEmpty() || cust.isEmpty()) continue;

                if (canon == "yes" || canon == "true") customYes_ = cust;
                else if (canon == "no" || canon == "false") customNo_ = cust;
                else if (canon == "nothing" || canon == "null") customNothing_ = cust;
                else if (canon == "is") customIs_ = cust;
                else if (canon == "is not") customIsNot_ = cust;
                else if (canon == "above") customAbove_ = cust;
                else if (canon == "below") customBelow_ = cust;
                else if (cust != canon) cmdAliases_.push_back({cust, canon});
            }
        }

        std::sort(cmdAliases_.begin(), cmdAliases_.end(),
                  [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    }

    bool isInsideCanonSandbox(const QString& target) const {
        QFileInfo fi(target);
        QString probe = fi.exists() ? fi.canonicalFilePath() : QString();
        if (probe.isEmpty()) {
            QDir d = fi.dir();
            while (!d.exists()) {
                if (!d.cdUp()) return false;
            }
            QString cp = QFileInfo(d.absolutePath()).canonicalFilePath();
            if (cp.isEmpty()) return false;
            probe = cp;
        }
        return probe == canonSandbox_ || probe.startsWith(canonSandbox_ + "/");
    }

    QString resolveModulePath(const QString& rel, const QString& baseDir) const {
        QString cleaned = stripQuotes(rel).trimmed();
        if (cleaned.isEmpty()) return {};
        const QStringList cands = {
            QDir::cleanPath(baseDir + "/" + cleaned),
            QDir::cleanPath(baseDir + "/" + cleaned + ".tos"),
            QDir::cleanPath(sandboxRoot_ + "/" + cleaned),
            QDir::cleanPath(sandboxRoot_ + "/" + cleaned + ".tos")
        };
        for (const QString& c : cands) {
            if (c != sandboxRoot_ && !c.startsWith(sandboxRoot_ + "/")) continue;
            QFileInfo fi(c);
            if (!fi.exists() || !fi.isFile()) continue;
            QString canon = fi.canonicalFilePath();
            if (canon == canonSandbox_ || canon.startsWith(canonSandbox_ + "/")) return canon;
        }
        return {};
    }

    QStringList normalizeSource(const QString& raw, const QString& baseDir,
                                std::set<QString>& included, int depth) const {
        QStringList out;
        if (depth > kMaxIncludeDepth) return out;
        int cssDepth = 0;

        for (QString line : raw.split('\n')) {
            if (cssDepth > 0) {
                QString t = line.trimmed();
                if (t.isEmpty()) continue;
                int nextD = cssDepth + t.count('{') - t.count('}');
                if (t == "}" && nextD <= 0) { out.append("}"); cssDepth = 0; }
                else { out.append(t); cssDepth = std::max(0, nextD); }
                continue;
            }

            bool inD = false, inS = false;
            for (int k = 0; k + 1 < line.size(); ++k) {
                QChar c = line[k];
                if (c == '\\') { ++k; continue; }
                if (c == '"' && !inS) inD = !inD;
                else if (c == '\'' && !inD) inS = !inS;
                else if (!inD && !inS && c == '/' && line[k + 1] == '/') { line = line.left(k); break; }
            }

            line = line.trimmed();
            if (line.isEmpty() || line.startsWith('#')) continue;
            if (line.startsWith('}') && line.size() > 1) {
                out.append("}");
                line = line.mid(1).trimmed();
            }

            QString norm = (line.endsWith('{') && line.size() > 1)
                ? (rewriteCommand(line.left(line.size() - 1).trimmed()) + " {")
                : rewriteCommand(line);

            if (norm.startsWith("use ")) {
                QString arg = norm.mid(4).trimmed();
                QString mp = resolveModulePath(arg, baseDir);
                if (mp.isEmpty()) {
                    emitPrint("[TLang] Module not found: " + arg);
                } else if (!included.count(mp)) {
                    included.insert(mp);
                    QFile mf(mp);
                    if (mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        out.append(normalizeSource(QString::fromUtf8(mf.readAll()),
                                                   QFileInfo(mp).absolutePath(), included, depth + 1));
                    }
                }
                continue;
            }

            if (norm == "css {" || norm == "style {") {
                out.append("css {");
                cssDepth = 1;
            } else {
                out.append(norm);
            }
        }
        return out;
    }

    QString rewriteCommand(const QString& stmt) const {
        for (const auto& [cust, canon] : cmdAliases_) {
            if (stmt == cust) return canon;
            if (stmt.startsWith(cust + " ")) return canon + stmt.mid(cust.size());
            if (!cust.back().isLetterOrNumber() && stmt.startsWith(cust)) {
                return canon + " " + stmt.mid(cust.size()).trimmed();
            }
        }
        return stmt;
    }

    static QString stripQuotes(const QString& s) {
        QString t = s.trimmed();
        if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') ||
                              (t.front() == '\'' && t.back() == '\''))) {
            return t.mid(1, t.size() - 2);
        }
        return t;
    }

    static QString withPx(const QString& val) {
        bool ok = false;
        val.toDouble(&ok);
        return ok ? (val + "px") : val;
    }

    static QStringList splitArgs(const QString& raw) {
        QStringList args;
        QString cur;
        int depth = 0;
        bool inD = false, inS = false;
        for (int i = 0; i < raw.size(); ++i) {
            QChar c = raw[i];
            if (c == '\\' && i + 1 < raw.size()) { cur += c; cur += raw[++i]; continue; }
            if (c == '"' && !inS) inD = !inD;
            else if (c == '\'' && !inD) inS = !inS;
            else if (!inD && !inS) {
                if (c == '(') depth++;
                else if (c == ')') depth = std::max(0, depth - 1);
                else if (c == ',' && depth == 0) { args.append(cur.trimmed()); cur.clear(); continue; }
            }
            cur += c;
        }
        if (!cur.trimmed().isEmpty()) args.append(cur.trimmed());
        return args;
    }

    QString interpolate(const QString& text) const {
        QString res = text;
        static QRegularExpression re("\\$([A-Za-z_][A-Za-z0-9_]*)");
        QVector<QPair<int, QPair<int, QString>>> reps;
        auto it = re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            auto v = vars_.find(m.captured(1));
            if (v != vars_.end()) {
                reps.push_back({static_cast<int>(m.capturedStart()), {static_cast<int>(m.capturedLength()), v->second}});
            }
        }
        for (int i = reps.size() - 1; i >= 0; --i) {
            res.replace(reps[i].first, reps[i].second.first, reps[i].second.second);
        }
        return res;
    }

    QString normalizeVal(const QString& val) const {
        QString v = stripQuotes(val);
        if (v == customYes_ || v == "yes" || v == "true") return "yes";
        if (v == customNo_ || v == "no" || v == "false") return "no";
        if (v == customNothing_ || v == "nothing" || v == "null") return "";
        return v;
    }

    QString resolveOperand(const QString& raw) const {
        QString t = raw.trimmed();
        if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') ||
                              (t.front() == '\'' && t.back() == '\''))) {
            return interpolate(t.mid(1, t.size() - 2));
        }
        if (vars_.count(t)) return normalizeVal(vars_.at(t));
        return normalizeVal(interpolate(t));
    }

    int findTopLevelOp(const QString& expr, const QStringList& ops, QString& matchedOp) const {
        int depth = 0;
        bool inD = false, inS = false;
        for (int i = expr.size() - 1; i >= 0; --i) {
            QChar c = expr[i];
            if (c == '"' && !inS) inD = !inD;
            else if (c == '\'' && !inD) inS = !inS;
            else if (!inD && !inS) {
                if (c == ')') depth++;
                else if (c == '(') depth = std::max(0, depth - 1);
                else if (depth == 0) {
                    for (const QString& op : ops) {
                        if (i >= op.size() - 1 && expr.mid(i - op.size() + 1, op.size()) == op) {
                            matchedOp = op;
                            return i - op.size() + 1;
                        }
                    }
                }
            }
        }
        return -1;
    }

    QString invokeFunc(const FuncDef& fn, const QStringList& args) {
        std::map<QString, std::pair<bool, QString>> saved;
        for (int p = 0; p < fn.params.size(); ++p) {
            const QString& pn = fn.params[p];
            bool had = vars_.count(pn) > 0;
            saved[pn] = {had, had ? vars_[pn] : QString()};
            vars_[pn] = (p < args.size()) ? args[p] : QString();
        }

        Flow prevFlow = flow_;
        QString prevRet = returnVal_;
        flow_ = Flow::None;
        returnVal_.clear();

        execRange(fn.start, fn.end);
        QString out = returnVal_;

        flow_ = prevFlow;
        returnVal_ = prevRet;

        for (const auto& [pn, st] : saved) {
            if (st.first) vars_[pn] = st.second;
            else vars_.erase(pn);
        }
        vars_["_result"] = out;
        return out;
    }

    QString evalExpr(const QString& expr) {
        QString e = expr.trimmed();
        if (e.isEmpty()) return {};

        if (e.startsWith("call ")) {
            QString rest = e.mid(5).trimmed();
            int lp = rest.indexOf('(');
            QString fn = (lp > 0 && rest.endsWith(')')) ? rest.left(lp).trimmed() : rest;
            QStringList args;
            if (lp > 0 && rest.endsWith(')')) {
                for (const QString& a : splitArgs(rest.mid(lp + 1, rest.size() - lp - 2))) args.append(evalExpr(a));
            }
            return (funcs_.count(fn) && !disabledFuncs_.count(fn)) ? invokeFunc(funcs_[fn], args) : QString();
        }

        if (e.size() >= 2 && e.front() == '(' && e.back() == ')') {
            int depth = 0;
            bool inD = false, inS = false, wraps = true;
            for (int i = 0; i < e.size() - 1; ++i) {
                QChar c = e[i];
                if (c == '"' && !inS) inD = !inD;
                else if (c == '\'' && !inD) inS = !inS;
                else if (!inD && !inS) {
                    if (c == '(') depth++;
                    else if (c == ')') depth--;
                    if (depth == 0) { wraps = false; break; }
                }
            }
            if (wraps) return evalExpr(e.mid(1, e.size() - 2));
        }

        QString op;
        int idx = findTopLevelOp(e, {" + ", " - "}, op);
        if (idx < 0) idx = findTopLevelOp(e, {" * ", " / ", " % "}, op);
        if (idx > 0) {
            QString ls = evalExpr(e.left(idx));
            QString rs = evalExpr(e.mid(idx + op.size()));
            bool ok1 = false, ok2 = false;
            double a = ls.toDouble(&ok1), b = rs.toDouble(&ok2);
            if (ok1 && ok2) {
                if (op == " + ") return QString::number(a + b);
                if (op == " - ") return QString::number(a - b);
                if (op == " * ") return QString::number(a * b);
                if (op == " / ") return (b == 0.0) ? "0" : QString::number(a / b);
                if (op == " % ") return (b == 0.0) ? "0" : QString::number(std::fmod(a, b));
            } else if (op == " + ") {
                return ls + rs;
            }
        }

        static QRegularExpression fnRe("^([A-Za-z_][A-Za-z0-9_]*)\\((.*)\\)$");
        auto fm = fnRe.match(e);
        if (fm.hasMatch()) {
            QString fn = fm.captured(1).toLower();
            QStringList rawArgs = splitArgs(fm.captured(2));
            QStringList a;
            for (const QString& ra : rawArgs) a.append(evalExpr(ra));

            if (fn == "rgb" && a.size() >= 3) {
                return QColor(qBound(0, a[0].toInt(), 255), qBound(0, a[1].toInt(), 255), qBound(0, a[2].toInt(), 255))
                    .name(QColor::HexRgb).toUpper();
            }
            if ((fn == "random" || fn == "rand") && a.size() >= 2) {
                int lo = a[0].toInt(), hi = a[1].toInt();
                if (lo > hi) std::swap(lo, hi);
                return QString::number((lo == hi) ? lo : QRandomGenerator::global()->bounded(lo, hi + 1));
            }
            if (fn == "abs" && a.size() >= 1) return QString::number(std::fabs(a[0].toDouble()));
            if (fn == "round" && a.size() >= 1) return QString::number(qRound(a[0].toDouble()));
            if (fn == "floor" && a.size() >= 1) return QString::number(static_cast<qint64>(std::floor(a[0].toDouble())));
            if (fn == "ceil" && a.size() >= 1) return QString::number(static_cast<qint64>(std::ceil(a[0].toDouble())));
            if (fn == "sqrt" && a.size() >= 1) return QString::number(std::sqrt(std::max(0.0, a[0].toDouble())));
            if (fn == "pow" && a.size() >= 2) return QString::number(std::pow(a[0].toDouble(), a[1].toDouble()));
            if (fn == "min" && a.size() >= 2) return QString::number(std::min(a[0].toDouble(), a[1].toDouble()));
            if (fn == "max" && a.size() >= 2) return QString::number(std::max(a[0].toDouble(), a[1].toDouble()));
            if (fn == "mod" && a.size() >= 2) {
                double b = a[1].toDouble();
                return (b == 0.0) ? "0" : QString::number(std::fmod(a[0].toDouble(), b));
            }
            if (fn == "len" && a.size() >= 1) {
                QString r0 = rawArgs[0].trimmed();
                return QString::number(lists_.count(r0) ? lists_[r0].size() : a[0].size());
            }
            if (fn == "upper" && a.size() >= 1) return a[0].toUpper();
            if (fn == "lower" && a.size() >= 1) return a[0].toLower();
            if (fn == "trim" && a.size() >= 1) return a[0].trimmed();
            if (fn == "contains" && a.size() >= 2) return a[0].contains(a[1]) ? "yes" : "no";
            if (fn == "replace" && a.size() >= 3) { QString s = a[0]; return s.replace(a[1], a[2]); }
            if (fn == "substr" && a.size() >= 2) {
                int pos = std::max(0, a[1].toInt());
                return a[0].mid(pos, a.size() >= 3 ? a[2].toInt() : -1);
            }
            if (fn == "time") return QDateTime::currentDateTime().toString(a.isEmpty() ? "HH:mm:ss" : a[0]);
            if (fn == "date") return QDateTime::currentDateTime().toString(a.isEmpty() ? "yyyy-MM-dd" : a[0]);
            if (fn == "clipboard") return QApplication::clipboard() ? QApplication::clipboard()->text() : QString();
            if (fn == "exists" && a.size() >= 1) {
                QString p = safePath(a[0]);
                return (!p.isEmpty() && QFileInfo::exists(p)) ? "yes" : "no";
            }
            if (fn == "listdir") {
                QString p = a.isEmpty() ? sandboxRoot_ : safePath(a[0]);
                if (p.isEmpty()) return {};
                return QDir(p).entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name).join(", ");
            }

            QString orig = fm.captured(1);
            if (funcs_.count(orig) && !disabledFuncs_.count(orig)) return invokeFunc(funcs_[orig], a);
        }

        if (e.size() >= 2 && ((e.front() == '"' && e.back() == '"') ||
                              (e.front() == '\'' && e.back() == '\''))) {
            return interpolate(e.mid(1, e.size() - 2));
        }
        return resolveOperand(e);
    }

    bool isTruthy(const QString& raw) {
        QString v = evalExpr(raw);
        return v == "yes" || (!v.isEmpty() && v != "no" && v != "0");
    }

    int findMatchingBrace(int openIdx) const {
        int depth = 1;
        for (int i = openIdx + 1; i < lines_.size(); ++i) {
            if (lines_[i].endsWith('{')) depth++;
            if (lines_[i] == "}") depth--;
            if (depth == 0) return i;
        }
        return -1;
    }

    int findMatchingCssBrace(int openIdx) const {
        int depth = 1;
        for (int i = openIdx + 1; i < lines_.size(); ++i) {
            depth += lines_[i].count('{') - lines_[i].count('}');
            if (depth <= 0) return i;
        }
        return -1;
    }

    bool evalCondition(const QString& cond) {
        QString c = cond.trimmed();
        QString lo;
        int li = findTopLevelOp(c, {" or "}, lo);
        if (li > 0) return evalCondition(c.left(li)) || evalCondition(c.mid(li + 4));
        li = findTopLevelOp(c, {" and "}, lo);
        if (li > 0) return evalCondition(c.left(li)) && evalCondition(c.mid(li + 5));
        if (c.startsWith("not ")) return !evalCondition(c.mid(4).trimmed());

        auto splitOp = [&](const QStringList& ops, QString& lhs, QString& rhs) -> bool {
            for (const QString& op : ops) {
                QString sep = " " + op + " ";
                int idx = c.indexOf(sep);
                if (idx >= 0) {
                    lhs = evalExpr(c.left(idx));
                    rhs = evalExpr(c.mid(idx + sep.size()));
                    return true;
                }
            }
            return false;
        };

        QString lhs, rhs;
        if (splitOp({customIsNot_, "is not", "!="}, lhs, rhs)) return lhs != rhs;
        if (splitOp({">="}, lhs, rhs)) return lhs.toDouble() >= rhs.toDouble();
        if (splitOp({"<="}, lhs, rhs)) return lhs.toDouble() <= rhs.toDouble();
        if (splitOp({customAbove_, "above", ">"}, lhs, rhs)) return lhs.toDouble() > rhs.toDouble();
        if (splitOp({customBelow_, "below", "<"}, lhs, rhs)) return lhs.toDouble() < rhs.toDouble();
        if (splitOp({customIs_, "is", "=="}, lhs, rhs)) return lhs == rhs;
        return isTruthy(c);
    }

    QString safePath(const QString& rel) const {
        QString p = stripQuotes(rel).trimmed();
        if (p == "/tos_space" || p == "/tos_space/") p.clear();
        else if (p.startsWith("/tos_space/")) p = p.mid(11);
        else if (p.startsWith("/home/usr/")) p = p.mid(10);
        else if (p.startsWith("~/")) p = p.mid(2);

        QString full = p.isEmpty() ? sandboxRoot_ : QDir::cleanPath(sandboxRoot_ + "/" + p);
        if (full != sandboxRoot_ && !full.startsWith(sandboxRoot_ + "/")) return {};
        if (!isInsideCanonSandbox(full)) return {};
        return full;
    }

    static QString resolveShellBinary() {
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            QString sh = QDir(prefix).filePath("bin/sh");
            if (QFileInfo(sh).isExecutable()) return sh;
        }
        if (QFileInfo("/bin/sh").isExecutable()) return "/bin/sh";
        if (QFileInfo("/system/bin/sh").isExecutable()) return "/system/bin/sh";
        return "sh";
    }

    void refreshStyleSheet() {
        if (!activeWindow_) return;
        QString combined = baseCss_;
        for (const auto& [sel, block] : quickStyleMap_) combined += "\n" + sel + " { " + block + "}";
        activeWindow_->setStyleSheet(combined);
    }

    void appendStyleSheet(const QString& qss) {
        if (!activeWindow_ || qss.trimmed().isEmpty()) return;
        baseCss_ += "\n" + qss;
        refreshStyleSheet();
    }

    void applyBuiltInTheme(const QString& name) {
        QString t = name.trimmed().toLower();
        QString bg = "#0b0b0e", side = "#101014", card = "#131319", bd = "#22222c";
        QString btnBg = "#1a1a22", btnHv = "#22222d", text = "#f4f4f5", muted = "#a1a1aa", acc = "#e4e4e7";

        if (t == "light") {
            bg = "#f8f9fb"; side = "#eef0f4"; card = "#ffffff"; bd = "#d4d4dc";
            btnBg = "#f1f2f6"; btnHv = "#e4e6ee"; text = "#18181b"; muted = "#52525b"; acc = "#2563eb";
        } else if (t == "oled" || t == "black") {
            bg = "#000000"; side = "#050507"; card = "#0a0a0d"; bd = "#1f1f26";
            btnBg = "#111116"; btnHv = "#1a1a22"; acc = "#ffffff";
        } else if (t == "midnight" || t == "slate") {
            bg = "#090d16"; side = "#0d1321"; card = "#111827"; bd = "#1f2937";
            btnBg = "#1e293b"; btnHv = "#273549"; acc = "#94a3b8";
        } else if (t == "terminal" || t == "hacker") {
            bg = "#050806"; side = "#080d0a"; card = "#0c140f"; bd = "#1a3022";
            btnBg = "#101f16"; btnHv = "#182e21"; text = "#d1fae5"; muted = "#6ee7b7"; acc = "#4ade80";
        }

        appendStyleSheet(QString(R"(
            QWidget#tos_root { background-color: %1; color: %7; font-size: 13px; }
            QFrame#tos_sidebar { background-color: %2; border-right: 1px solid %4; }
            QFrame[tosCard="true"] { background-color: %3; border: 1px solid %4; border-radius: 10px; }
            QFrame#tos_divider { background-color: %4; margin: 4px 0px; }
            QPushButton { background-color: %5; color: %7; border: 1px solid %4; border-radius: 7px; padding: 8px 12px; font-weight: 600; }
            QPushButton:hover { background-color: %6; border-color: %9; }
            QPushButton:pressed { background-color: %2; border-color: %9; }
            QPushButton[tosNav="true"] { background-color: transparent; color: %8; border: 1px solid transparent; border-radius: 7px; padding: 9px 12px; text-align: left; font-weight: 500; }
            QPushButton[tosNav="true"]:hover { background-color: %5; color: %7; }
            QPushButton[tosNav="true"]:checked { background-color: %6; color: %7; border: 1px solid %4; font-weight: 600; }
            QLineEdit, QTextEdit, QComboBox { background-color: %2; color: %7; border: 1px solid %4; border-radius: 7px; padding: 7px 10px; }
            QLineEdit:focus, QTextEdit:focus, QComboBox:focus { border: 1px solid %9; }
            QCheckBox { color: %7; spacing: 8px; }
            QProgressBar { background-color: %2; border: 1px solid %4; border-radius: 6px; text-align: center; color: %7; }
            QProgressBar::chunk { background-color: %9; border-radius: 5px; }
            QSlider::groove:horizontal { height: 6px; background: %4; border-radius: 3px; }
            QSlider::sub-page:horizontal { background: %9; border-radius: 3px; }
            QSlider::handle:horizontal { background: %7; border: 1px solid %4; width: 14px; height: 14px; margin: -4px 0; border-radius: 7px; }
        )").arg(bg, side, card, bd, btnBg, btnHv, text, muted, acc));
    }

    void applyQuickStyle(const QString& args) {
        if (!activeWindow_) return;
        QStringList toks;
        static QRegularExpression tokRe("\"([^\"]*)\"|'([^']*)'|(\\S+)");
        auto it = tokRe.globalMatch(interpolate(args));
        while (it.hasNext()) {
            auto m = it.next();
            if (!m.captured(1).isNull()) toks.append(m.captured(1));
            else if (!m.captured(2).isNull()) toks.append(m.captured(2));
            else toks.append(m.captured(3));
        }
        if (toks.size() < 2) return;

        QString tgt = toks[0];
        QString sel;
        QWidget* direct = nullptr;

        if (tgt == "window") {
            if (activeWindow_->objectName().isEmpty()) activeWindow_->setObjectName("tos_root");
            sel = "QWidget#" + activeWindow_->objectName();
        } else if (tgt == "sidebar") sel = "QFrame#tos_sidebar";
        else if (tgt == "cards" || tgt == "card") sel = "QFrame[tosCard=\"true\"]";
        else if (tgt == "nav") sel = "QPushButton[tosNav=\"true\"]";
        else if (tgt == "button" || tgt == "buttons") sel = "QPushButton";
        else if (tgt == "input" || tgt == "inputs") sel = "QLineEdit, QTextEdit, QComboBox";
        else if (tgt == "text" || tgt == "texts" || tgt == "label" || tgt == "labels") sel = "QLabel";
        else if (tgt == "last") {
            if (!lastWidget_) return;
            if (lastWidget_->objectName().isEmpty()) lastWidget_->setObjectName("tos_w_" + QString::number(++widgetCounter_));
            sel = "#" + lastWidget_->objectName();
            direct = lastWidget_;
        } else {
            sel = "#" + tgt;
            if (namedWidgets_.count(tgt)) direct = namedWidgets_[tgt];
            else if (labels_.count(tgt)) direct = labels_[tgt];
            else if (inputs_.count(tgt)) direct = inputs_[tgt];
            else if (textareas_.count(tgt)) direct = textareas_[tgt];
            else if (boxes_.count(tgt)) direct = boxes_[tgt];
        }

        QString rules, hv;
        Qt::Alignment align = Qt::AlignLeft;
        bool hasAlign = false;

        for (int i = 1; i < toks.size(); ++i) {
            QString k = toks[i].toLower();
            auto nv = [&]() -> QString { return (i + 1 < toks.size()) ? toks[++i] : QString(); };

            if (k == "bg" || k == "background") rules += "background-color: " + nv() + "; ";
            else if (k == "color") rules += "color: " + nv() + "; ";
            else if (k == "size") rules += "font-size: " + withPx(nv()) + "; ";
            else if (k == "font") rules += "font-family: \"" + nv() + "\"; ";
            else if (k == "radius") rules += "border-radius: " + withPx(nv()) + "; ";
            else if (k == "padding") rules += "padding: " + withPx(nv()) + "; ";
            else if (k == "margin") rules += "margin: " + withPx(nv()) + "; ";
            else if (k == "border") {
                QString v = nv();
                rules += (v == "none" || v == "0") ? "border: none; " : ("border: 1px solid " + v + "; ");
            } else if (k == "width") {
                QString v = withPx(nv());
                rules += "min-width: " + v + "; max-width: " + v + "; ";
            } else if (k == "height") {
                QString v = withPx(nv());
                rules += "min-height: " + v + "; max-height: " + v + "; ";
            } else if (k == "bold") rules += "font-weight: bold; ";
            else if (k == "italic") rules += "font-style: italic; ";
            else if (k == "hover") hv += "background-color: " + nv() + "; ";
            else if (k == "hover-border") hv += "border-color: " + nv() + "; ";
            else if (k == "hover-color") hv += "color: " + nv() + "; ";
            else if (k == "align") {
                QString v = nv().toLower();
                hasAlign = true;
                if (v == "center") align = Qt::AlignCenter;
                else if (v == "right") align = Qt::AlignRight | Qt::AlignVCenter;
                else align = Qt::AlignLeft | Qt::AlignVCenter;
            }
        }

        if (hasAlign && direct) {
            if (auto* l = qobject_cast<QLabel*>(direct)) l->setAlignment(align);
            else if (auto* ed = qobject_cast<QLineEdit*>(direct)) ed->setAlignment(align);
        }
        if (!rules.isEmpty()) quickStyleMap_[sel] = rules;
        if (!hv.isEmpty()) quickStyleMap_[sel + ":hover"] = hv;
        refreshStyleSheet();
    }

    bool execRange(int start, int end) {
        for (int i = start; i < end; ++i) {
            if (flow_ != Flow::None) return true;
            if (++stepCount_ > kMaxSteps) {
                emitPrint("[TLang] Step limit reached.");
                return false;
            }

            const QString& line = lines_[i];
            if (line == "}") continue;
            if (line == "break") { flow_ = Flow::Break; return true; }
            if (line == "continue") { flow_ = Flow::Continue; return true; }
            if (line == "return") { returnVal_.clear(); flow_ = Flow::Return; return true; }
            if (line.startsWith("return ")) { returnVal_ = evalExpr(line.mid(7)); flow_ = Flow::Return; return true; }

            if (line.startsWith("theme ")) { applyBuiltInTheme(line.mid(6)); continue; }

            if (line == "css {") {
                int cl = findMatchingCssBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for css block."); return false; }
                QString css;
                for (int c = i + 1; c < cl; ++c) css += lines_[c] + "\n";
                appendStyleSheet(interpolate(css));
                i = cl;
                continue;
            }

            if (line.startsWith("copy ")) {
                if (auto* cb = QApplication::clipboard()) cb->setText(evalExpr(line.mid(5)));
                continue;
            }

            if (line.startsWith("pick color into ")) {
                if (!allowModalDialog()) continue;
                inModal_ = true;
                QString vn = line.mid(16).trimmed();
                QColor init(vars_.count(vn) ? vars_[vn] : "#18181b");
                if (!init.isValid()) init = QColor("#18181b");
                QColor chosen = QColorDialog::getColor(init, activeWindow_, "Pick Color");
                inModal_ = false;
                if (chosen.isValid()) {
                    setVar(vn, chosen.name(QColor::HexRgb).toUpper());
                    setVar(vn + "_r", QString::number(chosen.red()));
                    setVar(vn + "_g", QString::number(chosen.green()));
                    setVar(vn + "_b", QString::number(chosen.blue()));
                }
                continue;
            }

            if (line.startsWith("clear ")) {
                QString n = line.mid(6).trimmed();
                setVar(n, "");
                if (lists_.count(n)) lists_[n].clear();
                continue;
            }

            if (line.startsWith("alert ")) {
                if (!allowModalDialog()) continue;
                QStringList parts = splitArgs(line.mid(6));
                QString title = (parts.size() >= 2) ? sanitizeSingleLine(evalExpr(parts[0]), 64) : "T OS";
                QString msg = (parts.size() >= 2) ? evalExpr(parts[1]) : evalExpr(line.mid(6));
                inModal_ = true;
                if (msg.size() > 240 || msg.count('\n') > 5) {
                    showScrollableAlert(title, msg);
                } else {
                    QMessageBox::information(activeWindow_, title, clampDialogText(msg));
                }
                inModal_ = false;
                continue;
            }
            if (line.startsWith("confirm ")) {
                QString rest = line.mid(8).trimmed();
                QString vn = rest.section(' ', 0, 0);
                if (!allowModalDialog()) { setVar(vn, "no"); continue; }
                QString q = clampDialogText(evalExpr(rest.mid(vn.size()).trimmed()));
                inModal_ = true;
                auto ans = QMessageBox::question(activeWindow_, "Confirm", q,
                                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                inModal_ = false;
                setVar(vn, (ans == QMessageBox::Yes) ? "yes" : "no");
                continue;
            }
            if (line.startsWith("prompt ")) {
                if (!allowModalDialog()) continue;
                QString rest = line.mid(7).trimmed();
                QString vn = rest.section(' ', 0, 0);
                QString lbl = clampDialogText(evalExpr(rest.mid(vn.size()).trimmed()), 200, 4, 48);
                bool ok = false;
                QString def = vars_.count(vn) ? vars_[vn] : QString();
                inModal_ = true;
                QString val = QInputDialog::getText(activeWindow_, "Input", lbl, QLineEdit::Normal, def, &ok);
                inModal_ = false;
                if (ok) setVar(vn, val);
                continue;
            }

            if (line.startsWith("show ")) {
                QString n = line.mid(5).trimmed();
                if (namedWidgets_.count(n) && namedWidgets_[n]) namedWidgets_[n]->show();
                continue;
            }
            if (line.startsWith("hide ")) {
                QString n = line.mid(5).trimmed();
                if (namedWidgets_.count(n) && namedWidgets_[n]) namedWidgets_[n]->hide();
                continue;
            }
            if (line.startsWith("enable ")) {
                QString n = line.mid(7).trimmed();
                if (namedWidgets_.count(n) && namedWidgets_[n]) namedWidgets_[n]->setEnabled(true);
                continue;
            }
            if (line.startsWith("disable ")) {
                QString n = line.mid(8).trimmed();
                if (namedWidgets_.count(n) && namedWidgets_[n]) namedWidgets_[n]->setEnabled(false);
                continue;
            }
            if (line.startsWith("title ") && activeWindow_) {
                activeWindow_->setWindowTitle(sanitizeSingleLine(evalExpr(line.mid(6)), 64));
                continue;
            }

            if (line == "stop timers") { stopAllTimers(); continue; }
            if ((line.startsWith("every ") || line.startsWith("after ")) && line.endsWith('{')) {
                bool rep = line.startsWith("every ");
                int ms = std::max(50, evalExpr(line.mid(6, line.size() - 7)).toInt());
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for timer."); return false; }

                if (static_cast<int>(timers_.size()) < kMaxTimers) {
                    auto* tm = new QTimer(activeWindow_);
                    tm->setSingleShot(!rep);
                    tm->setInterval(ms);
                    auto self = shared_from_this();
                    int bs = i + 1, be = cl;
                    QObject::connect(tm, &QTimer::timeout, [self, bs, be]() { self->callBlock(bs, be); });
                    timers_.push_back(tm);
                    tm->start();
                } else {
                    emitPrint("[TLang] Timer limit reached.");
                }
                i = cl;
                continue;
            }

            if (line.startsWith("list ")) {
                QString rest = line.mid(5).trimmed();
                QString name = rest.section(' ', 0, 0);
                QString init = rest.mid(name.size()).trimmed();
                QStringList items;
                if (!init.isEmpty()) {
                    for (const QString& it : splitArgs(stripQuotes(init))) items.append(evalExpr(it));
                }
                lists_[name] = items;
                continue;
            }
            if (line.startsWith("push ") && line.contains(" to ")) {
                QString b = line.mid(5);
                int idx = b.lastIndexOf(" to ");
                lists_[b.mid(idx + 4).trimmed()].append(evalExpr(b.left(idx)));
                continue;
            }
            if (line.startsWith("pop ")) {
                QString b = line.mid(4).trimmed();
                QString name = b, outVar;
                if (b.contains(" into ")) {
                    int idx = b.indexOf(" into ");
                    name = b.left(idx).trimmed();
                    outVar = b.mid(idx + 6).trimmed();
                }
                QString val = (lists_.count(name) && !lists_[name].isEmpty()) ? lists_[name].takeLast() : QString();
                if (!outVar.isEmpty()) setVar(outVar, val);
                continue;
            }
            if (line.startsWith("get ") && line.contains(" into ")) {
                QString b = line.mid(4);
                int idx = b.lastIndexOf(" into ");
                QStringList lhs = b.left(idx).trimmed().split(' ', Qt::SkipEmptyParts);
                QString outVar = b.mid(idx + 6).trimmed();
                if (lhs.size() >= 2) {
                    int pos = evalExpr(lhs[1]).toInt();
                    QString val = (lists_.count(lhs[0]) && pos >= 0 && pos < lists_[lhs[0]].size()) ? lists_[lhs[0]][pos] : QString();
                    setVar(outVar, val);
                }
                continue;
            }
            if (line.startsWith("setitem ") && line.contains(" to ")) {
                QString b = line.mid(8);
                int idx = b.indexOf(" to ");
                QStringList lhs = b.left(idx).trimmed().split(' ', Qt::SkipEmptyParts);
                QString val = evalExpr(b.mid(idx + 4));
                if (lhs.size() >= 2) {
                    int pos = evalExpr(lhs[1]).toInt();
                    if (lists_.count(lhs[0]) && pos >= 0 && pos < lists_[lhs[0]].size()) lists_[lhs[0]][pos] = val;
                }
                continue;
            }
            if (line.startsWith("listlen ") && line.contains(" into ")) {
                QString b = line.mid(8);
                int idx = b.indexOf(" into ");
                QString name = b.left(idx).trimmed();
                setVar(b.mid(idx + 6).trimmed(), QString::number(lists_.count(name) ? lists_[name].size() : 0));
                continue;
            }
            if (line.startsWith("join ") && line.contains(" into ")) {
                QString b = line.mid(5);
                int idx = b.lastIndexOf(" into ");
                QString lhs = b.left(idx).trimmed();
                QString name = lhs.section(' ', 0, 0);
                QString sep = stripQuotes(lhs.mid(name.size()).trimmed());
                setVar(b.mid(idx + 6).trimmed(), lists_.count(name) ? lists_[name].join(sep) : QString());
                continue;
            }
            if (line.startsWith("split ") && line.contains(" into ")) {
                QString b = line.mid(6);
                int idx = b.lastIndexOf(" into ");
                QStringList args = splitArgs(b.left(idx).trimmed());
                if (args.size() >= 2) {
                    lists_[b.mid(idx + 6).trimmed()] = evalExpr(args[0]).split(evalExpr(args[1]), Qt::SkipEmptyParts);
                }
                continue;
            }

            if (line == "scroll {") {
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for scroll."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* sc = new QScrollArea();
                    sc->setWidgetResizable(true);
                    sc->setFrameShape(QFrame::NoFrame);
                    sc->setStyleSheet("QScrollArea { background: transparent; border: none; }");
                    auto* inner = new QWidget(sc);
                    inner->setStyleSheet("background: transparent;");
                    auto* il = new QVBoxLayout(inner);
                    il->setContentsMargins(0, 0, 4, 0);
                    il->setSpacing(pl->spacing());
                    sc->setWidget(inner);
                    pl->addWidget(sc, 1);
                    lastWidget_ = sc;
                    layoutStack_.push_back(il);
                    bool ok = execRange(i + 1, cl);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = cl;
                continue;
            }

            if (line == "row {") {
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for row."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* rl = new QHBoxLayout();
                    rl->setSpacing(pl->spacing());
                    rl->setContentsMargins(0, 0, 0, 0);
                    pl->addLayout(rl);
                    layoutStack_.push_back(rl);
                    bool ok = execRange(i + 1, cl);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = cl;
                continue;
            }

            if ((line == "col {" || line.startsWith("col ") ||
                 line == "sidebar {" || line.startsWith("sidebar ")) && line.endsWith('{')) {
                bool sb = line.startsWith("sidebar");
                QString arg = line.mid(sb ? 7 : 3, line.size() - (sb ? 8 : 4)).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for col/sidebar."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* fr = new QFrame();
                    fr->setFrameShape(QFrame::NoFrame);
                    fr->setAttribute(Qt::WA_StyledBackground, true);
                    if (sb) fr->setObjectName("tos_sidebar");
                    if (!arg.isEmpty()) {
                        bool okW = false;
                        int w = arg.toInt(&okW);
                        if (okW && w > 0) fr->setFixedWidth(qBound(40, w, 800));
                        else if (!sb) registerWidget(arg, fr);
                    }
                    auto* vl = new QVBoxLayout(fr);
                    vl->setContentsMargins(sb ? 10 : 0, sb ? 12 : 0, sb ? 10 : 0, sb ? 12 : 0);
                    vl->setSpacing(6);
                    pl->addWidget(fr);
                    lastWidget_ = fr;
                    layoutStack_.push_back(vl);
                    bool ok = execRange(i + 1, cl);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = cl;
                continue;
            }

            if ((line == "card {" || line.startsWith("card ")) && line.endsWith('{')) {
                QString name = line.mid(4, line.size() - 5).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for card."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* card = new QFrame();
                    card->setFrameShape(QFrame::NoFrame);
                    card->setAttribute(Qt::WA_StyledBackground, true);
                    card->setProperty("tosCard", true);
                    if (!name.isEmpty()) { boxes_[name] = card; registerWidget(name, card); }
                    else lastWidget_ = card;
                    auto* clay = new QVBoxLayout(card);
                    clay->setContentsMargins(14, 12, 14, 12);
                    clay->setSpacing(8);
                    pl->addWidget(card);
                    layoutStack_.push_back(clay);
                    bool ok = execRange(i + 1, cl);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = cl;
                continue;
            }

            if (line == "pages {") {
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for pages."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* st = new QStackedWidget();
                    st->setObjectName("tos_pages");
                    st->setAttribute(Qt::WA_StyledBackground, true);
                    pl->addWidget(st, 1);
                    activeStack_ = st;
                    lastWidget_ = st;
                    if (!execRange(i + 1, cl)) return false;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("page ") && line.endsWith('{')) {
                QString pid = line.mid(5, line.size() - 6).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for page: " + pid); return false; }
                if (activeStack_) {
                    auto* pw = new QWidget();
                    pw->setObjectName("page_" + pid);
                    pw->setAttribute(Qt::WA_StyledBackground, true);
                    auto* pl = new QVBoxLayout(pw);
                    pl->setContentsMargins(16, 14, 16, 14);
                    pl->setSpacing(10);
                    int idx = activeStack_->addWidget(pw);
                    pageIndices_[pid] = idx;
                    if (idx == 0 && navButtons_.count(pid) && navButtons_[pid]) navButtons_[pid]->setChecked(true);
                    layoutStack_.push_back(pl);
                    bool ok = execRange(i + 1, cl);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("nav ") && line.contains("->") && currentLayout()) {
                QString b = line.mid(4);
                int arr = b.indexOf("->");
                QString lbl = stripQuotes(b.left(arr).trimmed());
                QString pid = b.mid(arr + 2).trimmed();

                auto* btn = new QPushButton(lbl);
                btn->setCursor(Qt::PointingHandCursor);
                btn->setCheckable(true);
                btn->setProperty("tosNav", true);
                if (navButtons_.empty()) btn->setChecked(true);
                navButtons_[pid] = btn;
                auto self = shared_from_this();
                QObject::connect(btn, &QPushButton::clicked, [self, pid]() { self->switchPage(pid); });
                currentLayout()->addWidget(btn);
                lastWidget_ = btn;
                continue;
            }

            if (line.startsWith("goto ")) { switchPage(line.mid(5).trimmed()); continue; }
            if (line == "spacer" && currentLayout()) { currentLayout()->addStretch(1); continue; }
            if (line == "divider" && currentLayout()) {
                auto* div = new QFrame();
                div->setObjectName("tos_divider");
                div->setFixedHeight(1);
                div->setAttribute(Qt::WA_StyledBackground, true);
                currentLayout()->addWidget(div);
                lastWidget_ = div;
                continue;
            }

            if (line.startsWith("add box ") && currentLayout()) {
                QStringList parts = line.mid(8).split(' ', Qt::SkipEmptyParts);
                if (!parts.isEmpty()) {
                    auto* box = new QFrame();
                    box->setFrameShape(QFrame::NoFrame);
                    box->setAttribute(Qt::WA_StyledBackground, true);
                    box->setMinimumHeight(qBound(1, parts.size() >= 2 ? parts[1].toInt() : 64, 800));
                    boxes_[parts[0]] = box;
                    registerWidget(parts[0], box);
                    currentLayout()->addWidget(box);
                }
                continue;
            }

            if (line.startsWith("add progress ") && currentLayout()) {
                QStringList parts = line.mid(13).split(' ', Qt::SkipEmptyParts);
                if (!parts.isEmpty()) {
                    int maxV = std::max(1, parts.size() >= 2 ? evalExpr(parts[1]).toInt() : 100);
                    int initV = qBound(0, parts.size() >= 3 ? evalExpr(parts[2]).toInt() : 0, maxV);
                    auto* bar = new QProgressBar();
                    bar->setRange(0, maxV);
                    bar->setValue(initV);
                    progressBars_[parts[0]] = bar;
                    vars_[parts[0]] = QString::number(initV);
                    registerWidget(parts[0], bar);
                    currentLayout()->addWidget(bar);
                }
                continue;
            }

            if (line.startsWith("add image ") && currentLayout()) {
                QString rest = line.mid(10).trimmed();
                QString name = rest.section(' ', 0, 0);
                QStringList parts;
                static QRegularExpression tokRe("\"([^\"]*)\"|'([^']*)'|(\\S+)");
                auto it = tokRe.globalMatch(rest.mid(name.size()).trimmed());
                while (it.hasNext()) {
                    auto m = it.next();
                    if (!m.captured(1).isNull()) parts.append(m.captured(1));
                    else if (!m.captured(2).isNull()) parts.append(m.captured(2));
                    else parts.append(m.captured(3));
                }
                if (!parts.isEmpty()) {
                    QString p = safePath(interpolate(parts[0]));
                    int w = qBound(16, parts.size() >= 2 ? parts[1].toInt() : 200, 1200);
                    int h = qBound(16, parts.size() >= 3 ? parts[2].toInt() : 140, 900);
                    auto* lbl = new QLabel();
                    lbl->setAlignment(Qt::AlignCenter);
                    if (!p.isEmpty() && QFileInfo::exists(p)) {
                        QPixmap pm(p);
                        if (!pm.isNull()) lbl->setPixmap(pm.scaled(w, h, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    }
                    labels_[name] = lbl;
                    registerWidget(name, lbl);
                    currentLayout()->addWidget(lbl);
                }
                continue;
            }

            if (line.startsWith("add checkbox ") && line.endsWith('{')) {
                QString rest = line.mid(13, line.size() - 14).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for checkbox."); return false; }
                QString vn = rest.section(' ', 0, 0);
                QString lbl = stripQuotes(rest.mid(vn.size()).trimmed());
                if (lbl.isEmpty()) lbl = vn;
                if (currentLayout()) {
                    auto* cb = new QCheckBox(lbl);
                    cb->setCursor(Qt::PointingHandCursor);
                    checkboxes_[vn] = cb;
                    vars_[vn] = "no";
                    registerWidget(vn, cb);
                    auto self = shared_from_this();
                    int bs = i + 1, be = cl;
                    QObject::connect(cb, &QCheckBox::toggled, [self, vn, bs, be](bool chk) {
                        self->vars_[vn] = chk ? "yes" : "no";
                        self->callBlock(bs, be);
                    });
                    currentLayout()->addWidget(cb);
                }
                i = cl;
                continue;
            }

            if (line.startsWith("add dropdown ") && line.endsWith('{')) {
                QString rest = line.mid(13, line.size() - 14).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for dropdown."); return false; }
                QString vn = rest.section(' ', 0, 0);
                QString opts = stripQuotes(rest.mid(vn.size()).trimmed());
                if (currentLayout()) {
                    auto* dd = new QComboBox();
                    dd->setCursor(Qt::PointingHandCursor);
                    for (QString o : opts.split(',', Qt::SkipEmptyParts)) dd->addItem(o.trimmed());
                    dropdowns_[vn] = dd;
                    vars_[vn] = dd->currentText();
                    registerWidget(vn, dd);
                    auto self = shared_from_this();
                    int bs = i + 1, be = cl;
                    QObject::connect(dd, &QComboBox::currentTextChanged, [self, vn, bs, be](const QString& txt) {
                        self->vars_[vn] = txt;
                        self->callBlock(bs, be);
                    });
                    currentLayout()->addWidget(dd);
                }
                i = cl;
                continue;
            }

            if (line.startsWith("to ") && line.endsWith('{')) {
                QString sig = line.mid(3, line.size() - 4).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for action: " + sig); return false; }
                FuncDef fd{i + 1, cl, {}};
                QString name = sig;
                int lp = sig.indexOf('(');
                if (lp > 0 && sig.endsWith(')')) {
                    name = sig.left(lp).trimmed();
                    for (const QString& p : sig.mid(lp + 1, sig.size() - lp - 2).split(',', Qt::SkipEmptyParts)) {
                        fd.params.append(p.trimmed());
                    }
                }
                funcs_[name] = fd;
                i = cl;
                continue;
            }

            if (line.startsWith("add slider ") && line.endsWith('{')) {
                QStringList parts = line.mid(11, line.size() - 12).trimmed().split(' ', Qt::SkipEmptyParts);
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for slider."); return false; }
                if (parts.size() >= 3 && currentLayout()) {
                    QString vn = parts[0];
                    int lo = parts[1].toInt(), hi = parts[2].toInt();
                    int init = (parts.size() >= 4) ? resolveOperand(parts[3]).toInt() : lo;
                    auto* sl = new QSlider(Qt::Horizontal);
                    sl->setRange(lo, hi);
                    sl->setValue(init);
                    sl->setCursor(Qt::PointingHandCursor);
                    sliders_[vn] = sl;
                    vars_[vn] = QString::number(init);
                    registerWidget(vn, sl);
                    auto self = shared_from_this();
                    int bs = i + 1, be = cl;
                    QObject::connect(sl, &QSlider::valueChanged, [self, vn, bs, be](int v) {
                        self->vars_[vn] = QString::number(v);
                        self->callBlock(bs, be);
                    });
                    currentLayout()->addWidget(sl);
                }
                i = cl;
                continue;
            }

            if (line.startsWith("add button ") && line.endsWith('{')) {
                QString lbl = stripQuotes(line.mid(11, line.size() - 12).trimmed());
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for button."); return false; }
                if (auto* pl = currentLayout()) {
                    auto* btn = new QPushButton(lbl);
                    btn->setCursor(Qt::PointingHandCursor);
                    auto self = shared_from_this();
                    int bs = i + 1, be = cl;
                    QObject::connect(btn, &QPushButton::clicked, [self, bs, be]() { self->callBlock(bs, be); });
                    pl->addWidget(btn);
                    lastWidget_ = btn;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("if ") && line.endsWith('{')) {
                QString cond = line.mid(3, line.size() - 4).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for if."); return false; }

                bool matched = false;
                if (evalCondition(cond)) {
                    matched = true;
                    if (!execRange(i + 1, cl)) return false;
                }

                int cur = cl;
                while (cur + 1 < end) {
                    const QString& nl = lines_[cur + 1];
                    if (nl.startsWith("otherwise if ") && nl.endsWith('{')) {
                        int bc = findMatchingBrace(cur + 1);
                        if (bc < 0) { emitPrint("[TLang] Missing '}' for otherwise if."); return false; }
                        if (!matched && evalCondition(nl.mid(13, nl.size() - 14).trimmed())) {
                            matched = true;
                            if (!execRange(cur + 2, bc)) return false;
                        }
                        cur = bc;
                    } else if (nl == "otherwise {") {
                        int bc = findMatchingBrace(cur + 1);
                        if (bc < 0) { emitPrint("[TLang] Missing '}' for otherwise."); return false; }
                        if (!matched && !execRange(cur + 2, bc)) return false;
                        cur = bc;
                        break;
                    } else break;
                }
                i = cur;
                continue;
            }

            if (line.startsWith("repeat ") && line.endsWith('{')) {
                QString hdr = line.mid(7, line.size() - 8).trimmed();
                hdr.remove("times");
                int times = evalExpr(hdr.trimmed()).toInt();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for repeat."); return false; }
                for (int r = 0; r < times; ++r) {
                    vars_["_i"] = QString::number(r);
                    if (!execRange(i + 1, cl)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("while ") && line.endsWith('{')) {
                QString cond = line.mid(6, line.size() - 7).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for while."); return false; }
                while (evalCondition(cond)) {
                    if (++stepCount_ > kMaxSteps) { emitPrint("[TLang] Step limit reached."); return false; }
                    if (!execRange(i + 1, cl)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("foreach ") && line.contains(" in ") && line.endsWith('{')) {
                QString hdr = line.mid(8, line.size() - 9).trimmed();
                int inIdx = hdr.indexOf(" in ");
                QString iv = hdr.left(inIdx).trimmed();
                QString ln = hdr.mid(inIdx + 4).trimmed();
                int cl = findMatchingBrace(i);
                if (cl < 0) { emitPrint("[TLang] Missing '}' for foreach."); return false; }
                QStringList snap = lists_.count(ln) ? lists_[ln] : QStringList{};
                for (int idx = 0; idx < snap.size(); ++idx) {
                    vars_["_i"] = QString::number(idx);
                    setVar(iv, snap[idx]);
                    if (!execRange(i + 1, cl)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = cl;
                continue;
            }

            if (line.startsWith("style ")) { applyQuickStyle(line.mid(6)); continue; }
            if (line.startsWith("gap ") && currentLayout()) { currentLayout()->setSpacing(evalExpr(line.mid(4)).toInt()); continue; }
            if (line.startsWith("margin ") && currentLayout()) {
                int m = evalExpr(line.mid(7)).toInt();
                currentLayout()->setContentsMargins(m, m, m, m);
                continue;
            }
            if (line.startsWith("say ")) { emitPrint(evalExpr(line.mid(4))); continue; }

            if (line.startsWith("set ") && line.contains(" to ")) {
                QString b = line.mid(4);
                int ti = b.indexOf(" to ");
                setVar(b.left(ti).trimmed(), evalExpr(b.mid(ti + 4)));
                continue;
            }
            if (line.startsWith("add ") && line.contains(" to ")) {
                QString b = line.mid(4);
                int idx = b.indexOf(" to ");
                QString n = b.mid(idx + 4).trimmed();
                setVar(n, QString::number(vars_[n].toDouble() + evalExpr(b.left(idx)).toDouble()));
                continue;
            }
            if (line.startsWith("take ") && line.contains(" from ")) {
                QString b = line.mid(5);
                int idx = b.indexOf(" from ");
                QString n = b.mid(idx + 6).trimmed();
                setVar(n, QString::number(vars_[n].toDouble() - evalExpr(b.left(idx)).toDouble()));
                continue;
            }
            if (line.startsWith("multiply ") && line.contains(" by ")) {
                QString b = line.mid(9);
                int idx = b.indexOf(" by ");
                QString n = b.left(idx).trimmed();
                setVar(n, QString::number(vars_[n].toDouble() * evalExpr(b.mid(idx + 4)).toDouble()));
                continue;
            }
            if (line.startsWith("divide ") && line.contains(" by ")) {
                QString b = line.mid(7);
                int idx = b.indexOf(" by ");
                QString n = b.left(idx).trimmed();
                double d = evalExpr(b.mid(idx + 4)).toDouble();
                if (d != 0.0) setVar(n, QString::number(vars_[n].toDouble() / d));
                continue;
            }

            if (line.startsWith("dont do ")) { disabledFuncs_.insert(line.mid(8).trimmed()); continue; }
            if (line.startsWith("allow ")) { disabledFuncs_.erase(line.mid(6).trimmed()); continue; }
            if (line.startsWith("do ")) {
                QString rest = line.mid(3).trimmed();
                int lp = rest.indexOf('(');
                QString n = (lp > 0 && rest.endsWith(')')) ? rest.left(lp).trimmed() : rest;
                QStringList cargs;
                if (lp > 0 && rest.endsWith(')')) {
                    for (const QString& a : splitArgs(rest.mid(lp + 1, rest.size() - lp - 2))) cargs.append(evalExpr(a));
                }
                if (!disabledFuncs_.count(n)) {
                    auto it = funcs_.find(n);
                    if (it == funcs_.end()) { emitPrint("[TLang] Unknown action: " + n); return false; }
                    invokeFunc(it->second, cargs);
                }
                continue;
            }

            if (line.startsWith("save ") && line.contains(" to ")) {
                QString b = line.mid(5);
                int idx = b.lastIndexOf(" to ");
                QString p = safePath(b.mid(idx + 4));
                if (p.isEmpty()) { emitPrint("[TLang] Blocked path."); continue; }
                QDir().mkpath(QFileInfo(p).absolutePath());
                QFile f(p);
                if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) f.write(evalExpr(b.left(idx)).toUtf8());
                continue;
            }
            if (line.startsWith("append ") && line.contains(" to ")) {
                QString b = line.mid(7);
                int idx = b.lastIndexOf(" to ");
                QString p = safePath(b.mid(idx + 4));
                if (p.isEmpty()) { emitPrint("[TLang] Blocked path."); continue; }
                QDir().mkpath(QFileInfo(p).absolutePath());
                QFile f(p);
                if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append)) f.write(evalExpr(b.left(idx)).toUtf8());
                continue;
            }
            if (line.startsWith("read ") && line.contains(" into ")) {
                QString b = line.mid(5);
                int idx = b.lastIndexOf(" into ");
                QString p = safePath(b.left(idx));
                QFile f(p);
                if (!p.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    setVar(b.mid(idx + 6).trimmed(), QString::fromUtf8(f.read(262144)));
                }
                continue;
            }
            if (line.startsWith("mkdir ")) {
                QString p = safePath(line.mid(6));
                if (!p.isEmpty()) QDir().mkpath(p);
                continue;
            }
            if (line.startsWith("delete ")) {
                QString p = safePath(line.mid(7));
                if (!p.isEmpty() && p != sandboxRoot_) QFile::remove(p);
                continue;
            }

            if (line.startsWith("exec ") && line.contains(" into ")) {
                QString b = line.mid(5);
                int idx = b.lastIndexOf(" into ");
                QString cmd = evalExpr(b.left(idx));
                QString ov = b.mid(idx + 6).trimmed();

                QProcess p;
                p.setProcessChannelMode(QProcess::MergedChannels);
                p.setWorkingDirectory(sandboxRoot_);
                QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
                env.insert("HOME", sandboxRoot_);
                p.setProcessEnvironment(env);
                p.start(resolveShellBinary(), {"-c", cmd});
                if (p.waitForFinished(5000)) {
                    QByteArray raw = p.readAllStandardOutput();
                    if (raw.size() > 65536) raw.truncate(65536);
                    QString out = QString::fromUtf8(raw).trimmed();
                    out.replace(sandboxRoot_, "/tos_space");
                    setVar(ov, out);
                } else {
                    p.kill();
                    setVar(ov, "");
                }
                continue;
            }

            if (line.startsWith("set volume ")) {
                if (hooks_.onSetVolume) hooks_.onSetVolume(qBound(0, evalExpr(line.mid(11)).toInt(), 100));
                continue;
            }
            if (line.startsWith("set brightness ")) {
                if (hooks_.onSetBrightness) hooks_.onSetBrightness(qBound(20, evalExpr(line.mid(15)).toInt(), 100));
                continue;
            }
            if (line.startsWith("launch ")) {
                if (hooks_.onLaunchApp) hooks_.onLaunchApp(line.mid(7).trimmed());
                continue;
            }

            if (line.startsWith("open window ")) {
                QString rest = line.mid(12).trimmed();
                QString title = "T OS Script";
                int w = 340, h = 220;

                if (rest.startsWith('"')) {
                    int eq = rest.indexOf('"', 1);
                    if (eq > 0) {
                        title = rest.mid(1, eq - 1);
                        QStringList dims = rest.mid(eq + 1).split(' ', Qt::SkipEmptyParts);
                        if (dims.size() >= 1) w = dims[0].toInt();
                        if (dims.size() >= 2) h = dims[1].toInt();
                    }
                } else {
                    QStringList parts = rest.split(' ', Qt::SkipEmptyParts);
                    if (parts.size() >= 3) h = parts.takeLast().toInt();
                    if (parts.size() >= 2) w = parts.takeLast().toInt();
                    if (!parts.isEmpty()) title = parts.join(' ');
                }
                title = sanitizeSingleLine(title, 64);
                w = qBound(200, w, 1600);
                h = qBound(120, h, 1000);

                stopAllTimers();
                baseCss_.clear();
                quickStyleMap_.clear();
                layoutStack_.clear();
                activeStack_ = nullptr;
                pageIndices_.clear();
                navButtons_.clear();
                boxes_.clear();
                progressBars_.clear();
                namedWidgets_.clear();
                lastWidget_ = nullptr;

                if (hooks_.onOpenWindow) {
                    activeLayout_ = hooks_.onOpenWindow(title, w, h);
                    activeWindow_ = activeLayout_ ? activeLayout_->parentWidget() : nullptr;
                } else {
                    auto* win = new QWidget();
                    win->setWindowTitle(title);
                    win->resize(w, h);
                    activeLayout_ = new QVBoxLayout(win);
                    activeWindow_ = win;
                    win->show();
                }

                if (activeWindow_) {
                    activeWindow_->setObjectName("tos_root");
                    activeWindow_->setAttribute(Qt::WA_StyledBackground, true);
                }
                if (activeLayout_) layoutStack_.push_back(activeLayout_);
                continue;
            }

            if (line == "close window") {
                stopAllTimers();
                if (hooks_.onCloseWindow) hooks_.onCloseWindow();
                else if (activeWindow_) {
                    if (auto* p = activeWindow_->parentWidget(); p && p != activeWindow_->window()) p->close();
                    else activeWindow_->close();
                }
                activeWindow_ = nullptr;
                activeLayout_ = nullptr;
                activeStack_ = nullptr;
                layoutStack_.clear();
                lastWidget_ = nullptr;
                continue;
            }

            if (line.startsWith("add text ") && currentLayout()) {
                QString rest = line.mid(9).trimmed();
                static QRegularExpression namedRe("^([A-Za-z_][A-Za-z0-9_]*)\\s+\"(.*)\"$");
                auto m = namedRe.match(rest);
                if (m.hasMatch()) {
                    QString vn = m.captured(1);
                    QString init = interpolate(m.captured(2));
                    auto* lbl = new QLabel(init);
                    lbl->setTextFormat(Qt::PlainText);
                    lbl->setWordWrap(true);
                    labels_[vn] = lbl;
                    vars_[vn] = init;
                    registerWidget(vn, lbl);
                    currentLayout()->addWidget(lbl);
                } else {
                    auto* lbl = new QLabel(evalExpr(rest));
                    lbl->setTextFormat(Qt::PlainText);
                    lbl->setWordWrap(true);
                    currentLayout()->addWidget(lbl);
                    lastWidget_ = lbl;
                }
                continue;
            }
            if (line.startsWith("add input ") && currentLayout()) {
                QString rest = line.mid(10).trimmed();
                QString vn = rest.section(' ', 0, 0);
                QString ph = rest.contains('"') ? stripQuotes(rest.mid(vn.size()).trimmed()) : vn;
                auto* ed = new QLineEdit();
                ed->setPlaceholderText(ph);
                inputs_[vn] = ed;
                registerWidget(vn, ed);
                currentLayout()->addWidget(ed);
                continue;
            }
            if (line.startsWith("add textarea ") && currentLayout()) {
                QString rest = line.mid(13).trimmed();
                QString vn = rest.section(' ', 0, 0);
                QString ph = rest.contains('"') ? stripQuotes(rest.mid(vn.size()).trimmed()) : "Write here...";
                auto* area = new QTextEdit();
                area->setPlaceholderText(ph);
                textareas_[vn] = area;
                registerWidget(vn, area);
                currentLayout()->addWidget(area, 1);
                continue;
            }
            if (line.startsWith("add button ") && line.contains("->") && currentLayout()) {
                QString b = line.mid(11);
                int arr = b.indexOf("->");
                QString lbl = stripQuotes(b.left(arr).trimmed());
                QString tgt = b.mid(arr + 2).trimmed();
                if (tgt.startsWith("do ")) tgt = tgt.mid(3).trimmed();

                auto* btn = new QPushButton(lbl);
                btn->setCursor(Qt::PointingHandCursor);
                auto self = shared_from_this();
                QObject::connect(btn, &QPushButton::clicked, [self, tgt]() { self->callAction(tgt); });
                currentLayout()->addWidget(btn);
                lastWidget_ = btn;
                continue;
            }

            static QRegularExpression assignRe("^([A-Za-z_][A-Za-z0-9_]*)\\s*=\\s*(.+)$");
            auto am = assignRe.match(line);
            if (am.hasMatch()) {
                setVar(am.captured(1), evalExpr(am.captured(2)));
                continue;
            }

            emitPrint("[TLang] Unknown: " + line);
        }
        return true;
    }
};
