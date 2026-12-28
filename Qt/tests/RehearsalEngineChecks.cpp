#include "RehearsalEngine.h"
#include "RehearsalFiles.h"
#include <QCoreApplication>
#include <QDesktopServices>
#include <QTimer>
#include <QUrl>
#include <cstdio>

namespace {
const auto session = QStringLiteral("session-123456789abcdef0123456789abcdef0");

class ModelPage : public QObject {
    Q_OBJECT
  public:
    QList<QUrl> urls;
  public slots:
    void openUrl(const QUrl &url) {
        urls.append(url);
    }
};

// Act as the worker so the regression covers real QProcess delivery and cancellation
// without a Python installation, a model download or timing-dependent sleeps.
int worker(const QString &path) {
    const auto job = RehearsalFiles::readObject(path)["job"].toString();
    if (job == "manual") {
        puts(R"({"v":1,"type":"analysis.progress","job":"manual","download":{"received":25,"total":100}})");
        puts(R"({"v":1,"type":"analysis.progress","job":"manual","download":{"received":0,"total":100}})");
        puts(R"({"v":1,"type":"analysis.progress","job":"manual","stage":"separating","progress":0.12})");
        puts(R"({"v":1,"type":"analysis.ready","job":"manual"})");
        return 0;
    }
    if (job != "prefetch") {
        return 2;
    }
    const QDir staging = QFileInfo(path).dir();
    const auto folder = RehearsalFiles::root() + "/sessions/" + session;
    QFile published(staging.filePath("published"));
    QFile marker(folder + "/.rhine-temporary"), manifest(folder + "/manifest.json");
    if (!published.open(QFile::WriteOnly) || published.write(session.toUtf8()) != session.size() ||
        !QDir().mkpath(folder) || !marker.open(QFile::WriteOnly) || !manifest.open(QFile::WriteOnly)) {
        return 3;
    }
    published.close();
    marker.close();
    manifest.close();
    puts(R"({"v":1,"type":"analysis.progress","job":"prefetch","download":{"received":0,"total":-1}})");
    puts(R"({"v":1,"type":"analysis.progress","job":"prefetch","download":{"received":2000,"total":-1}})");
    fflush(stdout);
    return QCoreApplication::exec();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().value(1) == "-I") {
        return worker(app.arguments().last());
    }
    QTemporaryDir temp;
    if (!temp.isValid()) {
        return 1;
    }
    qputenv("USERPROFILE", temp.path().toUtf8());
    qputenv("HOME", temp.path().toUtf8());
    qputenv("RHINE_ANALYSIS_PYTHON", QCoreApplication::applicationFilePath().toUtf8());
    if (RehearsalFiles::root() != temp.path() + "/.rhine-rehearsal") {
        return 1;
    }
    const auto folder = RehearsalFiles::root() + "/sessions/" + session;
    RehearsalEngine engine;
    ModelPage page;
    QDesktopServices::setUrlHandler("https", &page, "openUrl");
    const bool opened = engine.openModelTerms("roformer") && engine.openModelTerms("demucs");
    QDesktopServices::unsetUrlHandler("https");
    if (!opened ||
        page.urls != QList<QUrl>{QUrl("https://huggingface.co/elicwhite/bs-roformer-sw-6stem-onnx#license"),
                                 QUrl("https://github.com/facebookresearch/demucs/blob/main/LICENSE")}) {
        return 8;
    }
    bool cancelled = false, separating = false;
    QObject::connect(&engine, &RehearsalEngine::downloadChanged, &app, [&] {
        const auto transfer = engine.download();
        if (transfer["received"].toLongLong() == 2000 && transfer["bytesPerSecond"].toDouble() > 0) {
            if (!QDir(folder).exists() || transfer["total"].toLongLong() != -1) {
                app.exit(4);
                return;
            }
            engine.submit({{"type", "analysis.start"}, {"job", "manual"}});
        }
    });
    QObject::connect(&engine, &RehearsalEngine::event, &app, [&](const QJsonObject &event) {
        if (event.contains("download")) {
            const auto received = event["download"].toObject()["received"].toInteger();
            const auto transfer = engine.download();
            if (transfer.isEmpty() || transfer["received"].toLongLong() != received ||
                (!received && transfer["bytesPerSecond"].toDouble() != -1)) {
                app.exit(9);
            }
        } else if (event["stage"] == "separating") {
            separating = engine.download().isEmpty() && event["progress"].toDouble() == 0.12;
        } else if (event["type"] == "analysis.error") {
            cancelled = event["job"] == "prefetch" && event["cancelled"].toBool();
            if (!cancelled || QDir(folder).exists() || !engine.download().isEmpty()) {
                app.exit(5);
            }
        } else if (event["type"] == "analysis.ready") {
            app.exit(cancelled && separating && event["job"] == "manual" ? 0 : 6);
        }
    });
    engine.submit({{"type", "analysis.start"}, {"job", "prefetch"},
                   {"options", QJsonObject{{"purpose", "continuous"}, {"background", true}}}});
    QTimer::singleShot(15000, &app, [] { QCoreApplication::exit(7); });
    return app.exec();
}

#include "RehearsalEngineChecks.moc"
