#include "NativeSongRequests.h"

namespace AppleMusic {
NativeSongRequests::NativeSongRequests(SongInfo::Fetch fetch)
    : m_info(new SongInfo("apple", std::move(fetch))) {
    m_info->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_info, &QObject::deleteLater);
    m_thread.setObjectName("AppleSongInfo");
    m_thread.start();
}

NativeSongRequests::~NativeSongRequests() {
    m_thread.quit();
    m_thread.wait();
}

/**
 * 回到主线程后再核对账号与歌词代次，防止已排入事件队列的旧响应重新填充缓存。
 * 取消只影响自己的请求，正在共享搜索的评论和百科仍可完成。
 */
void NativeSongRequests::request(const QString &operation, const QJsonArray &arguments,
                                 SongInfo::Reply reply) {
    const auto epoch = m_epoch;
    const auto lyric = operation == "lyrics" ? ++m_lyrics : 0;
    auto received = [this, epoch, lyric, reply = std::move(reply)](QJsonValue value, QString error) {
        QMetaObject::invokeMethod(
            this,
            [this, epoch, lyric, reply, value, error] {
                if (epoch != m_epoch || (lyric && lyric != m_lyrics)) {
                    reply({}, QStringLiteral("请求已取消"));
                } else {
                    reply(value, error);
                }
            },
            Qt::QueuedConnection);
    };
    QMetaObject::invokeMethod(
        m_info,
        [info = m_info, operation, arguments, received] { info->request(operation, arguments, received); },
        Qt::QueuedConnection);
}

void NativeSongRequests::cancelLyrics() {
    ++m_lyrics;
    QMetaObject::invokeMethod(m_info, &SongInfo::cancelLyrics, Qt::QueuedConnection);
}

void NativeSongRequests::clear() {
    ++m_epoch;
    QMetaObject::invokeMethod(m_info, &SongInfo::clear, Qt::QueuedConnection);
}
}
