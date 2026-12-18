#pragma once
#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <memory>

class QProcess;
class QNetworkAccessManager;
class QLockFile;

// Local execution only. A companion connection never owns an analysis job.
class RehearsalEngine final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(bool approvalRequired READ approvalRequired NOTIFY changed)
    Q_PROPERTY(bool installing READ installing NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantMap download READ download NOTIFY downloadChanged)
  public:
    explicit RehearsalEngine(QObject *parent = nullptr);
    ~RehearsalEngine() override;
    void submit(const QJsonObject &message);
    static bool ensurePreview(const QString &manifest, const QString &title);
    bool installed() const;
    bool approvalRequired() const {
        return m_approval;
    }
    bool installing() const {
        return m_installing;
    }
    QString status() const {
        return m_status;
    }
    QVariantMap download() const;
    Q_INVOKABLE void install();
    Q_INVOKABLE void decline();
    Q_INVOKABLE bool openModelTerms(const QString &model) const;
    Q_INVOKABLE void showModels();
    Q_INVOKABLE void showCache();
#ifdef RHINE_REHEARSAL_TEST
    void setTestHandler(std::function<void(QJsonObject)> handler) {
        m_testHandler = std::move(handler);
    }
#endif
  signals:
    void event(const QJsonObject &message);
    void changed();
    void downloadChanged();

  private:
#ifdef RHINE_REHEARSAL_TEST
    friend struct RehearsalTestSource;
#endif
    void dispatch(const QJsonObject &message);
    void begin();
    bool prepare();
    void report(const QString &stage);
    void updateDownload(qint64 received, qint64 total);
    void clearDownload();
    void fail(const QString &message, bool cancelled = false);
    void finish(const QJsonObject &message);
    void readOutput();
    void discardPublication();
    void launch(const QString &program, const QStringList &arguments, std::function<void(int)> done);
    void extract(const QByteArray &archive, const QJsonObject &package);
    void installRuntime(const QString &uv, const QString &python, bool reuseOnly = false);
    void installedResult(const QString &error);
    std::unique_ptr<QTemporaryDir> m_bundle, m_work;
    std::unique_ptr<QLockFile> m_lock, m_bundleLock;
    QNetworkAccessManager *m_network = nullptr;
    QElapsedTimer m_downloadClock;
    QTimer m_downloadTimer;
    struct Sample {
        qint64 ms, bytes;
    };
    QList<Sample> m_samples;
    qint64 m_received = 0, m_total = -1;
    QProcess *m_process = nullptr;
    bool m_installing = false;
    bool m_approval = false;
    bool m_cancelled = false;
    QString m_status;
    QByteArray m_stderr;
    QJsonObject m_request, m_pending, m_result;
#ifdef RHINE_REHEARSAL_TEST
    std::function<void(QJsonObject)> m_testHandler;
#endif
};
