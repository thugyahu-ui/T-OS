#pragma once

#include "OSWindow.hpp"
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QApplication>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <elf.h>
#include <unistd.h>
#include <functional>

struct TAppManifest {
    QString id;
    QString name;
    QString version;
    QString author;
    QString category;
    QString entry;
    QString iconCode;
    QString iconColor;
    QString sha256;      
    QString installDir;  
    bool verified = false;
};

class TAppPackage {
public:
    static constexpr const char* kMagic = "TAPP1\0";
    static constexpr int kMagicLen = 6;
    static constexpr const char* kFormat = "TOS_APP_MANIFEST_V1";

    static QString sanitizeId(const QString& raw) {
        QString out = raw.trimmed().toLower();
        out.replace(QRegularExpression("[^a-z0-9._-]"), "_");
        if (out.isEmpty()) out = "tos.custom.app";
        return out;
    }

    static bool scriptIsAppWorthy(const QString& sourceText) {
        
        static QRegularExpression winRe("(^|\\n)\\s*(open\\s+window|window)\\s+", QRegularExpression::CaseInsensitiveOption);
        return winRe.match(sourceText).hasMatch();
    }

    static QString computeFilesHash(const QMap<QString, QByteArray>& files) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            hash.addData(it.key().toUtf8());
            const QByteArray nul(1, '\0');
            hash.addData(nul);
            hash.addData(it.value());
            hash.addData(nul);
        }
        return QString::fromLatin1(hash.result().toHex());
    }

    static QMap<QString, QByteArray> collectTosFiles(const QString& folderPath) {
        QMap<QString, QByteArray> files;
        QDir base(folderPath);
        QDirIterator it(folderPath, QStringList{"*.tos", "*.txt"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QString full = it.next();
            QString rel = QDir::cleanPath(base.relativeFilePath(full));
            if (rel.startsWith("..") || rel == "app.tverify") continue;
            QFile f(full);
            if (f.open(QIODevice::ReadOnly)) {
                files.insert(rel, f.readAll());
            }
        }
        return files;
    }

    static QJsonObject manifestToJson(const TAppManifest& m) {
        QJsonObject obj;
        obj["format"]     = kFormat;
        obj["id"]         = sanitizeId(m.id);
        obj["name"]       = m.name.trimmed();
        obj["version"]    = m.version.trimmed().isEmpty() ? "1.0.0" : m.version.trimmed();
        obj["author"]     = m.author.trimmed().isEmpty() ? "T OS Developer" : m.author.trimmed();
        obj["category"]   = m.category.trimmed().isEmpty() ? "Utilities" : m.category.trimmed();
        obj["entry"]      = m.entry.trimmed();
        obj["icon_code"]  = m.iconCode.trimmed().left(4).toUpper();
        obj["icon_color"] = m.iconColor.trimmed().isEmpty() ? "#10b981" : m.iconColor.trimmed();
        obj["sha256"]     = m.sha256;
        return obj;
    }

    static bool parseManifestJson(const QJsonObject& obj, TAppManifest& out, QString* err = nullptr) {
        if (obj.value("format").toString() != kFormat) {
            if (err) *err = "Invalid or missing format tag (expected TOS_APP_MANIFEST_V1).";
            return false;
        }
        out.id        = sanitizeId(obj.value("id").toString());
        out.name      = obj.value("name").toString().trimmed();
        out.version   = obj.value("version").toString().trimmed();
        out.author    = obj.value("author").toString().trimmed();
        out.category  = obj.value("category").toString("Utilities").trimmed();
        out.entry     = obj.value("entry").toString().trimmed();
        out.iconCode  = obj.value("icon_code").toString().trimmed().left(4).toUpper();
        out.iconColor = obj.value("icon_color").toString("#10b981").trimmed();
        out.sha256    = obj.value("sha256").toString().trimmed();

        if (out.id.isEmpty() || out.name.isEmpty() || out.entry.isEmpty()) {
            if (err) *err = "Manifest is missing required fields (id, name, or entry).";
            return false;
        }
        if (!out.entry.endsWith(".tos", Qt::CaseInsensitive) || out.entry.contains("..")) {
            if (err) *err = "Entry file must be a valid .tos script inside the app folder.";
            return false;
        }
        return true;
    }

    // Generates the `app.tverify` verification file right next to the entry .tos script
    static bool createVerifyFile(const QString& entryTosPath, TAppManifest& m, QString* err = nullptr) {
        QFileInfo fi(entryTosPath);
        if (!fi.exists() || !fi.isFile() || fi.suffix().toLower() != "tos") {
            if (err) *err = "Entry file must be an existing .tos script.";
            return false;
        }

        QFile entryFile(entryTosPath);
        if (!entryFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (err) *err = "Could not read entry script.";
            return false;
        }
        QString src = QString::fromUtf8(entryFile.readAll());
        if (!scriptIsAppWorthy(src)) {
            if (err) *err = "Script is not app-worthy: entry .tos file must open a GUI window (`window` or `open window`).";
            return false;
        }

        QString folder = fi.absolutePath();
        m.entry = fi.fileName();
        m.id = sanitizeId(m.id.isEmpty() ? ("com.tos." + fi.completeBaseName()) : m.id);
        if (m.name.trimmed().isEmpty()) m.name = fi.completeBaseName();
        if (m.iconCode.trimmed().isEmpty()) m.iconCode = m.name.left(3).toUpper();

        QMap<QString, QByteArray> files = collectTosFiles(folder);
        if (!files.contains(m.entry)) {
            files.insert(m.entry, src.toUtf8());
        }
        m.sha256 = computeFilesHash(files);
        m.verified = true;

        QString verifyPath = QDir(folder).filePath("app.tverify");
        QFile vf(verifyPath);
        if (!vf.open(QIODevice::WriteOnly | QIODevice::Text)) {
            if (err) *err = "Could not write app.tverify in " + folder;
            return false;
        }
        vf.write(QJsonDocument(manifestToJson(m)).toJson(QJsonDocument::Indented));
        return true;
    }

    // Strictly validates a folder containing `app.tverify` + `.tos` script(s)
    static bool validateFolder(const QString& folderPath, TAppManifest& out, QMap<QString, QByteArray>* filesOut = nullptr, QString* err = nullptr) {
        QString verifyPath = QDir(folderPath).filePath("app.tverify");
        QFile vf(verifyPath);
        if (!vf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (err) *err = "Missing app.tverify verification file next to the .tos script.";
            return false;
        }

        QJsonParseError pe;
        QJsonDocument doc = QJsonDocument::fromJson(vf.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (err) *err = "app.tverify is corrupted (invalid JSON).";
            return false;
        }
        if (!parseManifestJson(doc.object(), out, err)) return false;

        QMap<QString, QByteArray> files = collectTosFiles(folderPath);
        if (!files.contains(out.entry)) {
            if (err) *err = "Declared entry script '" + out.entry + "' not found next to app.tverify.";
            return false;
        }
        if (!scriptIsAppWorthy(QString::fromUtf8(files.value(out.entry)))) {
            if (err) *err = "Rejected: '" + out.entry + "' does not declare a GUI window.";
            return false;
        }

        QString actualHash = computeFilesHash(files);
        if (out.sha256.isEmpty() || out.sha256.compare(actualHash, Qt::CaseInsensitive) != 0) {
            if (err) *err = "Verification failed: SHA-256 mismatch (files were modified after app.tverify was generated).";
            return false;
        }

        out.verified = true;
        if (filesOut) *filesOut = files;
        return true;
    }

    // Compresses verified folder into a single portable `.tapp` package (like AppImage)
    static bool buildPackage(const QString& folderPath, const QString& outputTappPath, TAppManifest* manifestOut = nullptr, QString* err = nullptr) {
        TAppManifest m;
        QMap<QString, QByteArray> files;
        if (!validateFolder(folderPath, m, &files, err)) return false;

        QJsonObject bundle;
        bundle["manifest"] = manifestToJson(m);

        QJsonObject filesObj;
        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            filesObj[it.key()] = QString::fromLatin1(it.value().toBase64());
        }
        bundle["files"] = filesObj;

        QByteArray rawJson = QJsonDocument(bundle).toJson(QJsonDocument::Compact);
        QByteArray compressed = qCompress(rawJson, 9);

        QFile out(outputTappPath);
        if (!out.open(QIODevice::WriteOnly)) {
            if (err) *err = "Failed to write package file: " + outputTappPath;
            return false;
        }
        out.write(kMagic, kMagicLen);
        out.write(compressed);
        out.close();

        if (manifestOut) *manifestOut = m;
        return true;
    }

    // Inspects & verifies a `.tapp` compressed package without extracting it
    static bool inspectPackage(const QString& tappPath, TAppManifest& out, QMap<QString, QByteArray>* filesOut = nullptr, QString* err = nullptr) {
        QFile f(tappPath);
        if (!f.open(QIODevice::ReadOnly)) {
            if (err) *err = "Cannot open package file.";
            return false;
        }
        QByteArray all = f.readAll();
        if (all.size() <= kMagicLen || !all.startsWith(QByteArray(kMagic, kMagicLen))) {
            if (err) *err = "Not a valid T OS App Package (.tapp magic header missing).";
            return false;
        }

        QByteArray rawJson = qUncompress(all.mid(kMagicLen));
        if (rawJson.isEmpty()) {
            if (err) *err = "Package decompression failed (file corrupted).";
            return false;
        }

        QJsonDocument doc = QJsonDocument::fromJson(rawJson);
        if (!doc.isObject()) {
            if (err) *err = "Package structure is invalid.";
            return false;
        }
        QJsonObject bundle = doc.object();
        if (!parseManifestJson(bundle.value("manifest").toObject(), out, err)) return false;

        QJsonObject filesObj = bundle.value("files").toObject();
        QMap<QString, QByteArray> files;
        for (auto it = filesObj.begin(); it != filesObj.end(); ++it) {
            QString rel = QDir::cleanPath(it.key());
            if (rel.startsWith("..") || rel.startsWith('/')) continue;
            files.insert(rel, QByteArray::fromBase64(it.value().toString().toLatin1()));
        }

        if (!files.contains(out.entry)) {
            if (err) *err = "Package is missing entry script: " + out.entry;
            return false;
        }
        if (!scriptIsAppWorthy(QString::fromUtf8(files.value(out.entry)))) {
            if (err) *err = "Package rejected: entry script is not a valid GUI app.";
            return false;
        }

        QString actualHash = computeFilesHash(files);
        if (out.sha256.isEmpty() || out.sha256.compare(actualHash, Qt::CaseInsensitive) != 0) {
            if (err) *err = "Integrity check failed (SHA-256 mismatch — package tampered).";
            return false;
        }

        out.verified = true;
        if (filesOut) *filesOut = files;
        return true;
    }

    // Extracts verified `.tapp` into ~/TOS_Space/Apps/tapp/<app_id>/
    static bool installPackage(const QString& tappPath, const QString& appsRootDir, TAppManifest& out, QString* err = nullptr) {
        QMap<QString, QByteArray> files;
        if (!inspectPackage(tappPath, out, &files, err)) return false;

        QString destDir = QDir(appsRootDir).filePath("tapp/" + sanitizeId(out.id));
        QDir(destDir).removeRecursively();
        if (!QDir().mkpath(destDir)) {
            if (err) *err = "Failed to create install directory: " + destDir;
            return false;
        }

        for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
            QString target = QDir(destDir).filePath(it.key());
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile wf(target);
            if (!wf.open(QIODevice::WriteOnly)) {
                if (err) *err = "Failed to extract file: " + it.key();
                return false;
            }
            wf.write(it.value());
        }

        QFile vf(QDir(destDir).filePath("app.tverify"));
        if (vf.open(QIODevice::WriteOnly | QIODevice::Text)) {
            vf.write(QJsonDocument(manifestToJson(out)).toJson(QJsonDocument::Indented));
        }

        out.installDir = destDir;
        return true;
    }

    static QVector<TAppManifest> scanInstalled(const QString& appsRootDir) {
        QVector<TAppManifest> list;
        QDir tappRoot(QDir(appsRootDir).filePath("tapp"));
        if (!tappRoot.exists()) return list;

        for (const QFileInfo& dirInfo : tappRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            TAppManifest m;
            if (validateFolder(dirInfo.absoluteFilePath(), m)) {
                m.installDir = dirInfo.absoluteFilePath();
                list.push_back(m);
            }
        }
        std::sort(list.begin(), list.end(), [](const TAppManifest& a, const TAppManifest& b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
        return list;
    }
};


struct LinuxAppManifest {
    QString id;
    QString name;
    QString version;
    QString category;
    QString type;        // "appimage" or "deb"
    QString appDir;      // Host path to unpacked app root (squashfs-root or rootfs)
    QString execRel;     // Relative executable inside appDir (e.g. "AppRun" or "usr/bin/gimp")
    QString iconPath;    // Host path to extracted .png/.svg icon (optional)
    QString iconCode;    // 3-char fallback badge
    QString iconColor;   // Fallback badge color
    QString installDir;  // ~/TOS_Space/Apps/linux/<id>
};

class LinuxAppPackage {
public:
    static bool checkElfArchMatchesHost(const QString& binPath, QString* err = nullptr) {
        QFile f(binPath);
        if (!f.open(QIODevice::ReadOnly)) return true;
        Elf64_Ehdr eh{};
        if (f.read(reinterpret_cast<char*>(&eh), sizeof(eh)) != sizeof(eh)) return true;
        if (std::memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0) return true; // Shell script (e.g. AppRun)

#if defined(__x86_64__)
        const uint16_t hostMach = EM_X86_64;
        const char* hostName = "x86_64 (amd64)";
#elif defined(__aarch64__)
        const uint16_t hostMach = EM_AARCH64;
        const char* hostName = "aarch64 (arm64)";
#else
        return true;
#endif
        if (eh.e_machine != hostMach) {
            const char* binName = (eh.e_machine == EM_X86_64) ? "x86_64 (amd64)"
                                : (eh.e_machine == EM_AARCH64) ? "aarch64 (arm64)" : "other";
            if (err) {
                *err = QString("Architecture mismatch: package binary is %1, but this device is %2.")
                           .arg(binName, hostName);
            }
            return false;
        }
        return true;
    }

    static QString mapCategory(const QString& desktopCats) {
        QString c = desktopCats.toLower();
        if (c.contains("graphics") || c.contains("audiovideo") || c.contains("video") || c.contains("audio") || c.contains("photography"))
            return "Multimedia";
        if (c.contains("network") || c.contains("webbrowser") || c.contains("email"))
            return "Internet";
        if (c.contains("development") || c.contains("ide") || c.contains("programming"))
            return "Development";
        if (c.contains("system") || c.contains("settings"))
            return "System";
        return "Utilities";
    }

    static bool parseDesktopFile(const QString& path, QString& nameOut, QString& execOut, QString& iconOut, QString& catOut) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
        bool inMain = false;
        while (!f.atEnd()) {
            QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith('#')) continue;
            if (line.startsWith('[')) {
                inMain = (line == "[Desktop Entry]");
                continue;
            }
            if (!inMain) continue;
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            QString key = line.left(eq).trimmed();
            QString val = line.mid(eq + 1).trimmed();
            if (key == "Name" && nameOut.isEmpty()) nameOut = val;
            else if (key == "Exec" && execOut.isEmpty()) execOut = val;
            else if (key == "Icon" && iconOut.isEmpty()) iconOut = val;
            else if (key == "Categories" && catOut.isEmpty()) catOut = val;
        }
        return !nameOut.isEmpty() || !execOut.isEmpty();
    }

    static QString findBestIcon(const QString& rootDir, const QString& iconName) {
        QDir root(rootDir);
        QStringList directCandidates;
        if (!iconName.isEmpty()) {
            directCandidates << root.filePath(iconName + ".png")
                             << root.filePath(iconName + ".svg")
                             << root.filePath(iconName);
        }
        directCandidates << root.filePath(".DirIcon");
        for (const QString& c : directCandidates) {
            QFileInfo fi(c);
            if (fi.exists() && fi.isFile() && fi.size() > 0) return fi.canonicalFilePath();
        }

        // Search usr/share/icons and usr/share/pixmaps for best matching png/svg
        QString bestPath;
        qint64 bestScore = -1;
        QString needle = iconName.toLower();
        for (const QString& sub : QStringList{"usr/share/icons", "usr/share/pixmaps", "."}) {
            QString base = root.filePath(sub);
            if (!QDir(base).exists()) continue;
            QDirIterator it(base, QStringList{"*.png", "*.svg"}, QDir::Files, QDirIterator::Subdirectories);
            int checked = 0;
            while (it.hasNext() && checked++ < 600) {
                QString p = it.next();
                QFileInfo fi(p);
                QString bn = fi.completeBaseName().toLower();
                qint64 score = 0;
                if (!needle.isEmpty() && bn == needle) score += 10000;
                else if (!needle.isEmpty() && bn.contains(needle)) score += 4000;
                if (p.contains("256x256") || p.contains("scalable")) score += 500;
                else if (p.contains("128x128")) score += 350;
                else if (p.contains("64x64") || p.contains("48x48")) score += 200;
                score += qMin<qint64>(fi.size() / 512, 150);
                if (score > bestScore) {
                    bestScore = score;
                    bestPath = fi.canonicalFilePath();
                }
            }
            if (bestScore >= 10000) break;
        }
        return bestPath;
    }

    static bool writeManifest(const LinuxAppManifest& m, QString* err = nullptr) {
        QJsonObject obj;
        obj["id"]        = m.id;
        obj["name"]      = m.name;
        obj["version"]   = m.version;
        obj["category"]  = m.category;
        obj["type"]      = m.type;
        obj["appDir"]    = m.appDir;
        obj["execRel"]   = m.execRel;
        obj["iconPath"]  = m.iconPath;
        obj["iconCode"]  = m.iconCode;
        obj["iconColor"] = m.iconColor;

        QFile f(QDir(m.installDir).filePath("linux_app.json"));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            if (err) *err = "Could not write linux_app.json.";
            return false;
        }
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        return true;
    }

    // Repairs SquashFS symlinks that 7z extracts as tiny plain-text target files on Android/Termux
    static void repairSquashFsSymlinks(const QString& rootDir) {
        if (rootDir.isEmpty() || !QDir(rootDir).exists()) return;

        static const QRegularExpression validTargetRe("^[A-Za-z0-9._/+@-]+$");
        QDirIterator it(rootDir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QString fullPath = it.next();
            QFileInfo fi(fullPath);
            if (fi.isSymLink() || fi.size() <= 0 || fi.size() > 256) continue;

            QFile f(fullPath);
            if (!f.open(QIODevice::ReadOnly)) continue;
            QByteArray raw = f.readAll();
            f.close();

            if (raw.contains('\0') || raw.contains('\n') || raw.contains('\r')) continue;
            QString target = QString::fromUtf8(raw);
            if (target.isEmpty() || target.startsWith('/') || target == "." || target == "..") continue;
            if (!validTargetRe.match(target).hasMatch()) continue;

            // Only convert if the relative target actually exists inside the unpacked bundle
            QFileInfo targetInfo(fi.dir(), target);
            if (!targetInfo.exists()) continue;

            QFile::remove(fullPath);
            (void)::symlink(target.toUtf8().constData(), fullPath.toUtf8().constData());
        }

        // Ensure sharun, AppRun, and bundled binaries are executable
        const auto execPerms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                               QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        for (const QString& topBin : QStringList{"AppRun", "sharun"}) {
            QString p = QDir(rootDir).filePath(topBin);
            if (QFileInfo::exists(p) && !QFileInfo(p).isSymLink()) {
                QFile::setPermissions(p, execPerms);
            }
        }
        for (const QString& binSub : QStringList{"usr/bin", "bin", "usr/games", "shared/bin"}) {
            QDir bd(QDir(rootDir).filePath(binSub));
            if (!bd.exists()) continue;
            for (const QFileInfo& bf : bd.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
                QFile::setPermissions(bf.absoluteFilePath(), execPerms);
            }
        }

        QFile stamp(QDir(rootDir).filePath(".symlinks_repaired"));
        if (stamp.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            stamp.write("1\n");
        }
    }

    static bool installAppImage(const QString& appImagePath, const QString& appsRootDir,
                                LinuxAppManifest& out, QString* err = nullptr) {
        QFileInfo srcInfo(appImagePath);
        if (!srcInfo.exists() || !srcInfo.isFile()) {
            if (err) *err = "AppImage file does not exist.";
            return false;
        }

        QString baseName = srcInfo.completeBaseName();
        QString rawId = baseName.section('-', 0, 0).trimmed();
        if (rawId.isEmpty()) rawId = baseName;
        QString id = TAppPackage::sanitizeId(rawId);

        QString destDir = QDir(appsRootDir).filePath("linux/" + id);
        QDir(destDir).removeRecursively();
        if (!QDir().mkpath(destDir)) {
            if (err) *err = "Failed to create app folder: " + destDir;
            return false;
        }

        // Copy temporarily, mark executable, extract with --appimage-extract, then delete copy
        QString tempCopy = QDir(destDir).filePath("payload.AppImage");
        if (!QFile::copy(appImagePath, tempCopy)) {
            QDir(destDir).removeRecursively();
            if (err) *err = "Failed to copy AppImage into staging folder.";
            return false;
        }
        QFile::setPermissions(tempCopy,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
            QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);

        // Helper: locate SquashFS 4.0 superblock ("hsqs") inside ELF AppImage and slice [offset, offset + bytes_used)
        auto sliceCleanSquashFs = [](const QString& srcAppImage, const QString& outSquashPath) -> bool {
            QFile f(srcAppImage);
            if (!f.open(QIODevice::ReadOnly)) return false;
            const qint64 totalSize = f.size();
            if (totalSize < 256) return false;

            const qint64 chunkSize = 65536;
            QByteArray prevTail;
            qint64 fileOffset = 0;
            qint64 foundOffset = -1;
            qint64 foundBytesUsed = -1;

            while (fileOffset < totalSize && foundOffset < 0) {
                f.seek(fileOffset);
                QByteArray chunk = f.read(chunkSize);
                if (chunk.isEmpty()) break;

                QByteArray buf = prevTail + chunk;
                const qint64 basePos = fileOffset - prevTail.size();
                int idx = 0;
                while ((idx = buf.indexOf("hsqs", idx)) >= 0) {
                    const qint64 candOff = basePos + idx;
                    if (candOff > 0 && candOff + 96 <= totalSize) {
                        f.seek(candOff);
                        QByteArray sb = f.read(96);
                        if (sb.size() == 96) {
                            const auto* u = reinterpret_cast<const unsigned char*>(sb.constData());
                            uint16_t sMajor = uint16_t(u[28]) | (uint16_t(u[29]) << 8);
                            uint16_t sMinor = uint16_t(u[30]) | (uint16_t(u[31]) << 8);
                            uint64_t bytesUsed = 0;
                            for (int b = 0; b < 8; ++b) {
                                bytesUsed |= (uint64_t(u[40 + b]) << (8 * b));
                            }
                            if (sMajor == 4 && sMinor == 0 &&
                                bytesUsed > 96 && candOff + qint64(bytesUsed) <= totalSize) {
                                foundOffset = candOff;
                                foundBytesUsed = qint64(bytesUsed);
                                break;
                            }
                        }
                    }
                    ++idx;
                }

                prevTail = chunk.right(16);
                fileOffset += chunk.size();
            }

            if (foundOffset < 0 || foundBytesUsed <= 96) return false;

            QFile outF(outSquashPath);
            if (!outF.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            f.seek(foundOffset);
            qint64 remaining = foundBytesUsed;
            while (remaining > 0) {
                QByteArray blk = f.read(qMin<qint64>(remaining, 262144));
                if (blk.isEmpty()) break;
                if (outF.write(blk) != blk.size()) {
                    outF.close();
                    QFile::remove(outSquashPath);
                    return false;
                }
                remaining -= blk.size();
            }
            outF.close();
            return (remaining == 0);
        };

        QString squashDir = QDir(destDir).filePath("squashfs-root");
        QProcess proc;
        proc.setWorkingDirectory(destDir);
        proc.start(tempCopy, {"--appimage-extract"});
        bool finished = proc.waitForFinished(180000);
        bool extracted = (finished && proc.exitCode() == 0 && QFileInfo::exists(QDir(squashDir).filePath("AppRun")));
        QString stderrTxt = QString::fromUtf8(proc.readAllStandardError()).trimmed();

        // Fallback for Android/Termux or non-FUSE hosts: slice clean SquashFS payload & unpack via unsquashfs or 7z
        QString sevenZip = QStandardPaths::findExecutable("7z");
        if (sevenZip.isEmpty()) sevenZip = QStandardPaths::findExecutable("7zz");
        QString unsquash = QStandardPaths::findExecutable("unsquashfs");

        if (!extracted) {
            QString cleanSqfs = QDir(destDir).filePath("payload.squashfs");
            const bool hasCleanSqfs = sliceCleanSquashFs(tempCopy, cleanSqfs);
            const QString archiveTarget = hasCleanSqfs ? cleanSqfs : tempCopy;

            if (!unsquash.isEmpty()) {
                QDir().mkpath(squashDir);
                QProcess up;
                up.setWorkingDirectory(destDir);
                up.start(unsquash, {"-f", "-d", squashDir, archiveTarget});
                if (up.waitForFinished(180000) && QFileInfo::exists(QDir(squashDir).filePath("AppRun"))) {
                    extracted = true;
                } else {
                    stderrTxt = QString::fromUtf8(up.readAllStandardError()).trimmed();
                }
            }

            if (!extracted && !sevenZip.isEmpty()) {
                QDir().mkpath(squashDir);
                QProcess zp;
                zp.setWorkingDirectory(destDir);
                zp.start(sevenZip, {"x", "-y", "-o" + squashDir, archiveTarget});
                zp.waitForFinished(180000);

                // If 7z extracted a raw ELF 'payload' file instead of unpacking SquashFS inside it, unpack that too
                QString nestedPayload = QDir(squashDir).filePath("payload");
                if (!QFileInfo::exists(QDir(squashDir).filePath("AppRun")) && QFileInfo::exists(nestedPayload)) {
                    QProcess zp2;
                    zp2.setWorkingDirectory(destDir);
                    zp2.start(sevenZip, {"x", "-y", "-o" + squashDir, nestedPayload});
                    zp2.waitForFinished(180000);
                    QFile::remove(nestedPayload);
                }

                // Accept extraction if AppRun exists even if 7z returned a trailing-data warning code
                if (QFileInfo::exists(QDir(squashDir).filePath("AppRun"))) {
                    extracted = true;
                } else {
                    QString zErr = QString::fromUtf8(zp.readAllStandardError()).trimmed();
                    if (zErr.isEmpty()) zErr = QString::fromUtf8(zp.readAllStandardOutput()).trimmed();
                    if (!zErr.isEmpty()) stderrTxt = zErr;
                }
            }

            if (hasCleanSqfs) QFile::remove(cleanSqfs);
        }
        QFile::remove(tempCopy);

        if (!extracted) {
            QDir(destDir).removeRecursively();
            QString hint = (sevenZip.isEmpty() && unsquash.isEmpty())
                ? " (install p7zip on Termux with 'pkg install p7zip')"
                : "";
            if (err) *err = "AppImage extraction failed" + hint + ". " + stderrTxt.left(220);
            return false;
        }

        // Repair SquashFS symlinks (7z writes symlinks as text stubs) and mark all binaries executable
        repairSquashFsSymlinks(squashDir);

        // Locate .desktop metadata inside squashfs-root
        QString dName, dExec, dIcon, dCats;
        QDir sq(squashDir);
        QStringList desktops = sq.entryList(QStringList{"*.desktop"}, QDir::Files);
        if (!desktops.isEmpty()) {
            parseDesktopFile(sq.filePath(desktops.first()), dName, dExec, dIcon, dCats);
        } else {
            QDir appsSub(sq.filePath("usr/share/applications"));
            QStringList subDesktops = appsSub.entryList(QStringList{"*.desktop"}, QDir::Files);
            if (!subDesktops.isEmpty()) {
                parseDesktopFile(appsSub.filePath(subDesktops.first()), dName, dExec, dIcon, dCats);
            }
        }

        QString appRun = sq.filePath("AppRun");
        if (!QFileInfo::exists(appRun)) {
            QDir(destDir).removeRecursively();
            if (err) *err = "Extracted AppImage has no AppRun entry point.";
            return false;
        }
        if (!checkElfArchMatchesHost(appRun, err)) {
            QDir(destDir).removeRecursively();
            return false;
        }
        QFile::setPermissions(appRun,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
            QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);

        out.id         = id;
        out.name       = dName.isEmpty() ? rawId : dName;
        out.version    = "AppImage";
        out.category   = mapCategory(dCats);
        out.type       = "appimage";
        out.appDir     = squashDir;
        out.execRel    = "AppRun";
        out.iconPath   = findBestIcon(squashDir, dIcon);
        out.iconCode   = out.name.left(3).toUpper();
        out.iconColor  = "#f97316";
        out.installDir = destDir;

        // Prepare hidden per-app data directory ~/TOS_Space/.appdata/<id>
        QDir().mkpath(QDir(OSPath::sandboxRoot()).filePath(".appdata/" + out.id));

        return writeManifest(out, err);
    }

    static bool installDeb(const QString& debPath, const QString& appsRootDir,
                           LinuxAppManifest& out, QString* err = nullptr) {
        if (QStandardPaths::findExecutable("dpkg-deb").isEmpty()) {
            if (err) *err = "dpkg-deb is not installed on this host Linux system.";
            return false;
        }
        QFileInfo srcInfo(debPath);
        if (!srcInfo.exists() || !srcInfo.isFile()) {
            if (err) *err = ".deb package file does not exist.";
            return false;
        }

        auto queryField = [&](const QString& field) -> QString {
            QProcess p;
            p.start("dpkg-deb", {"-f", debPath, field});
            if (p.waitForFinished(5000)) return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
            return {};
        };

        QString pkgName = queryField("Package");
        QString pkgVer  = queryField("Version");
        QString id = TAppPackage::sanitizeId(pkgName.isEmpty() ? srcInfo.completeBaseName() : pkgName);

        QString destDir = QDir(appsRootDir).filePath("linux/" + id);
        QString rootfs  = QDir(destDir).filePath("rootfs");
        QDir(destDir).removeRecursively();
        if (!QDir().mkpath(rootfs)) {
            if (err) *err = "Failed to create .deb extraction folder.";
            return false;
        }

        QProcess ex;
        ex.start("dpkg-deb", {"-x", debPath, rootfs});
        if (!ex.waitForFinished(120000) || ex.exitCode() != 0) {
            QString stderrTxt = QString::fromUtf8(ex.readAllStandardError()).trimmed();
            QDir(destDir).removeRecursively();
            if (err) *err = "dpkg-deb extraction failed: " + stderrTxt.left(240);
            return false;
        }

        // Discover .desktop entry and executable
        QString dName, dExec, dIcon, dCats;
        QDir appsSub(QDir(rootfs).filePath("usr/share/applications"));
        QStringList desktops = appsSub.entryList(QStringList{"*.desktop"}, QDir::Files);
        if (!desktops.isEmpty()) {
            parseDesktopFile(appsSub.filePath(desktops.first()), dName, dExec, dIcon, dCats);
        }

        QString execRel;
        if (!dExec.isEmpty()) {
            QString token = dExec.split(' ', Qt::SkipEmptyParts).first();
            token.remove('"');
            if (token.startsWith('/')) token = token.mid(1);
            if (QFileInfo::exists(QDir(rootfs).filePath(token))) {
                execRel = token;
            } else if (QFileInfo::exists(QDir(rootfs).filePath("usr/bin/" + QFileInfo(token).fileName()))) {
                execRel = "usr/bin/" + QFileInfo(token).fileName();
            } else if (QFileInfo::exists(QDir(rootfs).filePath("bin/" + QFileInfo(token).fileName()))) {
                execRel = "bin/" + QFileInfo(token).fileName();
            }
        }
        const auto debExecPerms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                  QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        for (const QString& binSub : QStringList{"usr/bin", "bin", "usr/games", "data/data/com.termux/files/usr/bin"}) {
            QDir bd(QDir(rootfs).filePath(binSub));
            if (!bd.exists()) continue;
            for (const QFileInfo& bf : bd.entryInfoList(QDir::Files)) {
                QFile::setPermissions(bf.absoluteFilePath(), debExecPerms);
            }
        }
        if (execRel.isEmpty()) {
            for (const QString& binSub : QStringList{"usr/bin", "bin", "usr/games", "data/data/com.termux/files/usr/bin"}) {
                QDir bd(QDir(rootfs).filePath(binSub));
                QFileInfoList bins = bd.entryInfoList(QDir::Files);
                if (!bins.isEmpty()) {
                    execRel = binSub + "/" + bins.first().fileName();
                    break;
                }
            }
        }
        if (execRel.isEmpty()) {
            QDir(destDir).removeRecursively();
            if (err) *err = "No executable binary found inside this .deb package (library-only packages cannot be launched directly).";
            return false;
        }
        if (!checkElfArchMatchesHost(QDir(rootfs).filePath(execRel), err)) {
            QDir(destDir).removeRecursively();
            return false;
        }

        out.id         = id;
        out.name       = dName.isEmpty() ? (pkgName.isEmpty() ? id : pkgName) : dName;
        out.version    = pkgVer.isEmpty() ? "deb" : pkgVer;
        out.category   = mapCategory(dCats);
        out.type       = "deb";
        out.appDir     = rootfs;
        out.execRel    = execRel;
        out.iconPath   = findBestIcon(rootfs, dIcon);
        out.iconCode   = out.name.left(3).toUpper();
        out.iconColor  = "#0ea5e9";
        out.installDir = destDir;

        QDir().mkpath(QDir(OSPath::sandboxRoot()).filePath(".appdata/" + out.id));
        return writeManifest(out, err);
    }

    static bool canUseNativeApt(bool sandboxMode) {
        if (sandboxMode || qEnvironmentVariableIsSet("TERMUX_VERSION")) return false;
        return !QStandardPaths::findExecutable("apt-get").isEmpty()
            && !QStandardPaths::findExecutable("dpkg-deb").isEmpty()
            && !QStandardPaths::findExecutable("sudo").isEmpty();
    }

    static bool sudoNeedsPassword() {
        QProcess p;
        p.start("sudo", {"-n", "true"});
        return !(p.waitForFinished(3000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
    }

    static bool installDebNative(const QString& debPath, const QString& sudoPassword,
                                 QString& pkgNameOut, QString& desktopIdOut, QString* err = nullptr) {
        QFileInfo srcInfo(debPath);
        if (!srcInfo.exists() || !srcInfo.isFile()) {
            if (err) *err = ".deb package file does not exist.";
            return false;
        }

        auto queryField = [&](const QString& field) -> QString {
            QProcess p;
            p.start("dpkg-deb", {"-f", debPath, field});
            if (p.waitForFinished(5000)) return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
            return {};
        };

        pkgNameOut = queryField("Package");
        if (pkgNameOut.isEmpty()) pkgNameOut = srcInfo.completeBaseName();

        desktopIdOut.clear();
        {
            QProcess lp;
            lp.start("dpkg-deb", {"-c", debPath});
            if (lp.waitForFinished(8000)) {
                for (const QString& line : QString::fromUtf8(lp.readAllStandardOutput()).split('\n')) {
                    int idx = line.indexOf("usr/share/applications/");
                    if (idx >= 0 && line.trimmed().endsWith(".desktop")) {
                        QString fn = QFileInfo(line.mid(idx).trimmed()).completeBaseName();
                        if (!fn.isEmpty()) { desktopIdOut = fn; break; }
                    }
                }
            }
        }

        QString tmpDeb = QString("/tmp/tos_pkg_%1.deb").arg(TAppPackage::sanitizeId(pkgNameOut));
        QFile::remove(tmpDeb);
        if (!QFile::copy(debPath, tmpDeb)) {
            if (err) *err = "Could not stage .deb package in /tmp.";
            return false;
        }
        QFile::setPermissions(tmpDeb,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner |
            QFileDevice::ReadGroup | QFileDevice::ReadOther);

        auto runSudo = [&](const QStringList& cmdArgs, int timeoutMs, QString& outLog) -> bool {
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            QStringList args;
            if (!sudoPassword.isEmpty()) args << "-S";
            else args << "-n";
            args << "env" << "DEBIAN_FRONTEND=noninteractive";
            args << cmdArgs;
            p.start("sudo", args);
            if (!p.waitForStarted(4000)) {
                outLog = "Failed to start sudo.";
                return false;
            }
            if (!sudoPassword.isEmpty()) {
                p.write((sudoPassword + "\n").toUtf8());
                p.closeWriteChannel();
            }
            if (!p.waitForFinished(timeoutMs)) {
                p.kill();
                outLog = "Package installation timed out.";
                return false;
            }
            outLog = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
            return (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
        };

        QString log;
        bool ok = runSudo({"apt-get", "install", "-y", "--allow-downgrades", tmpDeb}, 180000, log);
        if (!ok) {
            QString updLog;
            runSudo({"apt-get", "update"}, 90000, updLog);
            ok = runSudo({"apt-get", "install", "-y", "--allow-downgrades", tmpDeb}, 180000, log);
        }
        QFile::remove(tmpDeb);

        if (!ok) {
            QStringList tail = log.split('\n', Qt::SkipEmptyParts);
            QString summary = tail.size() > 6 ? tail.mid(tail.size() - 6).join("\n") : log;
            if (err) *err = "APT installation failed:\n" + summary.left(340);
            return false;
        }
        return true;
    }

    static QVector<LinuxAppManifest> scanInstalled(const QString& appsRootDir) {
        QVector<LinuxAppManifest> list;
        QDir linuxRoot(QDir(appsRootDir).filePath("linux"));
        if (!linuxRoot.exists()) return list;

        for (const QFileInfo& dirInfo : linuxRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QFile f(QDir(dirInfo.absoluteFilePath()).filePath("linux_app.json"));
            if (!f.open(QIODevice::ReadOnly)) continue;
            QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
            LinuxAppManifest m;
            m.id         = obj.value("id").toString();
            m.name       = obj.value("name").toString();
            m.version    = obj.value("version").toString();
            m.category   = obj.value("category").toString("Utilities");
            m.type       = obj.value("type").toString("appimage");
            m.appDir     = obj.value("appDir").toString();
            m.execRel    = obj.value("execRel").toString();
            m.iconPath   = obj.value("iconPath").toString();
            m.iconCode   = obj.value("iconCode").toString();
            m.iconColor  = obj.value("iconColor").toString("#f97316");
            m.installDir = dirInfo.absoluteFilePath();
            if (!m.id.isEmpty() && !m.appDir.isEmpty() && !m.execRel.isEmpty() && QDir(m.appDir).exists()) {
                if (!QFileInfo::exists(QDir(m.appDir).filePath(".symlinks_repaired"))) {
                    repairSquashFsSymlinks(m.appDir);
                }
                list.push_back(m);
            }
        }
        std::sort(list.begin(), list.end(), [](const LinuxAppManifest& a, const LinuxAppManifest& b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
        return list;
    }

    static void uninstallApp(const LinuxAppManifest& m) {
        if (!m.installDir.isEmpty()) QDir(m.installDir).removeRecursively();
        if (!m.id.isEmpty()) {
            QDir(QDir(OSPath::sandboxRoot()).filePath(".appdata/" + m.id)).removeRecursively();
        }
    }
};

class InstallerWidget : public QWidget {
public:
    struct Hooks {
        std::function<OSTheme()> getTheme;
        std::function<QString()> getAppsDir;
        std::function<QVector<TAppManifest>()> getInstalledTApps;
        std::function<QVector<LinuxAppManifest>()> getInstalledLinuxApps;
        std::function<QVector<AppSpec>()> getInstalledPlugins;
        std::function<bool(const QString& appId)> isPinnedToDesktop;
        std::function<void(const QString& appId, bool pinned)> setPinnedToDesktop;
        std::function<void()> onAppsChanged;
        std::function<void(const QString& appId)> onLaunchAppId;
    };

    InstallerWidget(OSWindow* win, Hooks hooks, const QString& initialPackagePath = "")
        : QWidget(win->contentWidget()), m_hooks(std::move(hooks)) {
        setAutoFillBackground(false);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        
        m_topBar = new QFrame(this);
        auto* tb = new QHBoxLayout(m_topBar);
        tb->setContentsMargins(16, 10, 16, 10);
        tb->setSpacing(6);

        auto* title = new QLabel("T OS Installer", m_topBar);
        m_titleLbl = title;
        tb->addWidget(title);
        tb->addStretch();

        m_stack = new QStackedWidget(this);
        m_stack->setStyleSheet("QStackedWidget { background: transparent; }");

        auto addTab = [&](const QString& label, QWidget* page) {
            page->setStyleSheet("background: transparent;");
            int idx = m_stack->addWidget(page);
            auto* b = new QPushButton(label, m_topBar);
            b->setCursor(Qt::PointingHandCursor);
            m_tabBtns.push_back(b);
            connect(b, &QPushButton::clicked, this, [this, idx]() {
                m_stack->setCurrentIndex(idx);
                if (idx == 2) refreshInstalledList();
                if (idx == 3) refreshDiskList();
                updateTabStyles(m_hooks.getTheme());
            });
            tb->addWidget(b);
        };

        addTab("Install Package", buildInstallPage());
        addTab("Package App (.tapp)", buildPackagerPage());
        addTab("Installed", buildInstalledPage());
        addTab("Install to Disk", buildDiskInstallPage());

        root->addWidget(m_topBar);
        root->addWidget(m_stack, 1);

        applyTheme(m_hooks.getTheme());
        refreshInstalledList();

        if (!initialPackagePath.isEmpty()) {
            loadPackageForInstall(initialPackagePath);
        }
    }

    void applyTheme(const OSTheme& theme) {
        QString barBg = theme.darkMode ? "#121216" : "#f4f4f5";
        m_topBar->setStyleSheet(QString("background: %1; border-bottom: 1px solid %2;")
            .arg(barBg, theme.borderHex()));
        m_titleLbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 700; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(13)));

        for (QFrame* box : m_boxes) {
            box->setStyleSheet(QString("QFrame#InstBox { background: %1; border: 1px solid %2; border-radius: 9px; }")
                .arg(theme.surfaceCard(), theme.borderHex()));
        }
        for (QLabel* l : m_primaryLbls) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(12)));
        }
        for (QLabel* l : m_mutedLbls) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(11)));
        }

        QString inpStyle = OSStyle::combo(theme, theme.scaledFont(11));
        for (QWidget* w : m_inputs) w->setStyleSheet(inpStyle);

        QString priStyle = OSStyle::btn(theme, true, 7, 14, theme.scaledFont(11));
        for (QPushButton* b : m_primaryBtns) b->setStyleSheet(priStyle);

        QString secStyle = OSStyle::btn(theme, false, 7, 12, theme.scaledFont(11));
        for (QPushButton* b : m_secBtns) b->setStyleSheet(secStyle);

        if (m_pinCheck) {
            m_pinCheck->setStyleSheet(QString("QCheckBox { color: %1; font-size: %2px; spacing: 8px; background: transparent; }")
                .arg(theme.textPrimary()).arg(theme.scaledFont(11)));
        }

        if (m_diskLog) {
            m_diskLog->setStyleSheet(QString(
                "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
                "font-family: 'DejaVu Sans Mono', monospace; font-size: 11px; padding: 8px; }")
                .arg(theme.darkMode ? "#0d0d11" : "#f8fafc", theme.textPrimary(), theme.borderHex()));
        }
        if (m_diskProg) {
            m_diskProg->setStyleSheet(QString(
                "QProgressBar { background: %1; border: none; border-radius: 4px; }"
                "QProgressBar::chunk { background: %2; border-radius: 4px; }")
                .arg(theme.darkMode ? "#27272a" : "#e4e4e7", theme.effectiveAccent()));
        }

        updateTabStyles(theme);
        refreshInstalledList();
    }

private:
    Hooks m_hooks;
    QFrame* m_topBar = nullptr;
    QLabel* m_titleLbl = nullptr;
    QStackedWidget* m_stack = nullptr;
    QVector<QPushButton*> m_tabBtns;
    QVector<QFrame*> m_boxes;
    QVector<QLabel*> m_primaryLbls;
    QVector<QLabel*> m_mutedLbls;
    QVector<QWidget*> m_inputs;
    QVector<QPushButton*> m_primaryBtns;
    QVector<QPushButton*> m_secBtns;

    
    QString m_selectedPkgPath;
    bool m_selectedIsSo = false;
    bool m_selectedIsAppImage = false;
    bool m_selectedIsDeb = false;
    bool m_selectedValid = false;
    TAppManifest m_inspectedManifest;
    QLabel* m_pkgPathLbl = nullptr;
    QLabel* m_verifyBadge = nullptr;
    QLabel* m_verifyDetails = nullptr;
    QCheckBox* m_pinCheck = nullptr;
    QPushButton* m_installNowBtn = nullptr;

    
    QLineEdit* m_entryPathEdit = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_idEdit = nullptr;
    QLineEdit* m_verEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QComboBox* m_catCombo = nullptr;
    QLineEdit* m_codeEdit = nullptr;
    QLineEdit* m_colorEdit = nullptr;
    QLabel* m_pkgStatusLbl = nullptr;

    
    QVBoxLayout* m_installedLayout = nullptr;
    QWidget* m_installedContainer = nullptr;

    
    QComboBox* m_diskModeCombo = nullptr;
    QComboBox* m_diskTargetCombo = nullptr;
    QLineEdit* m_diskUserEdit = nullptr;
    QLineEdit* m_diskPassEdit = nullptr;
    QLineEdit* m_diskHostEdit = nullptr;
    QLabel* m_diskStatusLbl = nullptr;
    QProgressBar* m_diskProg = nullptr;
    QPlainTextEdit* m_diskLog = nullptr;
    QPushButton* m_diskInstallBtn = nullptr;
    QPushButton* m_diskRebootBtn = nullptr;
    QProcess* m_diskProc = nullptr;

    void updateTabStyles(const OSTheme& theme) {
        int cur = m_stack->currentIndex();
        for (int i = 0; i < m_tabBtns.size(); ++i) {
            bool active = (i == cur);
            m_tabBtns[i]->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
                "padding: 5px 12px; font-size: %4px; font-weight: %5; }"
                "QPushButton:hover { border-color: %6; }")
                .arg(active ? theme.effectiveAccent() : "transparent",
                     active ? theme.accentButtonText() : theme.textSecondary(),
                     active ? theme.effectiveAccent() : theme.borderHex())
                .arg(theme.scaledFont(11))
                .arg(active ? "600" : "500")
                .arg(theme.effectiveAccent()));
        }
    }

    QFrame* makeBox(QVBoxLayout* parent) {
        auto* f = new QFrame(this);
        f->setObjectName("InstBox");
        m_boxes.push_back(f);
        auto* l = new QVBoxLayout(f);
        l->setContentsMargins(16, 14, 16, 14);
        l->setSpacing(10);
        parent->addWidget(f);
        return f;
    }

    QWidget* buildInstallPage() {
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(12);

        auto* pickBox = makeBox(lay);
        auto* pl = static_cast<QVBoxLayout*>(pickBox->layout());

        auto* h1 = new QLabel("Install Package (.AppImage, .deb, .tapp, .so)", pickBox);
        m_primaryLbls.push_back(h1);
        pl->addWidget(h1);

        auto* sub = new QLabel("AppImage and .deb packages unpack inside ~/TOS_Space/Apps/linux/ and run isolated from the host.", pickBox);
        sub->setWordWrap(true);
        m_mutedLbls.push_back(sub);
        pl->addWidget(sub);

        auto* row = new QHBoxLayout();
        m_pkgPathLbl = new QLabel("No package selected", pickBox);
        m_mutedLbls.push_back(m_pkgPathLbl);
        auto* browseBtn = new QPushButton("Select Package...", pickBox);
        browseBtn->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(browseBtn);
        connect(browseBtn, &QPushButton::clicked, this, [this]() {
            QString f = pickOpenFile(m_hooks.getTheme(), "Select T OS Package", OSPath::sandboxRoot(),
                                     "Supported Packages (*.AppImage *.appimage *.deb *.tapp *.so)");
            if (!f.isEmpty()) loadPackageForInstall(f);
        });
        row->addWidget(m_pkgPathLbl, 1);
        row->addWidget(browseBtn);
        pl->addLayout(row);

        auto* verBox = makeBox(lay);
        auto* vl = static_cast<QVBoxLayout*>(verBox->layout());

        auto* vrHead = new QHBoxLayout();
        auto* vh = new QLabel("Verification Report", verBox);
        m_primaryLbls.push_back(vh);
        m_verifyBadge = new QLabel("WAITING", verBox);
        m_verifyBadge->setStyleSheet("background: #27272a; color: #a1a1aa; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
        vrHead->addWidget(vh);
        vrHead->addStretch();
        vrHead->addWidget(m_verifyBadge);
        vl->addLayout(vrHead);

        m_verifyDetails = new QLabel("Pick a package file to inspect and install.", verBox);
        m_verifyDetails->setWordWrap(true);
        m_mutedLbls.push_back(m_verifyDetails);
        vl->addWidget(m_verifyDetails);

        m_pinCheck = new QCheckBox("Pin app shortcut to Desktop after installing", verBox);
        m_pinCheck->setChecked(true);
        vl->addWidget(m_pinCheck);

        auto* actRow = new QHBoxLayout();
        actRow->addStretch();
        m_installNowBtn = new QPushButton("Install Application", verBox);
        m_installNowBtn->setCursor(Qt::PointingHandCursor);
        m_installNowBtn->setEnabled(false);
        m_primaryBtns.push_back(m_installNowBtn);
        connect(m_installNowBtn, &QPushButton::clicked, this, &InstallerWidget::performInstall);
        actRow->addWidget(m_installNowBtn);
        vl->addLayout(actRow);

        lay->addStretch();
        return page;
    }

    void loadPackageForInstall(const QString& path) {
        m_selectedPkgPath = path;
        m_selectedValid = false;
        m_selectedIsSo       = path.endsWith(".so", Qt::CaseInsensitive);
        m_selectedIsAppImage = path.endsWith(".appimage", Qt::CaseInsensitive);
        m_selectedIsDeb      = path.endsWith(".deb", Qt::CaseInsensitive);
        QFileInfo fi(path);
        m_pkgPathLbl->setText(fi.fileName());

        if (m_selectedIsAppImage) {
            m_selectedValid = fi.exists() && fi.isFile();
            double mb = fi.size() / (1024.0 * 1024.0);
            m_verifyBadge->setText("APPIMAGE");
            m_verifyBadge->setStyleSheet("background: rgba(249,115,22,45); color: #fdba74; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
            m_verifyDetails->setText(QString(
                "Portable Linux AppImage: %1 (%2 MB)\n"
                "Install Target: ~/TOS_Space/Apps/linux/ (Read-Only in Container)\n"
                "App Data: ~/TOS_Space/.appdata/ (Per-App Isolated Home)\n"
                "Sandbox: Pure-C Namespaces + pivot_root + seccomp-bpf (Zero Host Changes)")
                .arg(fi.fileName()).arg(mb, 0, 'f', 1));
            m_installNowBtn->setEnabled(m_selectedValid);
            return;
        }

        if (m_selectedIsDeb) {
            m_selectedValid = fi.exists() && fi.isFile();
            double mb = fi.size() / (1024.0 * 1024.0);
            bool nativeApt = LinuxAppPackage::canUseNativeApt(m_hooks.getTheme().sandboxMode);
            m_verifyBadge->setText(nativeApt ? "DEBIAN .DEB (APT)" : "DEBIAN .DEB");
            m_verifyBadge->setStyleSheet("background: rgba(14,165,233,45); color: #7dd3fc; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
            m_verifyDetails->setText(nativeApt
                ? QString(
                    "Debian Package: %1 (%2 MB)\n"
                    "Mode: Native APT Install (automatically resolves all dependencies)\n"
                    "Integration: Registers directly in T OS Launcher & Desktop")
                    .arg(fi.fileName()).arg(mb, 0, 'f', 1)
                : QString(
                    "Rootless Debian Package: %1 (%2 MB)\n"
                    "Install Target: ~/TOS_Space/Apps/linux/ (Unpacked via dpkg-deb -x)\n"
                    "Sandbox: Pure-C Namespaces + pivot_root + seccomp-bpf")
                    .arg(fi.fileName()).arg(mb, 0, 'f', 1));
            m_installNowBtn->setEnabled(m_selectedValid);
            return;
        }

        if (m_selectedIsSo) {
            m_selectedValid = fi.exists();
            m_verifyBadge->setText("NATIVE .SO");
            m_verifyBadge->setStyleSheet("background: rgba(139,92,246,45); color: #c4b5fd; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
            m_verifyDetails->setText("Native C++ Qt Plugin: " + fi.fileName() + "\nTarget: ~/TOS_Space/Apps/");
            m_installNowBtn->setEnabled(m_selectedValid);
            return;
        }

        QString err;
        TAppManifest m;
        if (TAppPackage::inspectPackage(path, m, nullptr, &err)) {
            m_inspectedManifest = m;
            m_selectedValid = true;
            m_verifyBadge->setText("VERIFIED");
            m_verifyBadge->setStyleSheet("background: rgba(16,185,129,45); color: #34d399; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
            m_verifyDetails->setText(QString(
                "App Name: %1  (v%2)\n"
                "App ID: %3  |  Category: %4\n"
                "Author: %5  |  Entry: %6\n"
                "SHA-256: %7")
                .arg(m.name, m.version, m.id, m.category, m.author, m.entry, m.sha256.left(32) + "..."));
            m_installNowBtn->setEnabled(true);
        } else {
            m_verifyBadge->setText("REJECTED");
            m_verifyBadge->setStyleSheet("background: rgba(239,68,68,45); color: #f87171; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700;");
            m_verifyDetails->setText("Verification failed:\n" + err);
            m_installNowBtn->setEnabled(false);
        }
    }

    void performInstall() {
        if (!m_selectedValid || m_selectedPkgPath.isEmpty()) return;
        QString appsDir = m_hooks.getAppsDir();

        if (m_selectedIsDeb && LinuxAppPackage::canUseNativeApt(m_hooks.getTheme().sandboxMode)) {
            QString sudoPass;
            if (LinuxAppPackage::sudoNeedsPassword()) {
                bool okPass = false;
                sudoPass = QInputDialog::getText(
                    this, "Administrator Password",
                    "Enter your password to install this .deb package:",
                    QLineEdit::Password, "", &okPass);
                if (!okPass) return;
            }

            m_installNowBtn->setEnabled(false);
            m_installNowBtn->setText("Installing...");
            QApplication::setOverrideCursor(Qt::WaitCursor);
            QApplication::processEvents();

            QString pkgName, desktopId, err;
            bool ok = LinuxAppPackage::installDebNative(m_selectedPkgPath, sudoPass, pkgName, desktopId, &err);

            QApplication::restoreOverrideCursor();
            m_installNowBtn->setText("Install Application");
            m_installNowBtn->setEnabled(true);

            if (!ok) {
                QMessageBox::critical(this, "Install Failed", err);
                return;
            }
            if (m_pinCheck->isChecked() && m_hooks.setPinnedToDesktop) {
                QString pinId = "termux:" + (desktopId.isEmpty() ? pkgName : desktopId);
                m_hooks.setPinnedToDesktop(pinId, true);
            }
            if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
            QMessageBox::information(this, "Package Installed",
                pkgName + " was installed with all dependencies and added to T OS Launcher.");
            refreshInstalledList();
            return;
        }

        if (m_selectedIsAppImage || m_selectedIsDeb) {
            m_installNowBtn->setEnabled(false);
            m_installNowBtn->setText("Extracting...");
            QApplication::setOverrideCursor(Qt::WaitCursor);
            QApplication::processEvents();

            LinuxAppManifest installed;
            QString err;
            bool ok = m_selectedIsAppImage
                ? LinuxAppPackage::installAppImage(m_selectedPkgPath, appsDir, installed, &err)
                : LinuxAppPackage::installDeb(m_selectedPkgPath, appsDir, installed, &err);

            QApplication::restoreOverrideCursor();
            m_installNowBtn->setText("Install Application");
            m_installNowBtn->setEnabled(true);

            if (!ok) {
                QMessageBox::critical(this, "Install Failed", err);
                return;
            }
            QString appId = "linux:" + installed.id;
            if (m_hooks.setPinnedToDesktop) {
                m_hooks.setPinnedToDesktop(appId, m_pinCheck->isChecked());
            }
            if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
            QMessageBox::information(this, "Linux App Installed",
                installed.name + " was installed into ~/TOS_Space/Apps/linux/" + installed.id +
                " and is ready to launch.");
            refreshInstalledList();
            return;
        }

        if (m_selectedIsSo) {
            QFileInfo fi(m_selectedPkgPath);
            QString dest = QDir(appsDir).filePath(fi.fileName());
            if (QFile::exists(dest)) QFile::remove(dest);
            if (!QFile::copy(m_selectedPkgPath, dest)) {
                QMessageBox::critical(this, "Install Failed", "Could not copy .so plugin into ~/TOS_Space/Apps.");
                return;
            }
            if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
            QMessageBox::information(this, "Installed", fi.fileName() + " installed successfully.");
            refreshInstalledList();
            return;
        }

        TAppManifest installed;
        QString err;
        if (!TAppPackage::installPackage(m_selectedPkgPath, appsDir, installed, &err)) {
            QMessageBox::critical(this, "Install Failed", err);
            return;
        }
        QString appId = "tapp:" + installed.id;
        if (m_hooks.setPinnedToDesktop) {
            m_hooks.setPinnedToDesktop(appId, m_pinCheck->isChecked());
        }
        if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
        QMessageBox::information(this, "App Installed",
            installed.name + " (v" + installed.version + ") is verified and installed.");
        refreshInstalledList();
    }

    QWidget* buildPackagerPage() {
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false);

        auto* page = new QWidget(scroll);
        page->setStyleSheet("background: transparent;");
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(20, 16, 20, 16);
        lay->setSpacing(12);

        auto* box = makeBox(lay);
        auto* bl = static_cast<QVBoxLayout*>(box->layout());

        auto* h = new QLabel("Verify & Package a .tos Script into a .tapp App", box);
        m_primaryLbls.push_back(h);
        bl->addWidget(h);

        auto* sub = new QLabel("Select an entry .tos script (with a window declaration) to generate app.tverify and pack into .tapp.", box);
        sub->setWordWrap(true);
        m_mutedLbls.push_back(sub);
        bl->addWidget(sub);

        auto* entryRow = new QHBoxLayout();
        m_entryPathEdit = new QLineEdit(box);
        m_entryPathEdit->setPlaceholderText("Path to main .tos script");
        m_inputs.push_back(m_entryPathEdit);
        auto* pickTos = new QPushButton("Browse .tos...", box);
        pickTos->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(pickTos);
        connect(pickTos, &QPushButton::clicked, this, [this]() {
            QString f = pickOpenFile(m_hooks.getTheme(), "Select Entry .tos Script", OSPath::sandboxRoot(),
                                     "T OS Scripts (*.tos)");
            if (!f.isEmpty()) {
                m_entryPathEdit->setText(f);
                QFileInfo fi(f);
                if (m_nameEdit->text().trimmed().isEmpty()) {
                    QString base = fi.completeBaseName();
                    if (!base.isEmpty()) base[0] = base[0].toUpper();
                    m_nameEdit->setText(base);
                }
                if (m_idEdit->text().trimmed().isEmpty()) {
                    m_idEdit->setText("com.tos." + fi.completeBaseName().toLower());
                }
                if (m_codeEdit->text().trimmed().isEmpty()) {
                    m_codeEdit->setText(fi.completeBaseName().left(3).toUpper());
                }
            }
        });
        entryRow->addWidget(m_entryPathEdit, 1);
        entryRow->addWidget(pickTos);
        bl->addLayout(entryRow);

        auto addField = [&](const QString& label, QWidget* field) {
            auto* r = new QHBoxLayout();
            auto* l = new QLabel(label, box);
            l->setFixedWidth(105);
            m_mutedLbls.push_back(l);
            r->addWidget(l);
            r->addWidget(field, 1);
            bl->addLayout(r);
        };

        m_nameEdit = new QLineEdit(box);   m_nameEdit->setPlaceholderText("App name");
        m_idEdit   = new QLineEdit(box);   m_idEdit->setPlaceholderText("com.tos.app");
        m_verEdit  = new QLineEdit("1.0.0", box);
        m_authorEdit = new QLineEdit(qEnvironmentVariable("USER", "user"), box);
        m_catCombo = new QComboBox(box);
        m_catCombo->addItems({"Utilities", "Development", "Internet", "Multimedia", "System", "Games", "Office"});
        m_codeEdit = new QLineEdit(box);   m_codeEdit->setPlaceholderText("APP (max 4 chars)");
        m_colorEdit = new QLineEdit("#10b981", box);

        for (QWidget* w : QList<QWidget*>{m_nameEdit, m_idEdit, m_verEdit, m_authorEdit, m_catCombo, m_codeEdit, m_colorEdit}) {
            m_inputs.push_back(w);
        }

        addField("App Name", m_nameEdit);
        addField("App ID", m_idEdit);
        addField("Version", m_verEdit);
        addField("Author", m_authorEdit);
        addField("Category", m_catCombo);
        addField("Icon Badge", m_codeEdit);

        auto* colRow = new QHBoxLayout();
        auto* cl = new QLabel("Icon Color", box);
        cl->setFixedWidth(105);
        m_mutedLbls.push_back(cl);
        auto* pickCol = new QPushButton("Pick...", box);
        pickCol->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(pickCol);
        connect(pickCol, &QPushButton::clicked, this, [this]() {
            QColor c = QColorDialog::getColor(QColor(m_colorEdit->text()), this, "App Badge Color");
            if (c.isValid()) m_colorEdit->setText(c.name());
        });
        colRow->addWidget(cl);
        colRow->addWidget(m_colorEdit, 1);
        colRow->addWidget(pickCol);
        bl->addLayout(colRow);

        m_pkgStatusLbl = new QLabel("Ready to verify and build.", box);
        m_pkgStatusLbl->setWordWrap(true);
        m_mutedLbls.push_back(m_pkgStatusLbl);
        bl->addWidget(m_pkgStatusLbl);

        auto* btnRow = new QHBoxLayout();
        auto* btnVerify = new QPushButton("1. Create app.tverify", box);
        auto* btnBuild  = new QPushButton("2. Compress to .tapp", box);
        auto* btnBoth   = new QPushButton("Build & Install Now", box);
        for (auto* b : {btnVerify, btnBuild, btnBoth}) b->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(btnVerify);
        m_secBtns.push_back(btnBuild);
        m_primaryBtns.push_back(btnBoth);

        auto gatherManifest = [&]() {
            TAppManifest m;
            m.name = m_nameEdit->text().trimmed();
            m.id = m_idEdit->text().trimmed();
            m.version = m_verEdit->text().trimmed();
            m.author = m_authorEdit->text().trimmed();
            m.category = m_catCombo->currentText();
            m.iconCode = m_codeEdit->text().trimmed();
            m.iconColor = m_colorEdit->text().trimmed();
            return m;
        };

        connect(btnVerify, &QPushButton::clicked, this, [this, gatherManifest]() {
            TAppManifest m = gatherManifest();
            QString err;
            if (TAppPackage::createVerifyFile(m_entryPathEdit->text().trimmed(), m, &err)) {
                m_pkgStatusLbl->setText("Created app.tverify (SHA-256: " + m.sha256.left(20) + "...)");
            } else {
                m_pkgStatusLbl->setText("Error: " + err);
            }
        });

        connect(btnBuild, &QPushButton::clicked, this, [this, gatherManifest]() {
            QString entry = m_entryPathEdit->text().trimmed();
            QFileInfo fi(entry);
            if (!fi.exists()) { m_pkgStatusLbl->setText("Select an existing .tos file first."); return; }

            TAppManifest m = gatherManifest();
            QString err;
            if (!TAppPackage::createVerifyFile(entry, m, &err)) {
                m_pkgStatusLbl->setText("Verification failed: " + err);
                return;
            }
            QString outPath = QDir(fi.absolutePath()).filePath(TAppPackage::sanitizeId(m.name) + ".tapp");
            if (TAppPackage::buildPackage(fi.absolutePath(), outPath, &m, &err)) {
                m_pkgStatusLbl->setText("Built compressed package: " + outPath);
            } else {
                m_pkgStatusLbl->setText("Build failed: " + err);
            }
        });

        connect(btnBoth, &QPushButton::clicked, this, [this, gatherManifest]() {
            QString entry = m_entryPathEdit->text().trimmed();
            QFileInfo fi(entry);
            if (!fi.exists()) { m_pkgStatusLbl->setText("Select an existing .tos file first."); return; }

            TAppManifest m = gatherManifest();
            QString err;
            if (!TAppPackage::createVerifyFile(entry, m, &err)) {
                m_pkgStatusLbl->setText("Verification failed: " + err);
                return;
            }
            QString outPath = QDir(fi.absolutePath()).filePath(TAppPackage::sanitizeId(m.name) + ".tapp");
            if (!TAppPackage::buildPackage(fi.absolutePath(), outPath, &m, &err)) {
                m_pkgStatusLbl->setText("Build failed: " + err);
                return;
            }
            TAppManifest installed;
            if (!TAppPackage::installPackage(outPath, m_hooks.getAppsDir(), installed, &err)) {
                m_pkgStatusLbl->setText("Install failed: " + err);
                return;
            }
            if (m_hooks.setPinnedToDesktop) m_hooks.setPinnedToDesktop("tapp:" + installed.id, true);
            if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
            refreshInstalledList();
            m_pkgStatusLbl->setText("Built, verified & installed '" + installed.name + "' to Desktop and Launcher!");
        });

        btnRow->addWidget(btnVerify);
        btnRow->addWidget(btnBuild);
        btnRow->addStretch();
        btnRow->addWidget(btnBoth);
        bl->addLayout(btnRow);

        lay->addStretch();
        scroll->setWidget(page);
        return scroll;
    }

    QWidget* buildInstalledPage() {
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false);

        m_installedContainer = new QWidget(scroll);
        m_installedContainer->setStyleSheet("background: transparent;");
        m_installedLayout = new QVBoxLayout(m_installedContainer);
        m_installedLayout->setContentsMargins(20, 16, 20, 16);
        m_installedLayout->setSpacing(8);

        scroll->setWidget(m_installedContainer);
        return scroll;
    }

    void refreshInstalledList() {
        if (!m_installedLayout) return;
        QLayoutItem* item;
        while ((item = m_installedLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        OSTheme theme = m_hooks.getTheme();
        auto linuxApps = m_hooks.getInstalledLinuxApps ? m_hooks.getInstalledLinuxApps() : QVector<LinuxAppManifest>{};
        auto tapps = m_hooks.getInstalledTApps ? m_hooks.getInstalledTApps() : QVector<TAppManifest>{};
        auto plugins = m_hooks.getInstalledPlugins ? m_hooks.getInstalledPlugins() : QVector<AppSpec>{};

        if (linuxApps.isEmpty() && tapps.isEmpty() && plugins.isEmpty()) {
            auto* empty = new QLabel("No .AppImage, .deb, .tapp, or .so apps installed yet.\nUse 'Install Package' to add a Linux or T OS application.", m_installedContainer);
            empty->setAlignment(Qt::AlignCenter);
            empty->setStyleSheet(QString("color: %1; padding: 36px; font-size: %2px; background: transparent;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(12)));
            m_installedLayout->addWidget(empty);
            m_installedLayout->addStretch();
            return;
        }

        auto addRow = [&](const QString& appId, const QString& title, const QString& subtitle,
                          const QString& badge, const QString& badgeCol, std::function<void()> onUninstall) {
            auto* rowFrame = new QFrame(m_installedContainer);
            rowFrame->setStyleSheet(QString("QFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
                .arg(theme.surfaceCard(), theme.borderHex()));
            auto* rl = new QHBoxLayout(rowFrame);
            rl->setContentsMargins(12, 10, 12, 10);
            rl->setSpacing(10);

            auto* bLbl = new QLabel(badge, rowFrame);
            bLbl->setFixedSize(36, 28);
            bLbl->setAlignment(Qt::AlignCenter);
            bLbl->setStyleSheet(QString("background: %1; color: #ffffff; border-radius: 6px; font-size: 10px; font-weight: 700; border: none;")
                .arg(badgeCol.isEmpty() ? "#10b981" : badgeCol));

            auto* infoCol = new QVBoxLayout();
            infoCol->setSpacing(2);
            auto* tLbl = new QLabel(title, rowFrame);
            tLbl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent; border: none;").arg(theme.textPrimary()));
            auto* sLbl = new QLabel(subtitle, rowFrame);
            sLbl->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent; border: none;").arg(theme.textSecondary()));
            infoCol->addWidget(tLbl);
            infoCol->addWidget(sLbl);

            QString btnCss = QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 5px 10px; font-size: 11px; }"
                "QPushButton:hover { border-color: %4; }")
                .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex(), theme.effectiveAccent());

            auto* btnLaunch = new QPushButton("Open", rowFrame);
            btnLaunch->setCursor(Qt::PointingHandCursor);
            btnLaunch->setStyleSheet(btnCss);
            connect(btnLaunch, &QPushButton::clicked, this, [this, appId]() {
                if (m_hooks.onLaunchAppId) m_hooks.onLaunchAppId(appId);
            });

            bool pinned = m_hooks.isPinnedToDesktop ? m_hooks.isPinnedToDesktop(appId) : false;
            auto* btnPin = new QPushButton(pinned ? "Unpin Desktop" : "Pin Desktop", rowFrame);
            btnPin->setCursor(Qt::PointingHandCursor);
            btnPin->setStyleSheet(btnCss);
            connect(btnPin, &QPushButton::clicked, this, [this, appId, pinned]() {
                if (m_hooks.setPinnedToDesktop) m_hooks.setPinnedToDesktop(appId, !pinned);
                if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
                refreshInstalledList();
            });

            auto* btnRem = new QPushButton("Uninstall", rowFrame);
            btnRem->setCursor(Qt::PointingHandCursor);
            btnRem->setStyleSheet("QPushButton { background: rgba(127,29,29,110); color: #fca5a5; border: 1px solid #991b1b; border-radius: 6px; padding: 5px 10px; font-size: 11px; }"
                                  "QPushButton:hover { background: #7f1d1d; }");
            connect(btnRem, &QPushButton::clicked, this, [this, onUninstall]() {
                onUninstall();
                if (m_hooks.onAppsChanged) m_hooks.onAppsChanged();
                refreshInstalledList();
            });

            rl->addWidget(bLbl);
            rl->addLayout(infoCol, 1);
            rl->addWidget(btnLaunch);
            rl->addWidget(btnPin);
            rl->addWidget(btnRem);
            m_installedLayout->addWidget(rowFrame);
        };

        for (const auto& m : linuxApps) {
            QString appId = "linux:" + m.id;
            QString typeTag = (m.type == "deb") ? "Sandboxed .deb" : "Sandboxed AppImage";
            addRow(appId, m.name,
                   QString("%1  ·  %2  ·  %3").arg(typeTag, m.category, m.id),
                   m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                   m.iconColor.isEmpty() ? "#f97316" : m.iconColor,
                   [this, m, appId]() {
                       LinuxAppPackage::uninstallApp(m);
                       if (m_hooks.setPinnedToDesktop) m_hooks.setPinnedToDesktop(appId, false);
                   });
        }

        for (const auto& m : tapps) {
            QString appId = "tapp:" + m.id;
            addRow(appId, m.name + "  v" + m.version,
                   QString("Verified .tapp  ·  %1  ·  %2").arg(m.category, m.id),
                   m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                   m.iconColor,
                   [this, dir = m.installDir, appId]() {
                       QDir(dir).removeRecursively();
                       if (m_hooks.setPinnedToDesktop) m_hooks.setPinnedToDesktop(appId, false);
                   });
        }

        for (const auto& p : plugins) {
            addRow(p.id, p.name, "Native C++ Plugin (.so)  ·  " + p.id, p.icon, "#8b5cf6",
                   [this, p]() {
                       QMessageBox::information(this, "Native Plugin",
                           "Remove the .so file from ~/TOS_Space/Apps/ and restart T OS to unload native C++ plugins.");
                   });
        }

        m_installedLayout->addStretch();
    }

    static bool isDiskInstallAvailable() {
        return qEnvironmentVariableIntValue("TOS_STANDALONE") == 1 &&
               QFileInfo("/usr/local/sbin/tos-install-disk").isExecutable();
    }

    QWidget* buildDiskInstallPage() {
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false);

        auto* page = new QWidget(scroll);
        page->setStyleSheet("background: transparent;");
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(20, 16, 20, 16);
        lay->setSpacing(12);

        auto* box = makeBox(lay);
        auto* bl = static_cast<QVBoxLayout*>(box->layout());

        auto* h = new QLabel("Install T OS to Disk", box);
        m_primaryLbls.push_back(h);
        bl->addWidget(h);

        auto* sub = new QLabel(
            "Install T OS onto a disk or partition with GRUB and a local user account.",
            box);
        sub->setWordWrap(true);
        m_mutedLbls.push_back(sub);
        bl->addWidget(sub);

        auto addRow = [&](const QString& label, QWidget* w, QWidget* extra = nullptr) {
            auto* r = new QHBoxLayout();
            auto* l = new QLabel(label, box);
            l->setFixedWidth(120);
            m_mutedLbls.push_back(l);
            r->addWidget(l);
            r->addWidget(w, 1);
            if (extra) r->addWidget(extra);
            bl->addLayout(r);
        };

        m_diskModeCombo = new QComboBox(box);
        m_diskModeCombo->addItem("Erase Entire Disk (GPT + EFI + GRUB)", "disk");
        m_diskModeCombo->addItem("Install to Specific Partition (Dual-Boot)", "partition");
        m_inputs.push_back(m_diskModeCombo);
        connect(m_diskModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
            refreshDiskList();
        });
        addRow("Install Mode", m_diskModeCombo);

        m_diskTargetCombo = new QComboBox(box);
        m_inputs.push_back(m_diskTargetCombo);
        auto* btnRefDisks = new QPushButton("Refresh", box);
        btnRefDisks->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(btnRefDisks);
        connect(btnRefDisks, &QPushButton::clicked, this, &InstallerWidget::refreshDiskList);
        addRow("Target Drive", m_diskTargetCombo, btnRefDisks);

        m_diskUserEdit = new QLineEdit("tos", box);
        m_diskUserEdit->setPlaceholderText("Username");
        m_diskPassEdit = new QLineEdit("tos", box);
        m_diskPassEdit->setEchoMode(QLineEdit::Password);
        m_diskPassEdit->setPlaceholderText("Login & sudo password");
        m_diskHostEdit = new QLineEdit("tos", box);
        m_diskHostEdit->setPlaceholderText("Hostname");

        for (QWidget* w : QList<QWidget*>{m_diskUserEdit, m_diskPassEdit, m_diskHostEdit}) {
            m_inputs.push_back(w);
        }
        addRow("Username", m_diskUserEdit);
        addRow("Password", m_diskPassEdit);
        addRow("Hostname", m_diskHostEdit);

        m_diskStatusLbl = new QLabel("", box);
        m_diskStatusLbl->setWordWrap(true);
        m_mutedLbls.push_back(m_diskStatusLbl);
        bl->addWidget(m_diskStatusLbl);

        m_diskProg = new QProgressBar(box);
        m_diskProg->setRange(0, 100);
        m_diskProg->setValue(0);
        m_diskProg->setTextVisible(false);
        m_diskProg->setFixedHeight(7);
        bl->addWidget(m_diskProg);

        m_diskLog = new QPlainTextEdit(box);
        m_diskLog->setReadOnly(true);
        m_diskLog->setMinimumHeight(130);
        m_diskLog->setPlaceholderText("Installation progress and GRUB output will appear here...");
        bl->addWidget(m_diskLog);

        auto* actRow = new QHBoxLayout();
        actRow->addStretch();

        m_diskRebootBtn = new QPushButton("Reboot into T OS", box);
        m_diskRebootBtn->setCursor(Qt::PointingHandCursor);
        m_secBtns.push_back(m_diskRebootBtn);
        m_diskRebootBtn->hide();
        connect(m_diskRebootBtn, &QPushButton::clicked, this, []() {
            if (!QProcess::startDetached("systemctl", {"reboot"})) {
                QProcess::startDetached("reboot", {});
            }
        });

        m_diskInstallBtn = new QPushButton("Install T OS to Disk", box);
        m_diskInstallBtn->setCursor(Qt::PointingHandCursor);
        m_primaryBtns.push_back(m_diskInstallBtn);
        connect(m_diskInstallBtn, &QPushButton::clicked, this, &InstallerWidget::startDiskInstall);

        actRow->addWidget(m_diskRebootBtn);
        actRow->addWidget(m_diskInstallBtn);
        bl->addLayout(actRow);

        lay->addStretch();
        scroll->setWidget(page);
        refreshDiskList();
        return scroll;
    }

    void refreshDiskList() {
        if (!m_diskTargetCombo || !m_diskModeCombo) return;
        m_diskTargetCombo->clear();

        const bool avail = isDiskInstallAvailable();
        const QString mode = m_diskModeCombo->currentData().toString();

        QProcess p;
        if (mode == "partition") {
            p.start("lsblk", {"-npo", "PATH,TYPE,SIZE,FSTYPE,MOUNTPOINT"});
        } else {
            p.start("lsblk", {"-dnpo", "PATH,TYPE,SIZE,MODEL"});
        }

        if (p.waitForFinished(1200)) {
            const QString out = QString::fromUtf8(p.readAllStandardOutput());
            for (const QString& raw : out.split('\n', Qt::SkipEmptyParts)) {
                QString line = raw.trimmed();
                if (line.isEmpty()) continue;
                QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() < 3) continue;
                QString dev  = parts[0];
                QString type = parts[1];
                if (dev.contains("/loop") || dev.contains("/ram") || dev.contains("/zram") || dev.contains("/sr")) continue;
                if (mode == "disk" && type != "disk") continue;
                if (mode == "partition" && type != "part") continue;

                QString label = QString("%1  (%2)").arg(dev, parts.mid(2).join(' '));
                m_diskTargetCombo->addItem(label, dev);
            }
        }

        if (m_diskTargetCombo->count() == 0) {
            m_diskTargetCombo->addItem("No suitable target drives found", "");
        }

        if (!avail) {
            m_diskInstallBtn->setEnabled(false);
            m_diskStatusLbl->setText(
                "Disk install is only enabled when booted from the T OS Live ISO.");
        } else {
            m_diskInstallBtn->setEnabled(m_diskTargetCombo->currentData().toString().startsWith("/dev/"));
            m_diskStatusLbl->setText(mode == "disk"
                ? "WARNING: 'Erase Entire Disk' wipes all partitions on the selected drive and installs GPT + UEFI/BIOS GRUB."
                : "WARNING: The selected partition will be formatted as ext4. Existing EFI partition on the same disk is detected automatically.");
        }
    }

    void startDiskInstall() {
        if (!isDiskInstallAvailable()) return;
        if (m_diskProc && m_diskProc->state() != QProcess::NotRunning) return;

        const QString mode   = m_diskModeCombo->currentData().toString();
        const QString target = m_diskTargetCombo->currentData().toString();
        const QString user   = m_diskUserEdit->text().trimmed();
        const QString pass   = m_diskPassEdit->text();
        const QString host   = m_diskHostEdit->text().trimmed();

        if (!target.startsWith("/dev/")) {
            QMessageBox::warning(this, "Install to Disk", "Select a valid target drive or partition first.");
            return;
        }
        if (user.isEmpty() || pass.isEmpty() || host.isEmpty()) {
            QMessageBox::warning(this, "Install to Disk", "Username, password, and hostname are all required.");
            return;
        }

        QString warnMsg = (mode == "disk")
            ? QString("ALL DATA on %1 will be permanently ERASED and replaced with T OS.\n\nContinue?").arg(target)
            : QString("Partition %1 will be formatted as ext4 and T OS will be installed onto it.\n\nContinue?").arg(target);
        if (QMessageBox::warning(this, "Confirm Disk Installation", warnMsg,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }

        m_diskLog->clear();
        m_diskProg->setValue(2);
        m_diskRebootBtn->hide();
        m_diskInstallBtn->setEnabled(false);
        m_diskInstallBtn->setText("Installing...");
        m_diskStatusLbl->setText("Installing T OS to " + target + "...");

        m_diskProc = new QProcess(this);
        m_diskProc->setProcessChannelMode(QProcess::MergedChannels);

        connect(m_diskProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_diskProc) return;
            QString chunk = QString::fromUtf8(m_diskProc->readAllStandardOutput());
            m_diskLog->appendPlainText(chunk.trimmed());
            static const QRegularExpression progRe("\\[PROGRESS:(\\d+)\\]");
            auto it = progRe.globalMatch(chunk);
            while (it.hasNext()) {
                int pct = it.next().captured(1).toInt();
                m_diskProg->setValue(qBound(0, pct, 100));
            }
        });

        connect(m_diskProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this, target](int code, QProcess::ExitStatus st) {
            m_diskInstallBtn->setText("Install T OS to Disk");
            m_diskInstallBtn->setEnabled(true);
            if (st == QProcess::NormalExit && code == 0) {
                m_diskProg->setValue(100);
                m_diskStatusLbl->setText("T OS installed successfully on " + target + "! Remove the ISO/USB and reboot.");
                m_diskRebootBtn->show();
            } else {
                m_diskStatusLbl->setText(QString("Installation failed (exit code %1). Check the log above.").arg(code));
            }
            if (m_diskProc) {
                m_diskProc->deleteLater();
                m_diskProc = nullptr;
            }
        });

        QStringList args = {
            "/usr/local/sbin/tos-install-disk",
            "--mode", mode,
            "--target", target,
            "--user", user,
            "--password", pass,
            "--hostname", host
        };
        m_diskProc->start("sudo", args);
    }
};
