#pragma once

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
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
        : hooks_(std::move(hooks)), sandboxRoot_(QDir::cleanPath(sandboxDir)) {}

    bool runFile(const QString& filePath) {
        QFile f(filePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            emitPrint("[TLang] Cannot open file: " + filePath);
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
        activeLayout_ = nullptr;
        activeWindow_ = nullptr;
        activeStack_ = nullptr;
        lastWidget_ = nullptr;
        widgetCounter_ = 0;
        stepCount_ = 0;
        flow_ = Flow::None;
        returnVal_.clear();

        QString startDir = baseDir.isEmpty() ? sandboxRoot_ : baseDir;
        std::set<QString> includedFiles;
        if (!entryFile.isEmpty()) includedFiles.insert(entryFile);

        lines_ = normalizeSource(rawSource, startDir, includedFiles);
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
    Flow flow_ = Flow::None;
    QString returnVal_;
    static constexpr int kMaxSteps = 80000;

    QBoxLayout* currentLayout() const {
        if (!layoutStack_.empty()) return layoutStack_.back();
        return activeLayout_;
    }

    void emitPrint(const QString& msg) const {
        if (hooks_.onPrint) hooks_.onPrint(msg);
    }

    void stopAllTimers() {
        for (QTimer* t : timers_) {
            if (t) {
                t->stop();
                t->deleteLater();
            }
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
        for (const auto& [varName, edit] : inputs_) {
            if (edit) vars_[varName] = edit->text();
        }
        for (const auto& [varName, area] : textareas_) {
            if (area) vars_[varName] = area->toPlainText();
        }
        for (const auto& [varName, sl] : sliders_) {
            if (sl) vars_[varName] = QString::number(sl->value());
        }
        for (const auto& [varName, cb] : checkboxes_) {
            if (cb) vars_[varName] = cb->isChecked() ? "yes" : "no";
        }
        for (const auto& [varName, dd] : dropdowns_) {
            if (dd) vars_[varName] = dd->currentText();
        }
    }

    void setVar(const QString& name, const QString& val) {
        vars_[name] = val;
        if (auto it = labels_.find(name); it != labels_.end() && it->second) {
            it->second->setText(val);
        }
        if (auto it = inputs_.find(name); it != inputs_.end() && it->second) {
            if (it->second->text() != val) it->second->setText(val);
        }
        if (auto it = textareas_.find(name); it != textareas_.end() && it->second) {
            if (it->second->toPlainText() != val) it->second->setPlainText(val);
        }
        if (auto it = sliders_.find(name); it != sliders_.end() && it->second) {
            bool ok = false;
            int iv = val.toInt(&ok);
            if (ok && it->second->value() != iv) {
                QSignalBlocker blocker(it->second);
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
                QSignalBlocker blocker(it->second);
                it->second->setChecked(chk);
            }
        }
        if (auto it = dropdowns_.find(name); it != dropdowns_.end() && it->second) {
            int idx = it->second->findText(val);
            if (idx >= 0 && it->second->currentIndex() != idx) {
                QSignalBlocker blocker(it->second);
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

                QString canonical = line.left(eq).trimmed();
                QString custom = line.mid(eq + 1).trimmed();
                if (canonical.isEmpty() || custom.isEmpty()) continue;

                if (canonical == "yes" || canonical == "true") customYes_ = custom;
                else if (canonical == "no" || canonical == "false") customNo_ = custom;
                else if (canonical == "nothing" || canonical == "null") customNothing_ = custom;
                else if (canonical == "is") customIs_ = custom;
                else if (canonical == "is not") customIsNot_ = custom;
                else if (canonical == "above") customAbove_ = custom;
                else if (canonical == "below") customBelow_ = custom;
                else if (custom != canonical) cmdAliases_.push_back({custom, canonical});
            }
        }

        std::sort(cmdAliases_.begin(), cmdAliases_.end(),
                  [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    }

    QString resolveModulePath(const QString& rel, const QString& baseDir) const {
        QString cleaned = stripQuotes(rel).trimmed();
        if (cleaned.isEmpty()) return {};

        QStringList candidates = {
            QDir::cleanPath(baseDir + "/" + cleaned),
            QDir::cleanPath(baseDir + "/" + cleaned + ".tos"),
            QDir::cleanPath(sandboxRoot_ + "/" + cleaned),
            QDir::cleanPath(sandboxRoot_ + "/" + cleaned + ".tos")
        };

        for (const QString& cand : candidates) {
            if (!cand.startsWith(sandboxRoot_)) continue;
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
                return QFileInfo(cand).canonicalFilePath();
            }
        }
        return {};
    }

    QStringList normalizeSource(const QString& raw, const QString& baseDir, std::set<QString>& includedFiles) const {
        QStringList out;
        int cssDepth = 0;

        for (QString line : raw.split('\n')) {
            if (cssDepth > 0) {
                QString trimmed = line.trimmed();
                if (trimmed.isEmpty()) continue;

                int opens = trimmed.count('{');
                int closes = trimmed.count('}');
                int nextDepth = cssDepth + opens - closes;

                if (trimmed == "}" && nextDepth <= 0) {
                    out.append("}");
                    cssDepth = 0;
                } else {
                    out.append(trimmed);
                    cssDepth = std::max(0, nextDepth);
                }
                continue;
            }

            // strip // comments only outside quotes
            bool inD = false, inS = false;
            for (int k = 0; k + 1 < line.size(); ++k) {
                QChar c = line[k];
                if (c == '\\') { ++k; continue; }
                if (c == '"' && !inS) inD = !inD;
                else if (c == '\'' && !inD) inS = !inS;
                else if (!inD && !inS && c == '/' && line[k + 1] == '/') {
                    line = line.left(k);
                    break;
                }
            }

            line = line.trimmed();
            if (line.isEmpty() || line.startsWith('#')) continue;

            if (line.startsWith('}') && line.size() > 1) {
                out.append("}");
                line = line.mid(1).trimmed();
            }

            QString normalized;
            if (line.endsWith('{') && line.size() > 1) {
                normalized = rewriteCommand(line.left(line.size() - 1).trimmed()) + " {";
            } else {
                normalized = rewriteCommand(line);
            }

            if (normalized.startsWith("use ")) {
                QString modArg = normalized.mid(4).trimmed();
                QString modPath = resolveModulePath(modArg, baseDir);
                if (modPath.isEmpty()) {
                    emitPrint("[TLang] Stack file not found in /tos_space: " + modArg);
                } else if (!includedFiles.count(modPath)) {
                    includedFiles.insert(modPath);
                    QFile mf(modPath);
                    if (mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        QString modRaw = QString::fromUtf8(mf.readAll());
                        QString modDir = QFileInfo(modPath).absolutePath();
                        out.append(normalizeSource(modRaw, modDir, includedFiles));
                    }
                }
                continue;
            }

            if (normalized == "css {" || normalized == "style {") {
                out.append("css {");
                cssDepth = 1;
            } else {
                out.append(normalized);
            }
        }
        return out;
    }

    QString rewriteCommand(const QString& stmt) const {
        for (const auto& [custom, canonical] : cmdAliases_) {
            if (stmt == custom) return canonical;
            if (stmt.startsWith(custom + " ")) {
                return canonical + stmt.mid(custom.size());
            }
            if (!custom.back().isLetterOrNumber() && stmt.startsWith(custom)) {
                return canonical + " " + stmt.mid(custom.size()).trimmed();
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
            if (c == '\\' && i + 1 < raw.size()) {
                cur += c;
                cur += raw[++i];
                continue;
            }
            if (c == '"' && !inS) inD = !inD;
            else if (c == '\'' && !inD) inS = !inS;
            else if (!inD && !inS) {
                if (c == '(') depth++;
                else if (c == ')') depth = std::max(0, depth - 1);
                else if (c == ',' && depth == 0) {
                    args.append(cur.trimmed());
                    cur.clear();
                    continue;
                }
            }
            cur += c;
        }
        if (!cur.trimmed().isEmpty()) args.append(cur.trimmed());
        return args;
    }

    // replace $var right-to-left so $a never messes up $abc
    QString interpolate(const QString& text) const {
        QString res = text;
        static QRegularExpression re("\\$([A-Za-z_][A-Za-z0-9_]*)");
        QVector<QPair<int, QPair<int, QString>>> reps;
        auto it = re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            QString name = m.captured(1);
            auto v = vars_.find(name);
            if (v != vars_.end()) {
                reps.push_back({static_cast<int>(m.capturedStart()),
                                {static_cast<int>(m.capturedLength()), v->second}});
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
        // scan right-to-left for left-associative evaluation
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
            const QString& pname = fn.params[p];
            bool had = vars_.count(pname) > 0;
            saved[pname] = {had, had ? vars_[pname] : QString()};
            vars_[pname] = (p < args.size()) ? args[p] : QString();
        }

        Flow prevFlow = flow_;
        QString prevRet = returnVal_;
        flow_ = Flow::None;
        returnVal_.clear();

        execRange(fn.start, fn.end);
        QString out = returnVal_;

        flow_ = prevFlow;
        returnVal_ = prevRet;

        for (const auto& [pname, st] : saved) {
            if (st.first) vars_[pname] = st.second;
            else vars_.erase(pname);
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
            QString fname = (lp > 0 && rest.endsWith(')')) ? rest.left(lp).trimmed() : rest;
            QStringList evalArgs;
            if (lp > 0 && rest.endsWith(')')) {
                for (const QString& a : splitArgs(rest.mid(lp + 1, rest.size() - lp - 2))) {
                    evalArgs.append(evalExpr(a));
                }
            }
            if (funcs_.count(fname) && !disabledFuncs_.count(fname)) {
                return invokeFunc(funcs_[fname], evalArgs);
            }
            return {};
        }

        // unwrap outer parens if they match the whole expression
        if (e.size() >= 2 && e.front() == '(' && e.back() == ')') {
            int depth = 0;
            bool inD = false, inS = false, wrapsAll = true;
            for (int i = 0; i < e.size() - 1; ++i) {
                QChar c = e[i];
                if (c == '"' && !inS) inD = !inD;
                else if (c == '\'' && !inD) inS = !inS;
                else if (!inD && !inS) {
                    if (c == '(') depth++;
                    else if (c == ')') depth--;
                    if (depth == 0) { wrapsAll = false; break; }
                }
            }
            if (wrapsAll) return evalExpr(e.mid(1, e.size() - 2));
        }

        // binary operators: low precedence first (+, -), then (*, /, %)
        QString op;
        int idx = findTopLevelOp(e, {" + ", " - "}, op);
        if (idx < 0) idx = findTopLevelOp(e, {" * ", " / ", " % "}, op);
        if (idx > 0) {
            QString lhsStr = evalExpr(e.left(idx));
            QString rhsStr = evalExpr(e.mid(idx + op.size()));
            bool ok1 = false, ok2 = false;
            double a = lhsStr.toDouble(&ok1);
            double b = rhsStr.toDouble(&ok2);
            if (ok1 && ok2) {
                if (op == " + ") return QString::number(a + b);
                if (op == " - ") return QString::number(a - b);
                if (op == " * ") return QString::number(a * b);
                if (op == " / ") return (b == 0.0) ? "0" : QString::number(a / b);
                if (op == " % ") return (b == 0.0) ? "0" : QString::number(std::fmod(a, b));
            } else if (op == " + ") {
                return lhsStr + rhsStr;
            }
        }

        // built-in function calls: name(arg1, arg2, ...)
        static QRegularExpression fnRe("^([A-Za-z_][A-Za-z0-9_]*)\\((.*)\\)$");
        auto fm = fnRe.match(e);
        if (fm.hasMatch()) {
            QString fn = fm.captured(1).toLower();
            QStringList rawArgs = splitArgs(fm.captured(2));
            QStringList a;
            for (const QString& ra : rawArgs) a.append(evalExpr(ra));

            if (fn == "rgb" && a.size() >= 3) {
                return QColor(qBound(0, a[0].toInt(), 255),
                              qBound(0, a[1].toInt(), 255),
                              qBound(0, a[2].toInt(), 255)).name(QColor::HexRgb).toUpper();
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
                QString raw0 = rawArgs[0].trimmed();
                if (lists_.count(raw0)) return QString::number(lists_[raw0].size());
                return QString::number(a[0].size());
            }
            if (fn == "upper" && a.size() >= 1) return a[0].toUpper();
            if (fn == "lower" && a.size() >= 1) return a[0].toLower();
            if (fn == "trim" && a.size() >= 1) return a[0].trimmed();
            if (fn == "contains" && a.size() >= 2) return a[0].contains(a[1]) ? "yes" : "no";
            if (fn == "replace" && a.size() >= 3) {
                QString s = a[0];
                return s.replace(a[1], a[2]);
            }
            if (fn == "substr" && a.size() >= 2) {
                int pos = std::max(0, a[1].toInt());
                int n = (a.size() >= 3) ? a[2].toInt() : -1;
                return a[0].mid(pos, n);
            }
            if (fn == "time") return QDateTime::currentDateTime().toString(a.isEmpty() ? "HH:mm:ss" : a[0]);
            if (fn == "date") return QDateTime::currentDateTime().toString(a.isEmpty() ? "yyyy-MM-dd" : a[0]);
            if (fn == "clipboard") {
                return QApplication::clipboard() ? QApplication::clipboard()->text() : QString();
            }
            if (fn == "exists" && a.size() >= 1) {
                QString p = safePath(a[0]);
                return (!p.isEmpty() && QFileInfo::exists(p)) ? "yes" : "no";
            }
            if (fn == "listdir") {
                QString p = a.isEmpty() ? sandboxRoot_ : safePath(a[0]);
                if (p.isEmpty()) return {};
                QDir d(p);
                return d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name).join(", ");
            }
            // allow calling user-defined TLang functions directly in expressions: foo(1, 2)
            QString origName = fm.captured(1);
            if (funcs_.count(origName) && !disabledFuncs_.count(origName)) {
                return invokeFunc(funcs_[origName], a);
            }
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
            depth += lines_[i].count('{');
            depth -= lines_[i].count('}');
            if (depth <= 0) return i;
        }
        return -1;
    }

    bool evalCondition(const QString& cond) {
        QString c = cond.trimmed();

        QString logicOp;
        int lidx = findTopLevelOp(c, {" or "}, logicOp);
        if (lidx > 0) return evalCondition(c.left(lidx)) || evalCondition(c.mid(lidx + 4));
        lidx = findTopLevelOp(c, {" and "}, logicOp);
        if (lidx > 0) return evalCondition(c.left(lidx)) && evalCondition(c.mid(lidx + 5));

        if (c.startsWith("not ")) return !evalCondition(c.mid(4).trimmed());

        auto splitOp = [&](const QStringList& ops, QString& lhs, QString& rhs) -> bool {
            for (const QString& op : ops) {
                QString sep = " " + op + " ";
                if (c.contains(sep)) {
                    int idx = c.indexOf(sep);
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
        return full;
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

    void refreshStyleSheet() {
        if (!activeWindow_) return;
        QString combined = baseCss_;
        for (const auto& [selector, block] : quickStyleMap_) {
            combined += "\n" + selector + " { " + block + "}";
        }
        activeWindow_->setStyleSheet(combined);
    }

    void appendStyleSheet(const QString& qss) {
        if (!activeWindow_ || qss.trimmed().isEmpty()) return;
        baseCss_ += "\n" + qss;
        refreshStyleSheet();
    }

    void applyBuiltInTheme(const QString& name) {
        QString t = name.trimmed().toLower();
        QString bg = "#0b0b0e", side = "#101014", card = "#131319", border = "#22222c";
        QString btnBg = "#1a1a22", btnHover = "#22222d", text = "#f4f4f5", muted = "#a1a1aa", accent = "#e4e4e7";

        if (t == "oled" || t == "black") {
            bg = "#000000"; side = "#050507"; card = "#0a0a0d"; border = "#1f1f26";
            btnBg = "#111116"; btnHover = "#1a1a22"; accent = "#ffffff";
        } else if (t == "midnight" || t == "slate") {
            bg = "#090d16"; side = "#0d1321"; card = "#111827"; border = "#1f2937";
            btnBg = "#1e293b"; btnHover = "#273549"; accent = "#94a3b8";
        } else if (t == "terminal" || t == "hacker") {
            bg = "#050806"; side = "#080d0a"; card = "#0c140f"; border = "#1a3022";
            btnBg = "#101f16"; btnHover = "#182e21"; text = "#d1fae5"; muted = "#6ee7b7"; accent = "#4ade80";
        }

        QString qss = QString(R"(
            QWidget#tos_root { background-color: %1; color: %7; font-family: "Inter", "Segoe UI", sans-serif; font-size: 13px; }
            QFrame#tos_sidebar { background-color: %2; border-right: 1px solid %4; }
            QFrame[tosCard="true"] { background-color: %3; border: 1px solid %4; border-radius: 10px; }
            QFrame#tos_divider { background-color: %4; margin: 4px 0px; }
            QPushButton { background-color: %5; color: %7; border: 1px solid %4; border-radius: 7px; padding: 8px 12px; font-weight: 600; }
            QPushButton:hover { background-color: %6; border-color: #52525b; }
            QPushButton:pressed { background-color: %2; border-color: %9; }
            QPushButton[tosNav="true"] { background-color: transparent; color: %8; border: 1px solid transparent; border-radius: 7px; padding: 9px 12px; text-align: left; font-weight: 500; }
            QPushButton[tosNav="true"]:hover { background-color: %5; color: %7; }
            QPushButton[tosNav="true"]:checked { background-color: %6; color: %7; border: 1px solid #3f3f4e; font-weight: 600; }
            QLineEdit, QTextEdit, QComboBox { background-color: %2; color: %7; border: 1px solid %4; border-radius: 7px; padding: 7px 10px; }
            QLineEdit:focus, QTextEdit:focus, QComboBox:focus { border: 1px solid %9; }
            QCheckBox { color: %7; spacing: 8px; }
            QProgressBar { background-color: %2; border: 1px solid %4; border-radius: 6px; text-align: center; color: %7; }
            QProgressBar::chunk { background-color: %9; border-radius: 5px; }
            QSlider::groove:horizontal { height: 6px; background: %4; border-radius: 3px; }
            QSlider::sub-page:horizontal { background: %9; border-radius: 3px; }
            QSlider::handle:horizontal { background: %7; border: 1px solid #52525b; width: 14px; height: 14px; margin: -4px 0; border-radius: 7px; }
        )").arg(bg, side, card, border, btnBg, btnHover, text, muted, accent);

        appendStyleSheet(qss);
    }

    void applyQuickStyle(const QString& args) {
        if (!activeWindow_) return;

        QStringList tokens;
        static QRegularExpression tokRe("\"([^\"]*)\"|'([^']*)'|(\\S+)");
        auto it = tokRe.globalMatch(interpolate(args));
        while (it.hasNext()) {
            auto m = it.next();
            if (!m.captured(1).isNull()) tokens.append(m.captured(1));
            else if (!m.captured(2).isNull()) tokens.append(m.captured(2));
            else tokens.append(m.captured(3));
        }
        if (tokens.size() < 2) return;

        QString target = tokens[0];
        QString selector;
        QWidget* directWidget = nullptr;

        if (target == "window") {
            if (activeWindow_->objectName().isEmpty()) activeWindow_->setObjectName("tos_root");
            selector = "QWidget#" + activeWindow_->objectName();
        } else if (target == "sidebar") {
            selector = "QFrame#tos_sidebar";
        } else if (target == "cards" || target == "card") {
            selector = "QFrame[tosCard=\"true\"]";
        } else if (target == "nav") {
            selector = "QPushButton[tosNav=\"true\"]";
        } else if (target == "button" || target == "buttons") {
            selector = "QPushButton";
        } else if (target == "input" || target == "inputs") {
            selector = "QLineEdit, QTextEdit, QComboBox";
        } else if (target == "text" || target == "texts" || target == "label" || target == "labels") {
            selector = "QLabel";
        } else if (target == "last") {
            if (!lastWidget_) return;
            if (lastWidget_->objectName().isEmpty()) {
                lastWidget_->setObjectName("tos_w_" + QString::number(++widgetCounter_));
            }
            selector = "#" + lastWidget_->objectName();
            directWidget = lastWidget_;
        } else {
            selector = "#" + target;
            if (namedWidgets_.count(target)) directWidget = namedWidgets_[target];
            else if (labels_.count(target)) directWidget = labels_[target];
            else if (inputs_.count(target)) directWidget = inputs_[target];
            else if (textareas_.count(target)) directWidget = textareas_[target];
            else if (boxes_.count(target)) directWidget = boxes_[target];
        }

        QString rules;
        QString hoverRules;
        Qt::Alignment align = Qt::AlignLeft;
        bool hasAlign = false;

        for (int i = 1; i < tokens.size(); ++i) {
            QString key = tokens[i].toLower();
            auto nextVal = [&]() -> QString {
                return (i + 1 < tokens.size()) ? tokens[++i] : QString();
            };

            if (key == "bg" || key == "background") rules += "background-color: " + nextVal() + "; ";
            else if (key == "color") rules += "color: " + nextVal() + "; ";
            else if (key == "size") rules += "font-size: " + withPx(nextVal()) + "; ";
            else if (key == "font") rules += "font-family: \"" + nextVal() + "\"; ";
            else if (key == "radius") rules += "border-radius: " + withPx(nextVal()) + "; ";
            else if (key == "padding") rules += "padding: " + withPx(nextVal()) + "; ";
            else if (key == "margin") rules += "margin: " + withPx(nextVal()) + "; ";
            else if (key == "border") {
                QString v = nextVal();
                if (v == "none" || v == "0") rules += "border: none; ";
                else rules += "border: 1px solid " + v + "; ";
            } else if (key == "width") {
                QString v = withPx(nextVal());
                rules += "min-width: " + v + "; max-width: " + v + "; ";
            } else if (key == "height") {
                QString v = withPx(nextVal());
                rules += "min-height: " + v + "; max-height: " + v + "; ";
            } else if (key == "bold") rules += "font-weight: bold; ";
            else if (key == "italic") rules += "font-style: italic; ";
            else if (key == "hover") hoverRules += "background-color: " + nextVal() + "; ";
            else if (key == "hover-border") hoverRules += "border-color: " + nextVal() + "; ";
            else if (key == "hover-color") hoverRules += "color: " + nextVal() + "; ";
            else if (key == "align") {
                QString v = nextVal().toLower();
                hasAlign = true;
                if (v == "center") align = Qt::AlignCenter;
                else if (v == "right") align = Qt::AlignRight | Qt::AlignVCenter;
                else align = Qt::AlignLeft | Qt::AlignVCenter;
            }
        }

        if (hasAlign && directWidget) {
            if (auto* lbl = qobject_cast<QLabel*>(directWidget)) lbl->setAlignment(align);
            else if (auto* ed = qobject_cast<QLineEdit*>(directWidget)) ed->setAlignment(align);
        }

        if (!rules.isEmpty()) quickStyleMap_[selector] = rules;
        if (!hoverRules.isEmpty()) quickStyleMap_[selector + ":hover"] = hoverRules;
        refreshStyleSheet();
    }

    bool execRange(int start, int end) {
        for (int i = start; i < end; ++i) {
            if (flow_ != Flow::None) return true;
            if (++stepCount_ > kMaxSteps) {
                emitPrint("[TLang] Stopped: step limit reached.");
                return false;
            }

            const QString& line = lines_[i];
            if (line == "}") continue;

            if (line == "break") { flow_ = Flow::Break; return true; }
            if (line == "continue") { flow_ = Flow::Continue; return true; }
            if (line == "return") { returnVal_.clear(); flow_ = Flow::Return; return true; }
            if (line.startsWith("return ")) {
                returnVal_ = evalExpr(line.mid(7));
                flow_ = Flow::Return;
                return true;
            }

            if (line.startsWith("theme ")) {
                applyBuiltInTheme(line.mid(6));
                continue;
            }

            if (line == "css {") {
                int closeIdx = findMatchingCssBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for css block."); return false; }
                QString rawCss;
                for (int c = i + 1; c < closeIdx; ++c) rawCss += lines_[c] + "\n";
                appendStyleSheet(interpolate(rawCss));
                i = closeIdx;
                continue;
            }

            if (line.startsWith("copy ")) {
                QString text = evalExpr(line.mid(5));
                if (auto* cb = QApplication::clipboard()) cb->setText(text);
                continue;
            }

            if (line.startsWith("pick color into ")) {
                QString varName = line.mid(16).trimmed();
                QColor initial = QColor(vars_.count(varName) ? vars_[varName] : "#18181b");
                if (!initial.isValid()) initial = QColor("#18181b");
                QColor chosen = QColorDialog::getColor(initial, activeWindow_, "Pick Color");
                if (chosen.isValid()) {
                    QString hex = chosen.name(QColor::HexRgb).toUpper();
                    setVar(varName, hex);
                    setVar(varName + "_r", QString::number(chosen.red()));
                    setVar(varName + "_g", QString::number(chosen.green()));
                    setVar(varName + "_b", QString::number(chosen.blue()));
                }
                continue;
            }

            if (line.startsWith("clear ")) {
                QString name = line.mid(6).trimmed();
                setVar(name, "");
                if (lists_.count(name)) lists_[name].clear();
                continue;
            }

            // dialogs: alert, confirm, prompt
            if (line.startsWith("alert ")) {
                QStringList parts = splitArgs(line.mid(6));
                if (parts.size() >= 2) {
                    QMessageBox::information(activeWindow_, evalExpr(parts[0]), evalExpr(parts[1]));
                } else {
                    QMessageBox::information(activeWindow_, "T OS", evalExpr(line.mid(6)));
                }
                continue;
            }
            if (line.startsWith("confirm ")) {
                QString rest = line.mid(8).trimmed();
                QString varName = rest.section(' ', 0, 0);
                QString question = evalExpr(rest.mid(varName.size()).trimmed());
                auto ans = QMessageBox::question(activeWindow_, "Confirm", question);
                setVar(varName, (ans == QMessageBox::Yes) ? "yes" : "no");
                continue;
            }
            if (line.startsWith("prompt ")) {
                QString rest = line.mid(7).trimmed();
                QString varName = rest.section(' ', 0, 0);
                QString label = evalExpr(rest.mid(varName.size()).trimmed());
                bool ok = false;
                QString def = vars_.count(varName) ? vars_[varName] : QString();
                QString val = QInputDialog::getText(activeWindow_, "Input", label, QLineEdit::Normal, def, &ok);
                if (ok) setVar(varName, val);
                continue;
            }

            // widget visibility & state controls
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
                activeWindow_->setWindowTitle(evalExpr(line.mid(6)));
                continue;
            }

            // timers: every <ms> { ... }, after <ms> { ... }, stop timers
            if (line == "stop timers") {
                stopAllTimers();
                continue;
            }
            if ((line.startsWith("every ") || line.startsWith("after ")) && line.endsWith('{')) {
                bool isRepeat = line.startsWith("every ");
                int ms = std::max(16, evalExpr(line.mid(6, line.size() - 7)).toInt());
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for timer block."); return false; }

                auto* timer = new QTimer(activeWindow_);
                timer->setSingleShot(!isRepeat);
                timer->setInterval(ms);
                auto self = shared_from_this();
                int blockStart = i + 1;
                int blockEnd = closeIdx;
                QObject::connect(timer, &QTimer::timeout, [self, blockStart, blockEnd]() {
                    self->callBlock(blockStart, blockEnd);
                });
                timers_.push_back(timer);
                timer->start();
                i = closeIdx;
                continue;
            }

            // lists
            if (line.startsWith("list ")) {
                QString rest = line.mid(5).trimmed();
                QString name = rest.section(' ', 0, 0);
                QString init = rest.mid(name.size()).trimmed();
                QStringList items;
                if (!init.isEmpty()) {
                    for (const QString& it : splitArgs(stripQuotes(init))) {
                        items.append(evalExpr(it));
                    }
                }
                lists_[name] = items;
                continue;
            }
            if (line.startsWith("push ") && line.contains(" to ")) {
                QString body = line.mid(5);
                int idx = body.lastIndexOf(" to ");
                QString val = evalExpr(body.left(idx));
                QString name = body.mid(idx + 4).trimmed();
                lists_[name].append(val);
                continue;
            }
            if (line.startsWith("pop ")) {
                QString body = line.mid(4).trimmed();
                QString name = body;
                QString outVar;
                if (body.contains(" into ")) {
                    int idx = body.indexOf(" into ");
                    name = body.left(idx).trimmed();
                    outVar = body.mid(idx + 6).trimmed();
                }
                QString val;
                if (lists_.count(name) && !lists_[name].isEmpty()) {
                    val = lists_[name].takeLast();
                }
                if (!outVar.isEmpty()) setVar(outVar, val);
                continue;
            }
            if (line.startsWith("get ") && line.contains(" into ")) {
                QString body = line.mid(4);
                int idx = body.lastIndexOf(" into ");
                QStringList lhs = body.left(idx).trimmed().split(' ', Qt::SkipEmptyParts);
                QString outVar = body.mid(idx + 6).trimmed();
                if (lhs.size() >= 2) {
                    QString name = lhs[0];
                    int pos = evalExpr(lhs[1]).toInt();
                    QString val = (lists_.count(name) && pos >= 0 && pos < lists_[name].size())
                                  ? lists_[name][pos] : QString();
                    setVar(outVar, val);
                }
                continue;
            }
            if (line.startsWith("setitem ") && line.contains(" to ")) {
                QString body = line.mid(8);
                int idx = body.indexOf(" to ");
                QStringList lhs = body.left(idx).trimmed().split(' ', Qt::SkipEmptyParts);
                QString val = evalExpr(body.mid(idx + 4));
                if (lhs.size() >= 2) {
                    QString name = lhs[0];
                    int pos = evalExpr(lhs[1]).toInt();
                    if (lists_.count(name) && pos >= 0 && pos < lists_[name].size()) {
                        lists_[name][pos] = val;
                    }
                }
                continue;
            }
            if (line.startsWith("listlen ") && line.contains(" into ")) {
                QString body = line.mid(8);
                int idx = body.indexOf(" into ");
                QString name = body.left(idx).trimmed();
                QString outVar = body.mid(idx + 6).trimmed();
                setVar(outVar, QString::number(lists_.count(name) ? lists_[name].size() : 0));
                continue;
            }
            if (line.startsWith("join ") && line.contains(" into ")) {
                QString body = line.mid(5);
                int idx = body.lastIndexOf(" into ");
                QString lhs = body.left(idx).trimmed();
                QString outVar = body.mid(idx + 6).trimmed();
                QString name = lhs.section(' ', 0, 0);
                QString sep = stripQuotes(lhs.mid(name.size()).trimmed());
                setVar(outVar, lists_.count(name) ? lists_[name].join(sep) : QString());
                continue;
            }
            if (line.startsWith("split ") && line.contains(" into ")) {
                QString body = line.mid(6);
                int idx = body.lastIndexOf(" into ");
                QStringList args = splitArgs(body.left(idx).trimmed());
                QString listName = body.mid(idx + 6).trimmed();
                if (args.size() >= 2) {
                    lists_[listName] = evalExpr(args[0]).split(evalExpr(args[1]), Qt::SkipEmptyParts);
                }
                continue;
            }

            // scroll container
            if (line == "scroll {") {
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for scroll block."); return false; }
                if (auto* parentLayout = currentLayout()) {
                    auto* sc = new QScrollArea();
                    sc->setWidgetResizable(true);
                    sc->setFrameShape(QFrame::NoFrame);
                    sc->setStyleSheet("QScrollArea { background: transparent; border: none; }");
                    auto* inner = new QWidget(sc);
                    inner->setStyleSheet("background: transparent;");
                    auto* ilay = new QVBoxLayout(inner);
                    ilay->setContentsMargins(0, 0, 4, 0);
                    ilay->setSpacing(parentLayout->spacing());
                    sc->setWidget(inner);
                    parentLayout->addWidget(sc, 1);
                    lastWidget_ = sc;

                    layoutStack_.push_back(ilay);
                    bool ok = execRange(i + 1, closeIdx);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if (line == "row {") {
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for row block."); return false; }
                if (auto* parentLayout = currentLayout()) {
                    auto* rowLayout = new QHBoxLayout();
                    rowLayout->setSpacing(parentLayout->spacing());
                    rowLayout->setContentsMargins(0, 0, 0, 0);
                    parentLayout->addLayout(rowLayout);
                    layoutStack_.push_back(rowLayout);
                    bool ok = execRange(i + 1, closeIdx);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if ((line == "col {" || line.startsWith("col ") ||
                 line == "sidebar {" || line.startsWith("sidebar ")) && line.endsWith('{')) {
                bool isSidebar = line.startsWith("sidebar");
                QString arg = line.mid(isSidebar ? 7 : 3, line.size() - (isSidebar ? 8 : 4)).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for col/sidebar block."); return false; }

                if (auto* parentLayout = currentLayout()) {
                    auto* frame = new QFrame();
                    frame->setFrameShape(QFrame::NoFrame);
                    frame->setAttribute(Qt::WA_StyledBackground, true);
                    if (isSidebar) frame->setObjectName("tos_sidebar");
                    if (!arg.isEmpty()) {
                        bool okW = false;
                        int w = arg.toInt(&okW);
                        if (okW && w > 0) frame->setFixedWidth(w);
                        else if (!isSidebar) registerWidget(arg, frame);
                    }
                    auto* vlay = new QVBoxLayout(frame);
                    vlay->setContentsMargins(isSidebar ? 10 : 0, isSidebar ? 12 : 0,
                                             isSidebar ? 10 : 0, isSidebar ? 12 : 0);
                    vlay->setSpacing(6);
                    parentLayout->addWidget(frame);
                    lastWidget_ = frame;

                    layoutStack_.push_back(vlay);
                    bool ok = execRange(i + 1, closeIdx);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if ((line == "card {" || line.startsWith("card ")) && line.endsWith('{')) {
                QString name = line.mid(4, line.size() - 5).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for card block."); return false; }

                if (auto* parentLayout = currentLayout()) {
                    auto* card = new QFrame();
                    card->setFrameShape(QFrame::NoFrame);
                    card->setAttribute(Qt::WA_StyledBackground, true);
                    card->setProperty("tosCard", true);
                    if (!name.isEmpty()) {
                        boxes_[name] = card;
                        registerWidget(name, card);
                    } else {
                        lastWidget_ = card;
                    }
                    auto* clay = new QVBoxLayout(card);
                    clay->setContentsMargins(14, 12, 14, 12);
                    clay->setSpacing(8);
                    parentLayout->addWidget(card);

                    layoutStack_.push_back(clay);
                    bool ok = execRange(i + 1, closeIdx);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if (line == "pages {") {
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for pages block."); return false; }
                if (auto* parentLayout = currentLayout()) {
                    auto* stack = new QStackedWidget();
                    stack->setObjectName("tos_pages");
                    stack->setAttribute(Qt::WA_StyledBackground, true);
                    parentLayout->addWidget(stack, 1);
                    activeStack_ = stack;
                    lastWidget_ = stack;

                    bool ok = execRange(i + 1, closeIdx);
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("page ") && line.endsWith('{')) {
                QString pageId = line.mid(5, line.size() - 6).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for page: " + pageId); return false; }
                if (activeStack_) {
                    auto* pageWidget = new QWidget();
                    pageWidget->setObjectName("page_" + pageId);
                    pageWidget->setAttribute(Qt::WA_StyledBackground, true);
                    auto* play = new QVBoxLayout(pageWidget);
                    play->setContentsMargins(16, 14, 16, 14);
                    play->setSpacing(10);

                    int idx = activeStack_->addWidget(pageWidget);
                    pageIndices_[pageId] = idx;
                    if (idx == 0 && navButtons_.count(pageId) && navButtons_[pageId]) {
                        navButtons_[pageId]->setChecked(true);
                    }

                    layoutStack_.push_back(play);
                    bool ok = execRange(i + 1, closeIdx);
                    layoutStack_.pop_back();
                    if (!ok) return false;
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("nav ") && line.contains("->") && currentLayout()) {
                QString body = line.mid(4);
                int arrow = body.indexOf("->");
                QString label = stripQuotes(body.left(arrow).trimmed());
                QString pageId = body.mid(arrow + 2).trimmed();

                auto* btn = new QPushButton(label);
                btn->setCursor(Qt::PointingHandCursor);
                btn->setCheckable(true);
                btn->setProperty("tosNav", true);
                if (navButtons_.empty()) btn->setChecked(true);
                navButtons_[pageId] = btn;

                auto self = shared_from_this();
                QObject::connect(btn, &QPushButton::clicked, [self, pageId]() {
                    self->switchPage(pageId);
                });
                currentLayout()->addWidget(btn);
                lastWidget_ = btn;
                continue;
            }

            if (line.startsWith("goto ")) {
                switchPage(line.mid(5).trimmed());
                continue;
            }

            if (line == "spacer" && currentLayout()) {
                currentLayout()->addStretch(1);
                continue;
            }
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
                    QString name = parts[0];
                    auto* box = new QFrame();
                    box->setFrameShape(QFrame::NoFrame);
                    box->setAttribute(Qt::WA_StyledBackground, true);
                    int h = (parts.size() >= 2) ? parts[1].toInt() : 64;
                    box->setMinimumHeight(h);
                    boxes_[name] = box;
                    registerWidget(name, box);
                    currentLayout()->addWidget(box);
                }
                continue;
            }

            if (line.startsWith("add progress ") && currentLayout()) {
                QStringList parts = line.mid(13).split(' ', Qt::SkipEmptyParts);
                if (!parts.isEmpty()) {
                    QString name = parts[0];
                    int maxV = (parts.size() >= 2) ? evalExpr(parts[1]).toInt() : 100;
                    int initV = (parts.size() >= 3) ? evalExpr(parts[2]).toInt() : 0;
                    auto* bar = new QProgressBar();
                    bar->setRange(0, std::max(1, maxV));
                    bar->setValue(qBound(0, initV, std::max(1, maxV)));
                    progressBars_[name] = bar;
                    vars_[name] = QString::number(bar->value());
                    registerWidget(name, bar);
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
                    QString imgPath = safePath(interpolate(parts[0]));
                    int w = (parts.size() >= 2) ? parts[1].toInt() : 200;
                    int h = (parts.size() >= 3) ? parts[2].toInt() : 140;
                    auto* lbl = new QLabel();
                    lbl->setAlignment(Qt::AlignCenter);
                    if (!imgPath.isEmpty() && QFileInfo::exists(imgPath)) {
                        QPixmap pm(imgPath);
                        if (!pm.isNull()) {
                            lbl->setPixmap(pm.scaled(w, h, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                        }
                    }
                    labels_[name] = lbl;
                    registerWidget(name, lbl);
                    currentLayout()->addWidget(lbl);
                }
                continue;
            }

            if (line.startsWith("add checkbox ") && line.endsWith('{')) {
                QString rest = line.mid(13, line.size() - 14).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for checkbox."); return false; }

                QString varName = rest.section(' ', 0, 0);
                QString label = stripQuotes(rest.mid(varName.size()).trimmed());
                if (label.isEmpty()) label = varName;

                if (currentLayout()) {
                    auto* cb = new QCheckBox(label);
                    cb->setCursor(Qt::PointingHandCursor);
                    checkboxes_[varName] = cb;
                    vars_[varName] = "no";
                    registerWidget(varName, cb);

                    auto self = shared_from_this();
                    int blockStart = i + 1;
                    int blockEnd = closeIdx;
                    QObject::connect(cb, &QCheckBox::toggled, [self, varName, blockStart, blockEnd](bool checked) {
                        self->vars_[varName] = checked ? "yes" : "no";
                        self->callBlock(blockStart, blockEnd);
                    });
                    currentLayout()->addWidget(cb);
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("add dropdown ") && line.endsWith('{')) {
                QString rest = line.mid(13, line.size() - 14).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for dropdown."); return false; }

                QString varName = rest.section(' ', 0, 0);
                QString optsRaw = stripQuotes(rest.mid(varName.size()).trimmed());

                if (currentLayout()) {
                    auto* dd = new QComboBox();
                    dd->setCursor(Qt::PointingHandCursor);
                    for (QString opt : optsRaw.split(',', Qt::SkipEmptyParts)) {
                        dd->addItem(opt.trimmed());
                    }
                    dropdowns_[varName] = dd;
                    vars_[varName] = dd->currentText();
                    registerWidget(varName, dd);

                    auto self = shared_from_this();
                    int blockStart = i + 1;
                    int blockEnd = closeIdx;
                    QObject::connect(dd, &QComboBox::currentTextChanged, [self, varName, blockStart, blockEnd](const QString& txt) {
                        self->vars_[varName] = txt;
                        self->callBlock(blockStart, blockEnd);
                    });
                    currentLayout()->addWidget(dd);
                }
                i = closeIdx;
                continue;
            }

            // function definition: to name { ... } or to name(a, b) { ... }
            if (line.startsWith("to ") && line.endsWith('{')) {
                QString sig = line.mid(3, line.size() - 4).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for action: " + sig); return false; }
                FuncDef fd;
                fd.start = i + 1;
                fd.end = closeIdx;
                QString name = sig;
                int lp = sig.indexOf('(');
                if (lp > 0 && sig.endsWith(')')) {
                    name = sig.left(lp).trimmed();
                    for (const QString& p : sig.mid(lp + 1, sig.size() - lp - 2).split(',', Qt::SkipEmptyParts)) {
                        fd.params.append(p.trimmed());
                    }
                }
                funcs_[name] = fd;
                i = closeIdx;
                continue;
            }

            if (line.startsWith("add slider ") && line.endsWith('{')) {
                QString header = line.mid(11, line.size() - 12).trimmed();
                QStringList parts = header.split(' ', Qt::SkipEmptyParts);
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for slider block."); return false; }

                if (parts.size() >= 3 && currentLayout()) {
                    QString varName = parts[0];
                    int minV = parts[1].toInt();
                    int maxV = parts[2].toInt();
                    int initV = (parts.size() >= 4) ? resolveOperand(parts[3]).toInt() : minV;

                    auto* sl = new QSlider(Qt::Horizontal);
                    sl->setRange(minV, maxV);
                    sl->setValue(initV);
                    sl->setCursor(Qt::PointingHandCursor);
                    sliders_[varName] = sl;
                    vars_[varName] = QString::number(initV);
                    registerWidget(varName, sl);

                    auto self = shared_from_this();
                    int blockStart = i + 1;
                    int blockEnd = closeIdx;
                    QObject::connect(sl, &QSlider::valueChanged, [self, varName, blockStart, blockEnd](int v) {
                        self->vars_[varName] = QString::number(v);
                        self->callBlock(blockStart, blockEnd);
                    });
                    currentLayout()->addWidget(sl);
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("add button ") && line.endsWith('{')) {
                QString label = stripQuotes(line.mid(11, line.size() - 12).trimmed());
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for button: " + label); return false; }

                if (auto* layout = currentLayout()) {
                    auto* btn = new QPushButton(label);
                    btn->setCursor(Qt::PointingHandCursor);
                    auto self = shared_from_this();
                    int blockStart = i + 1;
                    int blockEnd = closeIdx;
                    QObject::connect(btn, &QPushButton::clicked, [self, blockStart, blockEnd]() {
                        self->callBlock(blockStart, blockEnd);
                    });
                    layout->addWidget(btn);
                    lastWidget_ = btn;
                }
                i = closeIdx;
                continue;
            }

            // if / otherwise if / otherwise chain
            if (line.startsWith("if ") && line.endsWith('{')) {
                QString cond = line.mid(3, line.size() - 4).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for if block."); return false; }

                bool matched = false;
                if (evalCondition(cond)) {
                    matched = true;
                    if (!execRange(i + 1, closeIdx)) return false;
                }

                int cursorIdx = closeIdx;
                while (cursorIdx + 1 < end) {
                    const QString& nextL = lines_[cursorIdx + 1];
                    if (nextL.startsWith("otherwise if ") && nextL.endsWith('{')) {
                        int bClose = findMatchingBrace(cursorIdx + 1);
                        if (bClose < 0) { emitPrint("[TLang] Missing '}' for otherwise if."); return false; }
                        if (!matched) {
                            QString eCond = nextL.mid(13, nextL.size() - 14).trimmed();
                            if (evalCondition(eCond)) {
                                matched = true;
                                if (!execRange(cursorIdx + 2, bClose)) return false;
                            }
                        }
                        cursorIdx = bClose;
                    } else if (nextL == "otherwise {") {
                        int bClose = findMatchingBrace(cursorIdx + 1);
                        if (bClose < 0) { emitPrint("[TLang] Missing '}' for otherwise block."); return false; }
                        if (!matched) {
                            if (!execRange(cursorIdx + 2, bClose)) return false;
                        }
                        cursorIdx = bClose;
                        break;
                    } else {
                        break;
                    }
                }
                i = cursorIdx;
                continue;
            }

            if (line.startsWith("repeat ") && line.endsWith('{')) {
                QString header = line.mid(7, line.size() - 8).trimmed();
                header.remove("times");
                int times = evalExpr(header.trimmed()).toInt();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for repeat block."); return false; }

                for (int r = 0; r < times; ++r) {
                    vars_["_i"] = QString::number(r);
                    if (!execRange(i + 1, closeIdx)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("while ") && line.endsWith('{')) {
                QString cond = line.mid(6, line.size() - 7).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for while block."); return false; }

                while (evalCondition(cond)) {
                    if (++stepCount_ > kMaxSteps) {
                        emitPrint("[TLang] Stopped: step limit reached.");
                        return false;
                    }
                    if (!execRange(i + 1, closeIdx)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("foreach ") && line.contains(" in ") && line.endsWith('{')) {
                QString header = line.mid(8, line.size() - 9).trimmed();
                int inIdx = header.indexOf(" in ");
                QString itemVar = header.left(inIdx).trimmed();
                QString listName = header.mid(inIdx + 4).trimmed();
                int closeIdx = findMatchingBrace(i);
                if (closeIdx < 0) { emitPrint("[TLang] Missing '}' for foreach block."); return false; }

                QStringList snapshot = lists_.count(listName) ? lists_[listName] : QStringList{};
                for (int idx = 0; idx < snapshot.size(); ++idx) {
                    vars_["_i"] = QString::number(idx);
                    setVar(itemVar, snapshot[idx]);
                    if (!execRange(i + 1, closeIdx)) return false;
                    if (flow_ == Flow::Break) { flow_ = Flow::None; break; }
                    if (flow_ == Flow::Continue) { flow_ = Flow::None; continue; }
                    if (flow_ == Flow::Return) return true;
                }
                i = closeIdx;
                continue;
            }

            if (line.startsWith("style ")) {
                applyQuickStyle(line.mid(6));
                continue;
            }

            if (line.startsWith("gap ") && currentLayout()) {
                currentLayout()->setSpacing(evalExpr(line.mid(4)).toInt());
                continue;
            }
            if (line.startsWith("margin ") && currentLayout()) {
                int m = evalExpr(line.mid(7)).toInt();
                currentLayout()->setContentsMargins(m, m, m, m);
                continue;
            }

            if (line.startsWith("say ")) {
                emitPrint(evalExpr(line.mid(4)));
                continue;
            }

            if (line.startsWith("set ") && line.contains(" to ")) {
                QString body = line.mid(4);
                int toIdx = body.indexOf(" to ");
                QString name = body.left(toIdx).trimmed();
                setVar(name, evalExpr(body.mid(toIdx + 4)));
                continue;
            }

            if (line.startsWith("add ") && line.contains(" to ")) {
                QString body = line.mid(4);
                int idx = body.indexOf(" to ");
                double delta = evalExpr(body.left(idx)).toDouble();
                QString name = body.mid(idx + 4).trimmed();
                setVar(name, QString::number(vars_[name].toDouble() + delta));
                continue;
            }
            if (line.startsWith("take ") && line.contains(" from ")) {
                QString body = line.mid(5);
                int idx = body.indexOf(" from ");
                double delta = evalExpr(body.left(idx)).toDouble();
                QString name = body.mid(idx + 6).trimmed();
                setVar(name, QString::number(vars_[name].toDouble() - delta));
                continue;
            }
            if (line.startsWith("multiply ") && line.contains(" by ")) {
                QString body = line.mid(9);
                int idx = body.indexOf(" by ");
                QString name = body.left(idx).trimmed();
                double factor = evalExpr(body.mid(idx + 4)).toDouble();
                setVar(name, QString::number(vars_[name].toDouble() * factor));
                continue;
            }
            if (line.startsWith("divide ") && line.contains(" by ")) {
                QString body = line.mid(7);
                int idx = body.indexOf(" by ");
                QString name = body.left(idx).trimmed();
                double denom = evalExpr(body.mid(idx + 4)).toDouble();
                if (denom != 0.0) setVar(name, QString::number(vars_[name].toDouble() / denom));
                continue;
            }

            if (line.startsWith("dont do ")) {
                disabledFuncs_.insert(line.mid(8).trimmed());
                continue;
            }
            if (line.startsWith("allow ")) {
                disabledFuncs_.erase(line.mid(6).trimmed());
                continue;
            }
            if (line.startsWith("do ")) {
                QString rest = line.mid(3).trimmed();
                int lp = rest.indexOf('(');
                QString name = (lp > 0 && rest.endsWith(')')) ? rest.left(lp).trimmed() : rest;
                QStringList callArgs;
                if (lp > 0 && rest.endsWith(')')) {
                    for (const QString& a : splitArgs(rest.mid(lp + 1, rest.size() - lp - 2))) {
                        callArgs.append(evalExpr(a));
                    }
                }
                if (!disabledFuncs_.count(name)) {
                    auto it = funcs_.find(name);
                    if (it == funcs_.end()) {
                        emitPrint("[TLang] Unknown action: " + name);
                        return false;
                    }
                    invokeFunc(it->second, callArgs);
                }
                continue;
            }

            // sandboxed file I/O
            if (line.startsWith("save ") && line.contains(" to ")) {
                QString body = line.mid(5);
                int idx = body.lastIndexOf(" to ");
                QString content = evalExpr(body.left(idx));
                QString path = safePath(body.mid(idx + 4));
                if (path.isEmpty()) { emitPrint("[TLang] Blocked path outside /tos_space."); continue; }
                QDir().mkpath(QFileInfo(path).absolutePath());
                QFile f(path);
                if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) f.write(content.toUtf8());
                continue;
            }
            if (line.startsWith("append ") && line.contains(" to ")) {
                QString body = line.mid(7);
                int idx = body.lastIndexOf(" to ");
                QString content = evalExpr(body.left(idx));
                QString path = safePath(body.mid(idx + 4));
                if (path.isEmpty()) { emitPrint("[TLang] Blocked path outside /tos_space."); continue; }
                QDir().mkpath(QFileInfo(path).absolutePath());
                QFile f(path);
                if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append)) f.write(content.toUtf8());
                continue;
            }
            if (line.startsWith("read ") && line.contains(" into ")) {
                QString body = line.mid(5);
                int idx = body.lastIndexOf(" into ");
                QString path = safePath(body.left(idx));
                QString varName = body.mid(idx + 6).trimmed();
                QFile f(path);
                if (!path.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    setVar(varName, QString::fromUtf8(f.readAll()));
                }
                continue;
            }
            if (line.startsWith("mkdir ")) {
                QString path = safePath(line.mid(6));
                if (!path.isEmpty()) QDir().mkpath(path);
                continue;
            }
            if (line.startsWith("delete ")) {
                QString path = safePath(line.mid(7));
                if (!path.isEmpty()) QFile::remove(path);
                continue;
            }

            // run a shell command inside TOS_Space and capture stdout into a var
            if (line.startsWith("exec ") && line.contains(" into ")) {
                QString body = line.mid(5);
                int idx = body.lastIndexOf(" into ");
                QString cmdStr = evalExpr(body.left(idx));
                QString outVar = body.mid(idx + 6).trimmed();

                QProcess p;
                p.setProcessChannelMode(QProcess::MergedChannels);
                p.setWorkingDirectory(sandboxRoot_);
                QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
                env.insert("HOME", sandboxRoot_);
                p.setProcessEnvironment(env);
                p.start(resolveShellBinary(), {"-c", cmdStr});
                if (p.waitForFinished(5000)) {
                    QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                    out.replace(sandboxRoot_, "/tos_space");
                    setVar(outVar, out);
                } else {
                    p.kill();
                    setVar(outVar, "");
                }
                continue;
            }

            if (line.startsWith("set volume ")) {
                int v = evalExpr(line.mid(11)).toInt();
                if (hooks_.onSetVolume) hooks_.onSetVolume(qBound(0, v, 100));
                continue;
            }
            if (line.startsWith("set brightness ")) {
                int v = evalExpr(line.mid(15)).toInt();
                if (hooks_.onSetBrightness) hooks_.onSetBrightness(qBound(5, v, 100));
                continue;
            }
            if (line.startsWith("launch ")) {
                QString appId = line.mid(7).trimmed();
                if (hooks_.onLaunchApp) hooks_.onLaunchApp(appId);
                continue;
            }

            if (line.startsWith("open window ")) {
                QString rest = line.mid(12).trimmed();
                QString title = "T OS Script";
                int w = 340, h = 220;

                if (rest.startsWith('"')) {
                    int endQ = rest.indexOf('"', 1);
                    if (endQ > 0) {
                        title = rest.mid(1, endQ - 1);
                        QStringList dims = rest.mid(endQ + 1).split(' ', Qt::SkipEmptyParts);
                        if (dims.size() >= 1) w = dims[0].toInt();
                        if (dims.size() >= 2) h = dims[1].toInt();
                    }
                } else {
                    QStringList parts = rest.split(' ', Qt::SkipEmptyParts);
                    if (parts.size() >= 3) h = parts.takeLast().toInt();
                    if (parts.size() >= 2) w = parts.takeLast().toInt();
                    if (!parts.isEmpty()) title = parts.join(' ');
                }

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
                if (hooks_.onCloseWindow) {
                    hooks_.onCloseWindow();
                } else if (activeWindow_) {
                    if (auto* p = activeWindow_->parentWidget(); p && p != activeWindow_->window()) {
                        p->close();
                    } else {
                        activeWindow_->close();
                    }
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
                    QString varName = m.captured(1);
                    QString initial = interpolate(m.captured(2));
                    auto* lbl = new QLabel(initial);
                    lbl->setWordWrap(true);
                    labels_[varName] = lbl;
                    vars_[varName] = initial;
                    registerWidget(varName, lbl);
                    currentLayout()->addWidget(lbl);
                } else {
                    auto* lbl = new QLabel(evalExpr(rest));
                    lbl->setWordWrap(true);
                    currentLayout()->addWidget(lbl);
                    lastWidget_ = lbl;
                }
                continue;
            }
            if (line.startsWith("add input ") && currentLayout()) {
                QString rest = line.mid(10).trimmed();
                QString varName = rest.section(' ', 0, 0);
                QString placeholder = rest.contains('"') ? stripQuotes(rest.mid(varName.size()).trimmed()) : varName;
                auto* edit = new QLineEdit();
                edit->setPlaceholderText(placeholder);
                inputs_[varName] = edit;
                registerWidget(varName, edit);
                currentLayout()->addWidget(edit);
                continue;
            }
            if (line.startsWith("add textarea ") && currentLayout()) {
                QString rest = line.mid(13).trimmed();
                QString varName = rest.section(' ', 0, 0);
                QString placeholder = rest.contains('"') ? stripQuotes(rest.mid(varName.size()).trimmed()) : "Write here...";
                auto* area = new QTextEdit();
                area->setPlaceholderText(placeholder);
                textareas_[varName] = area;
                registerWidget(varName, area);
                currentLayout()->addWidget(area, 1);
                continue;
            }
            if (line.startsWith("add button ") && line.contains("->") && currentLayout()) {
                QString body = line.mid(11);
                int arrow = body.indexOf("->");
                QString label = stripQuotes(body.left(arrow).trimmed());
                QString target = body.mid(arrow + 2).trimmed();
                if (target.startsWith("do ")) target = target.mid(3).trimmed();

                auto* btn = new QPushButton(label);
                btn->setCursor(Qt::PointingHandCursor);
                auto self = shared_from_this();
                QObject::connect(btn, &QPushButton::clicked, [self, target]() {
                    self->callAction(target);
                });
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

            emitPrint("[TLang] Unknown line: " + line);
        }
        return true;
    }
};
