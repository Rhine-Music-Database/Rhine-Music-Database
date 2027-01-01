#include "ImportJob.h"
#include <QTimer>
#include <algorithm>

namespace AppleMusic {
namespace {
constexpr qsizetype WriteBatch = 15;
constexpr qsizetype FavoriteBatch = 50;
const auto WriteError = QStringLiteral("Apple Music 写入失败，请刷新后核对。");

bool retryable(int status, bool read) {
    // 写入只在明确限流时重试，不能重放结果未知的 POST。
    return status == 429 || (read && (status == 500 || status == 502 || status == 503));
}
}

void ImportJob::request(QString operation, QJsonArray args, Reply reply) {
    if (m_interrupted.load()) {
        return;
    }
    const bool supplement = operation == "importTracks" && args.at(0) == "library";
    m_dispatch(std::move(operation), std::move(args),
               [this, supplement, reply = std::move(reply)](QJsonObject body) {
                   if (m_interrupted.load()) {
                       return;
                   }
                   // 包括核对喜爱歌曲时读取的歌单和详情。授权失效时不能跳过去重后继续写入。
                   QString error;
                   if (body["authExpired"].toBool() || body["code"] == 401) {
                       error = body.value("message").toString("请先授权访问 Apple Music。");
                   } else if (body["status"] == 401) {
                       error = body.value("message").toString("Apple Music 连接凭证需要更新，请稍后重试。");
                   } else if (body["code"] == 403 || body["status"] == 403) {
                       error = QStringLiteral("Apple Music 拒绝了本次访问，请检查订阅和资料库权限。");
                   } else {
                       reply(body);
                       return;
                   }
                   // 拒绝授权必须立刻停写。附加入库阶段的主操作已经完成，应保留完整报告。
                   if (supplement) {
                       finish(true);
                   } else {
                       fail(error);
                   }
               });
}

void ImportJob::command(QString action, QJsonObject payload, Reply reply, int attempt) {
    request("importTracks", {action, payload}, [this, action, payload, reply, attempt](QJsonObject body) {
        const bool read = action == "isrc" || action == "search";
        // 桥接成功只表示收到响应。必须有肯定的执行结果，创建歌单另行核对资料库 ID。
        if (body["code"] == 200 && !read && action != "create" && body["value"] != true) {
            reply({{"code", 503}, {"message", WriteError}});
            return;
        }
        if (body["code"] != 200 && body.value("message").toString().isEmpty()) {
            body["message"] = WriteError;
        }
        if (body["code"] != 200 && retryable(body["status"].toInt(), read) && attempt < 2) {
            QTimer::singleShot(800 << attempt, this, [this, action, payload, reply, attempt] {
                command(action, payload, reply, attempt + 1);
            });
        } else {
            reply(body);
        }
    });
}

void ImportJob::favorites(qsizetype offset, int attempt) {
    if (offset >= m_tracks.size()) {
        scan(0);
        return;
    }
    const auto end = qMin(offset + FavoriteBatch, m_tracks.size());
    QJsonArray ids;
    for (qsizetype i = offset; i < end; ++i) {
        ids.append(m_tracks.at(i)["id"]);
    }
    request("likedState", {QJsonValue(ids)}, [this, offset, end, ids, attempt](QJsonObject body) {
        if (body["code"] != 200 && retryable(body["status"].toInt(), true) && attempt < 2) {
            QTimer::singleShot(800 << attempt, this,
                               [this, offset, attempt] { favorites(offset, attempt + 1); });
            return;
        }
        if (body["code"] != 200 || !body["value"].isObject()) {
            fail(body.value("message").toString("无法核对喜爱状态，请稍后重试。"));
            return;
        }
        const auto states = body["value"].toObject();
        for (const auto &id : ids) {
            if (states[id.toString()] == "subscribed") {
                m_existing.ids.insert(id.toString());
            }
        }
        favorites(end);
    });
}

void ImportJob::scan(int offset) {
    // 目录编号之外，再尽力按系统喜爱歌单中的 ISRC 和录音指纹识别跨上架重复。
    request("userPlaylists", {m_options.value("profile"), offset}, [this, offset](QJsonObject body) {
        const auto page = m_playlists.advance(body.value("value").toObject(), offset);
        for (const auto &item : page["items"].toArray()) {
            if (item.toObject()["appleFavorites"].toBool()) {
                request("detail", {item}, [this](QJsonObject result) {
                    for (const auto &row : result.value("value").toArray().at(1).toArray()) {
                        m_existing.insert(row.toObject(), true);
                    }
                    filter();
                });
                return;
            }
        }
        const auto count = page["rawCount"].toInt();
        if (page["more"].toBool() && count > 0 && count < 1000000 - offset) {
            scan(offset + count);
        } else {
            filter();
        }
    });
}

void ImportJob::filter() {
    m_tracks.removeIf([this](const QJsonObject &row) {
        if (m_existing.insert(row)) {
            return false;
        }
        ++m_duplicates;
        return true;
    });
    // Apple 的喜爱歌曲按最近添加倒序排列。
    std::reverse(m_tracks.begin(), m_tracks.end());
    prepareWrite();
}

void ImportJob::prepareWrite() {
    if (m_tracks.isEmpty()) {
        finish();
        return;
    }
    progress(QStringLiteral("正在写入 Apple Music"), 0, m_tracks.size(), m_list.name);
    command("cloud", {}, [this](QJsonObject body) {
        if (body["code"] != 200) {
            fail(body.value("message").toString(WriteError));
        } else if (m_favorites || !m_playlist.isEmpty()) {
            write();
        } else {
            command("create", {{"name", m_name}, {"description", "由外部歌单分享链接导入（PlaylistOut）"}},
                    [this](QJsonObject receipt) {
                        m_playlist = receipt.value("value").toString();
                        if (receipt["code"] != 200 || m_playlist.isEmpty()) {
                            fail(receipt.value("message").toString(WriteError));
                            return;
                        }
                        write();
                    });
        }
    });
}

void ImportJob::write() {
    if (m_cursor >= m_tracks.size()) {
        addLibrary(0);
        return;
    }
    if (m_favorites) {
        command("favorite", {{"id", m_tracks.at(m_cursor)["id"]}}, [this](QJsonObject body) {
            record(m_cursor + 1,
                   body["code"] == 200 ? QString() : body.value("message").toString(WriteError));
        });
        return;
    }
    if (m_cursor < m_splitEnd) {
        append(m_cursor + 1, true);
    } else {
        append(qMin(m_cursor + WriteBatch, m_tracks.size()), false);
    }
}

void ImportJob::append(qsizetype end, bool fallback) {
    QJsonArray ids;
    for (qsizetype i = m_cursor; i < end; ++i) {
        ids.append(m_tracks.at(i)["id"]);
    }
    command("append", {{"playlistID", m_playlist}, {"ids", ids}, {"manual", m_manual}},
            [this, end, fallback](QJsonObject body) {
                if (body["code"] == 200) {
                    record(end, {});
                } else if (!fallback && end - m_cursor > 1 && body.value("rejected").toBool()) {
                    // 明确拒绝整批时逐首回退，不重写之前已成功的曲目。
                    m_splitEnd = end;
                    append(m_cursor + 1, true);
                } else if (end == m_cursor + 1 && body.value("rejected").toBool() &&
                           body.value("nativeFallback").toBool()) {
                    // iOS 新建歌单可能尚未同步到系统资料库。仅在明确拒绝 REST 时尝试原生追加。
                    QTimer::singleShot(m_waitedForLibrary ? 0 : 600, this, [this, end] {
                        m_waitedForLibrary = true;
                        command(
                            "appendNative",
                            {{"playlistID", m_playlist}, {"ids", QJsonArray{m_tracks.at(m_cursor)["id"]}}},
                            [this, end](QJsonObject receipt) {
                                record(end, receipt["code"] == 200
                                                ? QString()
                                                : receipt.value("message").toString(WriteError));
                            });
                    });
                } else {
                    record(end, body.value("message").toString(WriteError));
                }
            });
}

void ImportJob::record(qsizetype end, const QString &error) {
    for (; m_cursor < end; ++m_cursor) {
        const auto &row = m_tracks.at(m_cursor);
        if (error.isEmpty()) {
            ++m_written;
            if (m_options[m_favorites ? "addFavoriteToLibrary" : "addPlaylistToLibrary"].toBool()) {
                m_library.append(row["id"].toString());
            }
        } else {
            m_failed.append(
                QJsonObject{{"title", row["title"]}, {"artist", row["artist"]}, {"message", error}});
        }
        progress(QStringLiteral("正在写入 Apple Music"), m_cursor + 1, m_tracks.size(),
                 row["title"].toString());
    }
    write();
}

void ImportJob::addLibrary(qsizetype offset, bool incomplete) {
    if (offset >= m_library.size()) {
        finish(incomplete);
        return;
    }
    // 资料库补写失败不回滚已成功的歌单或喜爱记录。
    const auto ids = QJsonArray::fromStringList(m_library.mid(offset, WriteBatch));
    command("library", {{"ids", ids}}, [this, offset, incomplete](QJsonObject body) {
        addLibrary(offset + WriteBatch, incomplete || body["code"] != 200);
    });
}

void ImportJob::progress(const QString &stage, qsizetype completed, qsizetype total, const QString &title) {
    if (m_manual) {
        return;
    }
    m_update({{"phase", "running"},
              {"stage", stage},
              {"target", m_target},
              {"completed", completed},
              {"total", total},
              {"currentTitle", title},
              {"matchedCount", m_matched},
              {"unmatchedCount", m_tracks.isEmpty() ? m_finished - m_matched : m_unmatched.size()},
              {"duplicateCount", m_duplicates},
              {"playlistName", m_list.name},
              {"platform", m_list.platform}});
}

void ImportJob::fail(const QString &message) {
    if (m_interrupted.exchange(true)) {
        return;
    }
    m_update({{"phase", "failed"},
              {"target", m_target},
              {"createdPlaylistID", m_playlist},
              {"writtenCount", m_written},
              {"message", message}});
}

void ImportJob::finish(bool libraryIncomplete) {
    if (m_manual && !m_written) {
        fail(m_failed.at(0).toObject()["message"].toString(WriteError));
        return;
    }
    QJsonObject receipt{{"phase", "completed"},
                        {"target", m_target},
                        {"playlistName", m_list.name},
                        {"targetPlaylistName", m_favorites ? QStringLiteral("喜爱歌曲") : m_name},
                        {"createdPlaylistID", m_playlist},
                        {"platform", m_list.platform},
                        {"isTruncated", m_list.truncated},
                        {"declaredTrackCount", m_list.declared},
                        {"sourceTrackCount", m_list.tracks.size()},
                        {"writtenCount", m_written},
                        {"skippedDuplicates", m_duplicates},
                        {"unmatched", m_unmatched},
                        {"failedWrites", m_failed}};
    if (libraryIncomplete) {
        receipt["libraryWarning"] = m_favorites ? QStringLiteral("已设为喜爱的歌曲未能全部确认加入资料库。")
                                                : QStringLiteral("已加入歌单的歌曲未能全部确认加入资料库。");
    }
    m_update(receipt);
}
}
