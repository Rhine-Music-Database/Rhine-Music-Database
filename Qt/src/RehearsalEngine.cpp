#include "RehearsalEngine.h"
#include "RehearsalFiles.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>

using namespace RehearsalFiles;
namespace {
const QString resources = QStringLiteral(":/rehearsal");
QString interpreter() {
    const auto overridePath =
        qEnvironmentVariable("RHINE_ANALYSIS_PYTHON", qEnvironmentVariable("DESKPET_ANALYSIS_PYTHON"));
    if (!overridePath.isEmpty()) {
        QFileInfo exe(overridePath);
        return exe.isAbsolute() && exe.isFile() && exe.isExecutable() ? exe.absoluteFilePath() : QString();
    }
    QFile requirements(resources + "/requirements.txt");
    if (!requirements.open(QIODevice::ReadOnly)) {
        return {};
    }
    auto lf = requirements.readAll().replace("\r\n", "\n");
    auto crlf = QByteArray(lf).replace("\n", "\r\n");
    // Reuse existing environments across old CRLF checkouts and LF releases.
#ifdef Q_OS_WIN
    const auto suffix = QStringLiteral("/Scripts/python.exe");
    std::swap(lf, crlf);
#else
    const auto suffix = QStringLiteral("/bin/python");
#endif
    for (const auto &data : {lf, crlf}) {
        const auto hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(12);
        const auto dir = root() + "/engine-" + QString::fromLatin1(hash);
        const QFileInfo exe(dir + suffix);
        if (QFileInfo(dir + "/ready").isFile() && exe.isFile() && exe.isExecutable()) {
            return exe.absoluteFilePath();
        }
    }
    return {};
}

bool copyResources(const QDir &source, const QString &to) {
    if (!QDir().mkpath(to)) {
        return false;
    }
    for (const auto &file : source.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto path = to + "/" + file.fileName();
        if (file.isDir()) {
            if (!copyResources(QDir(file.filePath()), path)) {
                return false;
            }
        } else if (!QFile::copy(file.filePath(), path)) {
            return false;
        }
    }
    return true;
}

void showFolder(const QString &path) {
    if (QDir::isAbsolutePath(path) && QDir().mkpath(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

QJsonObject packageForHost() {
#if defined(Q_OS_WIN)
    const auto prefix = QStringLiteral("win32-");
#elif defined(Q_OS_MACOS)
    const auto prefix = QStringLiteral("darwin-");
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    const auto prefix = QStringLiteral("linux-");
#else
#error Unsupported rehearsal platform
#endif
    const auto packages = readObject(resources + "/bootstrap.json")["platforms"].toObject();
    return packages[prefix + QSysInfo::buildCpuArchitecture()].toObject();
}

void purgeStaleSessions() {
    const QDir base(root() + "/sessions");
    if (!base.exists() || QFileInfo(base.path()).isSymLink()) {
        return;
    }
    const auto cutoff = QDateTime::currentDateTimeUtc().addDays(-1);
    const QRegularExpression session("^(session-[0-9a-f]{32}|\\.working-[a-zA-Z0-9_-]+)$");
    for (const auto &folder :
         base.entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (!session.match(folder.fileName()).hasMatch() || folder.lastModified() >= cutoff) {
            continue;
        }
        const QFileInfo marker(folder.filePath() + "/.rhine-temporary");
        if (!marker.isSymLink() && marker.isFile() && marker.size() == 0 && marker.lastModified() < cutoff &&
            folder.canonicalFilePath() == base.canonicalPath() + '/' + folder.fileName()) {
            QDir(folder.filePath()).removeRecursively();
        }
    }
}
} // namespace

RehearsalEngine::RehearsalEngine(QObject *parent) : QObject(parent) {
}

RehearsalEngine::~RehearsalEngine() {
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1500);
    }
    if (m_network) {
        for (auto *reply : m_network->findChildren<QNetworkReply *>()) {
            reply->disconnect(this);
        }
    }
}

bool RehearsalEngine::installed() const {
    return !interpreter().isEmpty();
}

void RehearsalEngine::showModels() {
    showFolder(qEnvironmentVariable("POLYTRACK_MODELS", home() + "/.cache/polytrack"));
}

void RehearsalEngine::showCache() {
    showFolder(root() + "/sessions");
}

void RehearsalEngine::submit(const QJsonObject &message) {
#ifdef RHINE_REHEARSAL_TEST
    if (m_testHandler) {
        m_testHandler(message);
        return;
    }
#endif
    // The queue/controller must finish changing ownership before any event is delivered.
    QTimer::singleShot(0, this, [this, message] { dispatch(message); });
}

void RehearsalEngine::dispatch(const QJsonObject &message) {
    const auto job = message["job"].toString();
    if (job.isEmpty()) {
        return;
    }
    if (message["type"] == "analysis.cancel") {
        if (m_pending.value("job").toString() == job) {
            m_pending = {};
        } else if (m_request.value("job") == job) {
            if (m_process && !m_installing) {
                m_cancelled = true;
                m_process->kill();
            } else {
                fail(QStringLiteral("已取消分析"), true);
            }
        }
        return;
    }
    if (message["type"] != "analysis.start" || m_request.value("job") == job) {
        return;
    }
    if (!m_request.isEmpty()) {
        if (m_request.value("options").toObject()["purpose"] == "band" &&
            message["options"].toObject()["purpose"] != "band" && !m_cancelled) {
            dispatch({{"type", "analysis.cancel"}, {"job", m_request.value("job")}});
        }
        if (m_cancelled && m_pending.isEmpty()) {
            m_pending = message;
            return;
        }
        if (!m_request.isEmpty()) {
            emit event(
                {{"type", "analysis.error"}, {"job", job}, {"message", QStringLiteral("正在处理另一首歌")}});
            return;
        }
    }
    m_request = message;
    begin();
}

bool RehearsalEngine::prepare() {
    if (m_bundle) {
        return true;
    }
    if (!QDir().mkpath(root() + "/sessions")) {
        return false;
    }
    auto bundle = std::make_unique<QTemporaryDir>(root() + "/.worker-XXXXXX");
    if (!bundle->isValid() || !copyResources(QDir(resources), bundle->path()) ||
        !QFileInfo::exists(bundle->filePath("worker.py"))) {
        return false;
    }
    m_bundle = std::move(bundle);
    purgeStaleSessions();
    return true;
}

void RehearsalEngine::begin() {
    const auto options = m_request.value("options").toObject();
    const auto purpose = options["purpose"].toString();
    const auto python = interpreter();
    if (m_installing) {
        report(QStringLiteral("正在安装本机分析组件"));
        return;
    }
    if (python.isEmpty()) {
        if (purpose == "band" || options["background"].toBool()) {
            fail(QStringLiteral("请先在播放器排练室安装分析组件"));
            return;
        }
        m_approval = true;
        report(QStringLiteral("请确认安装分析组件"));
        return;
    }
    if (!prepare()) {
        fail(QStringLiteral("无法准备本机分析目录，请检查磁盘空间和写入权限"));
        return;
    }
    m_work = std::make_unique<QTemporaryDir>(root() + "/sessions/.working-XXXXXX");
    QFile marker(m_work->filePath(".rhine-temporary"));
    QFile request(m_work->filePath("request.json"));
    const auto data = QJsonDocument(m_request).toJson(QJsonDocument::Compact);
    if (!m_work->isValid() || !marker.open(QIODevice::WriteOnly) || !request.open(QIODevice::WriteOnly) ||
        request.write(data) != data.size() || !request.flush()) {
        fail(QStringLiteral("无法写入本机分析请求"));
        return;
    }
    marker.close();
    request.close();
    report(QStringLiteral("准备本机分析"));
    launch(python, {"-I", "-X", "utf8", "-u", m_bundle->filePath("worker.py"), request.fileName()},
           [this](int code) {
               if (m_cancelled) {
                   if (!m_result.value("manifest").toString().isEmpty()) {
                       clearTemporary(m_result.value("manifest").toString());
                   }
                   fail(QStringLiteral("已取消分析"), true);
               } else if (!m_result.isEmpty() && (!code || m_result.value("type") == "analysis.error")) {
                   finish(m_result);
               } else {
                   fail(QStringLiteral("本机分析进程退出 · %1")
                            .arg(QString::fromUtf8(m_stderr).trimmed().right(220)));
               }
           });
}

void RehearsalEngine::report(const QString &stage) {
    m_status = stage;
    emit changed();
    if (!m_request.isEmpty()) {
        emit event({{"type", "analysis.progress"},
                    {"job", m_request.value("job")},
                    {"stage", stage},
                    {"progress", 0.}});
    }
}

void RehearsalEngine::fail(const QString &message, bool cancelled) {
    finish({{"type", "analysis.error"},
            {"job", m_request.value("job")},
            {"message", message},
            {"cancelled", cancelled}});
}

void RehearsalEngine::finish(const QJsonObject &message) {
    const auto result = message;
    m_work.reset();
    m_result = {};
    m_request = {};
    m_approval = false;
    m_cancelled = false;
    m_status = result["message"].toString();
    emit changed();
    emit event(result);
    if (!m_pending.isEmpty()) {
        const auto pending = m_pending;
        m_pending = {};
        dispatch(pending);
    }
}

void RehearsalEngine::readOutput() {
    if (m_installing) {
        m_process->readAllStandardOutput();
        return;
    }
    while (m_process->canReadLine()) {
        const auto message = QJsonDocument::fromJson(m_process->readLine()).object();
        if (message["v"].toInt() != 1 || message["job"] != m_request.value("job")) {
            continue;
        }
        if (message["type"] == "analysis.progress" && !m_cancelled) {
            emit event(message);
        } else if (message["type"] == "analysis.ready" || message["type"] == "analysis.error") {
            m_result = message;
        }
    }
}

void RehearsalEngine::launch(const QString &program, const QStringList &arguments,
                             std::function<void(int)> done) {
    m_stderr.clear();
    auto *p = m_process = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("PYTHONPATH");
    env.remove("PYTHONHOME");
    env.remove("VIRTUAL_ENV");
    env.remove("CONDA_PREFIX");
    env.insert("PYTHONUTF8", "1");
    env.insert("UV_PYTHON_INSTALL_DIR", root() + "/python");
    env.insert("UV_PYTHON_INSTALL_BIN", "0");
    if (m_request.value("options").toObject()["purpose"] == "band") {
        env.insert("POLYTRACK_OFFLINE", "1");
    }
    p->setProcessEnvironment(env);
    p->setWorkingDirectory(m_bundle->path());
    auto readErrors = [this, p] { m_stderr = (m_stderr + p->readAllStandardError()).right(4096); };
    connect(p, &QProcess::readyReadStandardError, this, readErrors);
    connect(p, &QProcess::readyReadStandardOutput, this, &RehearsalEngine::readOutput);
    auto finishProcess = [this, p, done, readErrors](int code) {
        if (p != m_process) {
            return;
        }
        readOutput();
        readErrors();
        p->disconnect(this);
        p->deleteLater();
        m_process = nullptr;
        done(code);
    };
    connect(p, &QProcess::errorOccurred, this, [this, p, finishProcess](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_stderr = p->errorString().toUtf8();
            finishProcess(-1);
        }
    });
    connect(p, &QProcess::finished, this, [finishProcess](int code, QProcess::ExitStatus status) {
        finishProcess(status == QProcess::NormalExit ? code : -1);
    });
    p->start(program, arguments);
    p->closeWriteChannel();
}

void RehearsalEngine::decline() {
    if (m_approval) {
        fail(QStringLiteral("未安装分析组件"), true);
    }
}

void RehearsalEngine::install() {
    if (m_installing || m_process) {
        return;
    }
    m_approval = false;
    if (installed()) {
        installedResult({});
        return;
    }
    if (qEnvironmentVariable("POLYTRACK_OFFLINE") == "1") {
        installedResult(QStringLiteral("离线模式下无法安装分析组件"));
        return;
    }
    const auto package = packageForHost();
    if (package.isEmpty() || !prepare()) {
        installedResult(QStringLiteral("无法为此系统准备分析组件"));
        return;
    }
    m_lock = std::make_unique<QLockFile>(root() + "/install.lock");
    if (!m_lock->tryLock()) {
        installedResult(QStringLiteral("另一个播放器正在安装组件，请稍后重试"));
        return;
    }
    m_installing = true;
    report(QStringLiteral("下载并校验分析组件"));
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
    }
    QNetworkRequest request(QUrl(package["url"].toString()));
    request.setTransferTimeout(120000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto *reply = m_network->get(request);
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
        if (received > 64 * 1024 * 1024) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, package] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            installedResult(QStringLiteral("组件下载失败 · ") + reply->errorString());
            return;
        }
        const auto data = reply->readAll();
        if (QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex() !=
            package["sha256"].toString().toLatin1()) {
            installedResult(QStringLiteral("组件校验失败，请重试"));
            return;
        }
        extract(data, package);
    });
}

void RehearsalEngine::extract(const QByteArray &archive, const QJsonObject &package) {
#ifdef Q_OS_WIN
    const auto tar = qEnvironmentVariable("SystemRoot") + "/System32/tar.exe";
#else
    const auto tar = QStringLiteral("/usr/bin/tar");
#endif
    QFile file(m_bundle->filePath("uv.archive"));
    if (!file.open(QIODevice::WriteOnly) || file.write(archive) != archive.size() || !file.flush()) {
        installedResult(QStringLiteral("无法保存安装程序"));
        return;
    }
    file.close();
    const auto exe = package["executable"].toString();
    const auto python = package["python"].toString();
    report(QStringLiteral("准备独立 Python 环境"));
    launch(tar, {"-xf", file.fileName(), exe}, [this, exe, python](int code) {
        const auto uv = m_bundle->filePath(exe);
        if (code || !QFileInfo(uv).isExecutable()) {
            installedResult(QStringLiteral("无法解压分析组件，请检查系统 tar 工具"));
            return;
        }
        report(QStringLiteral("正在安装本机分析组件"));
        launch(uv,
               {"--no-config", "--no-cache", "run", "--no-project", "--managed-python", "--python", python,
                "python", "-I", "-X", "utf8", "-u", m_bundle->filePath("runtime.py"), "--uv", uv},
               [this](int result) {
                   if (result == 0 && installed()) {
                       installedResult({});
                   } else {
                       installedResult(QStringLiteral("安装失败 · ") +
                                       QString::fromUtf8(m_stderr).trimmed().right(220));
                   }
               });
    });
}

void RehearsalEngine::installedResult(const QString &error) {
    m_lock.reset();
    m_installing = false;
    m_status = error;
    emit changed();
    if (!m_request.isEmpty()) {
        if (error.isEmpty()) {
            begin();
        } else {
            fail(error);
        }
    }
}
