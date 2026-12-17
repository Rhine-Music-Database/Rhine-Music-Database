#pragma once
#include <QJsonObject>
#include <QObject>
#include <QTemporaryDir>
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
    Q_INVOKABLE void install();
    Q_INVOKABLE void decline();
    Q_INVOKABLE bool openModelPage(bool mirror) const;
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

  private:
    void dispatch(const QJsonObject &message);
    void begin();
    bool prepare();
    void report(const QString &stage);
    void fail(const QString &message, bool cancelled = false);
    void finish(const QJsonObject &message);
    void readOutput();
    void discardPublication();
    void launch(const QString &program, const QStringList &arguments, std::function<void(int)> done);
    void extract(const QByteArray &archive, const QJsonObject &package);
    void installedResult(const QString &error);
    std::unique_ptr<QTemporaryDir> m_bundle, m_work;
    std::unique_ptr<QLockFile> m_lock, m_bundleLock;
    QNetworkAccessManager *m_network = nullptr;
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
