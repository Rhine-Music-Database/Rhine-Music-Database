#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QThread>
#include <QVariantMap>
#include <functional>

namespace AppleMusic {
// 外部解析、匹配和去重在专用事件循环中执行。仅由主线程向当前已授权的 SDK 发送目录和写入请求。
class PlaylistImport final : public QObject {
  public:
    using Reply = std::function<void(QJsonObject)>;
    using Dispatch = std::function<void(QString, QJsonArray, Reply)>;
    using Load = std::function<QByteArray(const QNetworkRequest &)>;
    ~PlaylistImport() override;
    void start(QJsonObject options, Dispatch dispatch, Reply update, Load load = {});
    static void recordManualWrite(QVariantMap &report, int sourceIndex, bool fromFailed,
                                  const QString &libraryWarning);
    void cancel();
    bool running() const {
        return m_job != nullptr;
    }

  private:
    QThread m_thread;
    class ImportJob *m_job = nullptr;
    quint64 m_generation = 0;
    Reply m_update;
    QString m_target;
    void release();
};
}
