#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QUuid>
#include <memory>

namespace WindowsMusic {
// 持久档案沿用旧路径。匿名数据单独存放，只有拿到该实例的锁才能回收。
class Profile {
  public:
    bool open(const QString &root, const QString &id) {
        if (root.isEmpty() || (!id.isEmpty() && !valid(id))) {
            return false;
        }
        const QDir guests(root + "/anonymous");
        if (linked(root) || linked(guests.path()) || !guests.mkpath(".")) {
            return false;
        }
        for (const auto &name : guests.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            if (valid(name)) {
                const auto path = guests.filePath(name);
                QLockFile stale(path + ".lock");
                stale.setStaleLockTime(0);
                if (stale.tryLock()) {
                    removeGuest(path);
                }
            }
        }
        if (!id.isEmpty()) {
            folder = QDir(root).filePath(id);
        } else {
            folder = guests.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
            lease = std::make_unique<QLockFile>(folder + ".lock");
            lease->setStaleLockTime(0);
            QFile marker(folder + ".guest");
            if (!lease->tryLock() || !marker.open(QIODevice::NewOnly | QIODevice::WriteOnly)) {
                return false;
            }
        }
        return !linked(folder) && QDir().mkpath(folder);
    }

    void cleanup() const {
        if (lease) {
            removeGuest(folder);
        }
    }

    bool persistent() const {
        return !lease;
    }

    QString folder;

  private:
    static bool linked(const QString &path) {
        const QFileInfo info(path);
        return info.isSymLink() || info.isJunction();
    }

    static void removeGuest(const QString &path) {
        const auto marker = path + ".guest";
        if (!linked(path) && !linked(marker) && QFileInfo(marker).isFile() &&
            QDir(path).removeRecursively()) {
            QFile::remove(marker);
        }
    }

    static bool valid(const QString &id) {
        const QUuid uuid(id);
        return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
    }
    std::unique_ptr<QLockFile> lease;
};
}
