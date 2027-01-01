#include "WebMusic.h"
#include "MusicPlayer.h"

/** 沿用歌词状态、偏移和异步代数。内置歌曲不能进入插件的候选匹配或本地歌词源。 */
void LyricsController::loadWebSong(const QJsonObject &track, bool retry) {
    if (track["kind"] != "song") {
        return;
    }
    appleSource = m_appleSources.value(track["id"].toString()).toString("auto");
    const auto pending = newLoad(track, appleSource);
    status = "loading";
    message = QStringLiteral("正在读取歌词…");
    emit changed();
    api(WebMusic::Id)
        .call(
            "lyrics", {track, appleSource, retry},
            [this, pending](MusicReply reply) {
                auto doc = reply.value.toObject();
                const auto source = doc["source"].toString();
                if (!reply.ok() || !validDocument(doc) ||
                    !QStringList{"amll", "lrclib", "netease"}.contains(source) ||
                    (pending->selection != "auto" && source != pending->selection)) {
                    pending->networkFailed = !reply.ok();
                    finish(pending);
                    return;
                }
                if (doc["lines"].toArray().isEmpty()) {
                    const auto text = doc["plainText"].toString().split(u'\n');
                    QJsonArray lines;
                    if (text.size() <= 5000) {
                        for (const auto &line : text) {
                            lines.append(QJsonObject{{"text", line.trimmed()}});
                        }
                    }
                    doc["plainLines"] = lines;
                }
                accept(doc, pending, false);
            },
            valid(pending), retry);
}

/** Apple 音频只在 WebKit 内播放。Qt 管理逻辑队列，单曲结束时沿用原有推进逻辑。 */
void MusicPlayer::prepareWebMusic(const QJsonObject &track, quint64 generation, bool reload) {
    if (track["provider"] != WebMusic::Id || m_api->provider != WebMusic::Id || track["kind"] != "song") {
        fail(QStringLiteral("请先切换到曲目所属来源"), FailureReason::MissingSource);
        return;
    }
    const auto id = track["catalogId"].toString(track["id"].toString());
    bool savedVolume = false;
    const auto volume = m_host->preference("volume").toDouble(&savedVolume);
    const bool paused = m_resumePaused;
    cachedPlayback = false;
    analysisBlocked = true;
    m_api->call(
        "playback", {id, m_resumePosition.value_or(0), paused, savedVolume ? volume : 1.0},
        [this, track, reload, generation, id](MusicReply reply) {
            if (!reply.ok()) {
                fail(reply.error, FailureReason::Provider, reply.failure);
                return;
            }
            m_host->mediaMetadata(track["title"].toString(), track["artist"].toString(),
                                  track["album"].toString(), track["cover"].toString());
            const auto update = QJsonObject::fromVariantMap(m_host->mediaState());
            // MusicKit JS 的 bitrate 只用于选流。先填入目录上限，再让播放器状态优先。
            state["audioVariant"] = WebMusic::catalogQuality(track);
            finishOnlinePlayback(track, {{"qualityId", "system"}, {"rehearsalAnalysis", false}}, reload,
                                 update.value("ended").toInteger());
            applyMediaState(update);

            // 旧队列和资料库可能没有目录规格。仅在起播后按当前歌曲补查，复用已有缓存和代数。
            if (generation != m_generation || failed || !state["audioVariant"].toString().isEmpty()) {
                return;
            }
            // songs 的首个参数是 ID 数组。显式包装，避免旧版 Clang 选择 QJsonArray 拷贝构造。
            m_api->call(
                "songs", {QJsonValue(QJsonArray{id})},
                [this, id](MusicReply result) {
                    if (!result.ok() || failed || !state["audioVariant"].toString().isEmpty()) {
                        return;
                    }
                    const auto song = result.value.toArray().at(0).toObject();
                    if (song["id"] != id || song["provider"] != WebMusic::Id) {
                        return;
                    }
                    const auto label = WebMusic::catalogQuality(song);
                    if (!label.isEmpty()) {
                        state["audioVariant"] = label;
                        emit changed();
                    }
                },
                valid(generation));
        },
        valid(generation));
}
