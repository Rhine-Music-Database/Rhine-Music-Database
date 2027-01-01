#include "PlaylistImport.h"
#include "ImportJob.h"
#include <QPointer>
#include <utility>

namespace AppleMusic {
void PlaylistImport::recordManualWrite(QVariantMap &report, int sourceIndex, bool fromFailed,
                                       const QString &libraryWarning) {
    const QString listKey = fromFailed ? QStringLiteral("failedWrites") : QStringLiteral("unmatched");
    auto list = report.value(listKey).toList();
    if (sourceIndex >= 0 && sourceIndex < list.size()) {
        list.removeAt(sourceIndex);
        report.insert(listKey, list);
    }
    const int written = report.value(QStringLiteral("writtenCount")).toInt();
    report.insert(QStringLiteral("writtenCount"), written + 1);
    // 单首的成功回执不能确认之前的附加入库。只有开始新导入时才重置整份报告。
    if (!libraryWarning.isEmpty()) {
        report.insert(QStringLiteral("libraryWarning"), libraryWarning);
    }
}

PlaylistImport::~PlaylistImport() {
    release();
    m_thread.quit();
    m_thread.wait();
}

void PlaylistImport::release() {
    ++m_generation;
    if (m_job) {
        m_job->interrupt();
        std::exchange(m_job, nullptr)->deleteLater();
    }
    m_update = {};
}

void PlaylistImport::cancel() {
    if (m_job) {
        auto update = std::move(m_update);
        release();
        update({{"phase", "cancelled"}, {"target", m_target}, {"message", "已取消导入。"}});
    }
}

void PlaylistImport::start(QJsonObject options, Dispatch dispatch, Reply update, Load load) {
    Q_ASSERT(thread() == QThread::currentThread());
    release();
    const auto id = m_generation;
    m_update = std::move(update);
    m_target = options["target"] == "favorites" ? "favorites" : "newPlaylist";
    if (!m_thread.isRunning()) {
        m_thread.setObjectName("ApplePlaylistImport");
        m_thread.start();
    }
    // 两个方向都按任务代次核对。取消后即使系统仍返回写入收据，也不会触发下一次写入。
    auto send = [this, id, dispatch = std::move(dispatch)](QString operation, QJsonArray args, Reply done) {
        QMetaObject::invokeMethod(
            this,
            [this, id, dispatch, operation, args, done = std::move(done)] {
                if (id != m_generation) {
                    return;
                }
                auto once = std::make_shared<Reply>(done);
                dispatch(operation, args, [owner = QPointer(this), id, once](QJsonObject body) {
                    if (owner && owner->m_generation == id && *once) {
                        QMetaObject::invokeMethod(
                            owner->m_job, [reply = std::exchange(*once, {}), body] { reply(body); },
                            Qt::QueuedConnection);
                    }
                });
            },
            Qt::QueuedConnection);
    };
    auto receive = [this, id](QJsonObject event) {
        QMetaObject::invokeMethod(
            this,
            [this, id, event] {
                if (id != m_generation) {
                    return;
                }
                auto notify = m_update;
                const auto phase = event["phase"].toString();
                if (phase == "completed" || phase == "failed") {
                    release();
                }
                notify(event);
            },
            Qt::QueuedConnection);
    };
    auto *job = new ImportJob(std::move(options), std::move(send), std::move(receive));
    m_job = job;
    job->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, job, &QObject::deleteLater);
    QMetaObject::invokeMethod(job, [job, load = std::move(load)] { job->start(load); }, Qt::QueuedConnection);
}
}
