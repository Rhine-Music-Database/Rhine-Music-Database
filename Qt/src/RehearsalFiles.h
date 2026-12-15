#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace RehearsalFiles {
inline QString home() {
#ifdef Q_OS_WIN
    // Qt may use the Windows known folder even when Path.home() uses USERPROFILE.
    const auto profile = qEnvironmentVariable("USERPROFILE");
    if (QDir::isAbsolutePath(profile)) {
        return QDir::cleanPath(profile);
    }
#endif
    return QDir::homePath();
}
inline QString root() {
    return QDir(home()).filePath(".rhine-rehearsal");
}
inline QJsonObject readObject(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}
inline QString manifestPath(const QString &raw) {
    const QFileInfo file(raw);
    const auto path = file.canonicalFilePath();
    const auto base = QDir(root() + "/sessions").canonicalPath();
    if (base.isEmpty() || path.isEmpty() || !path.startsWith(base + "/") || file.isSymLink() ||
        file.fileName() != "manifest.json" ||
        QFileInfo(path).dir().absolutePath().section('/', 0, -2) != base) {
        return {};
    }
    return path;
}
// The playback service may only substitute an audio file produced by a temporary
// continuous session. Never interpret a path or a filename from the manifest.
inline QString continuousFile(const QString &path, const QString &mix) {
    if (mix != "vocals" && mix != "noDrums") {
        return {};
    }
    const QFileInfo file(path);
    const QDir dir = file.dir();
    const auto base = QDir(root() + "/sessions").canonicalPath();
    const QFileInfo marker(dir.filePath(".rhine-temporary"));
    static const QRegularExpression temporary("^session-[0-9a-f]{32}$");
    if (base.isEmpty() || !file.isAbsolute() || file.fileName() != mix + ".wav" ||
        !temporary.match(dir.dirName()).hasMatch() || !marker.isFile() || marker.isSymLink() ||
        !file.isFile() || !file.isReadable() || file.isSymLink() || file.size() <= 44) {
        return {};
    }
    const auto expected = base + '/' + dir.dirName() + '/' + file.fileName();
    return file.canonicalFilePath() == expected && dir.canonicalPath() == base + '/' + dir.dirName()
               ? expected
               : QString();
}

inline void clearTemporary(const QString &file) {
    const auto path = manifestPath(file);
    if (path.isEmpty()) {
        return;
    }
    QDir dir = QFileInfo(path).dir();
    static const QRegularExpression temporary("^session-[0-9a-f]{32}$");
    const QFileInfo marker(dir.filePath(".rhine-temporary"));
    if (temporary.match(dir.dirName()).hasMatch() && marker.isFile() && !marker.isSymLink()) {
        dir.removeRecursively();
    }
}
} // namespace RehearsalFiles
