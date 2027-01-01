#pragma once
#if !defined(RHINE_COMMUNITY_MUSICKIT_JS) || defined(RHINE_MUSICKIT) || defined(RHINE_APP_STORE)
#error "The web player is only available to the community playback service"
#endif

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <functional>

// 句点不在插件 ID 的合法字符集中。内置 Web 来源与商店版、插件有各自的路由和存储键。
class WebMusic final : public QObject {
  public:
    static inline const QString Id = QStringLiteral("apple.web");
    static QJsonObject descriptor();
#ifdef Q_OS_MACOS
    static void prepareLoginWindow();
#endif
    static QString catalogQuality(const QJsonObject &song);
    // 资料库详情使用原标识，收藏只接受目录标识。
    static QJsonValue favoriteId(const QJsonObject &item) {
        if ((item["kind"] == "album" || item["kind"] == "playlist") &&
            item["id"].toString().startsWith("library-")) {
            return item["catalogId"];
        }
        return item["id"];
    }
    static QString executable();
    using Reply = std::function<void(QJsonObject, QString)>;

    WebMusic(QString program, QString savedProfile, std::function<void()> changed);
    ~WebMusic() override;
    void request(const QString &operation, const QJsonArray &arguments, Reply reply);
    void control(QString action, double value = 0);
    void cancelLogin();
    void logout();
    QString verifiedProfile() const {
        return m_authorized ? m_profile : QString();
    }
    void onRevoked(std::function<void()> handler) {
        m_revoked = std::move(handler);
    }
    bool authorized() const {
        return m_authorized;
    }
    QVariantMap state() const {
        return m_state;
    }

  private:
    struct Request {
        QString operation;
        qint64 generation;
        Reply reply;
        QTimer *timeout;
        QByteArray partial;
        QJsonArray arguments;
    };
    void start();
    void send(const QString &operation, const QJsonArray &arguments, Reply reply = {});
    void readFrames();
    void receive(const QJsonObject &frame);
    void updateState(const QJsonObject &frame);
    void finish(qint64 id, const QJsonObject &result, const QString &error = {});
    void terminate(const QString &error, const QString &playbackError = {});
    void invalidatePlayback();
    void stopPlayback();

    QString m_program;
    QString m_profile;
    QString m_songId;
    std::function<void()> m_changed;
    std::function<void()> m_revoked;
    QProcess m_process;
    QHash<qint64, Request> m_pending;
    QByteArray m_buffer;
    QVariantMap m_state;
    qint64 m_serial = 0;
    qint64 m_generation = 0;
    qint64 m_sequence = 0;
    qint64 m_ended = 0;
    bool m_authorized = false;
    bool m_missingSession = false;
    bool m_closing = false;
    bool m_loggingOut = false;
};
