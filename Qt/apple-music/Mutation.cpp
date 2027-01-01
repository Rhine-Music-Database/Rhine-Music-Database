#include "Mutation.h"
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <utility>

namespace AppleMusic::Mutation {
namespace {
bool identifier(const QString &id) {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,199}\\z"));
    return pattern.match(id).hasMatch();
}

bool library(const QString &id) {
    return id.startsWith("library-") && identifier(id.mid(8));
}

bool number(const QString &id) {
    static const QRegularExpression pattern(QStringLiteral("^[0-9]{1,24}\\z"));
    return pattern.match(id).hasMatch();
}

QJsonObject ok(QJsonObject result) {
    return {{"code", 200}, {"value", result}};
}

QJsonObject failure(const QString &message, bool accepted = false) {
    QJsonObject result{{"code", 400}, {"message", message}};
    if (accepted) {
        result["verification"] = "unconfirmed";
        result["writeAttempted"] = true;
        result["retryable"] = false;
    }
    return result;
}

class Request final : public QObject {
    const SourceMode m_source;
    const QString m_route;
    const QJsonObject m_values;
    Send m_send;
    Reply m_reply;
    int m_step = 0;

    void finish(QJsonObject receipt) {
        auto reply = std::move(m_reply);
        deleteLater();
        reply(receipt);
    }

    void invalid() {
        finish(failure(QStringLiteral("Apple Music 返回的数据不完整，或该资源在当前地区不可用。")));
    }

    void request(const QString &operation, const QJsonArray &args, Reply next) {
        m_send(operation, args,
               [owner = QPointer(this), step = ++m_step, next = std::move(next)](QJsonObject body) {
                   if (!owner || !owner->m_reply || owner->m_step != step) {
                       return;
                   }
                   ++owner->m_step;
                   if (body["authExpired"].toBool()) {
                       owner->finish(body);
                       return;
                   }
                   next(body);
               });
    }

    void write(const QString &command, const QJsonObject &payload, Reply next) {
        request("mutate", {command, payload}, std::move(next));
    }

    void confirm(const QString &kind, const QString &id, bool remove, int attempt = 0) {
        static constexpr int delays[] = {250, 750, 1500};
        const auto pending = remove ? QStringLiteral("Apple Music 已受理取消喜爱，尚未确认同步，请稍后刷新。")
                                    : QStringLiteral("Apple Music 已受理收藏，尚未确认同步，请稍后刷新。");
        if (attempt >= int(std::size(delays))) {
            finish(failure(pending, true));
            return;
        }
        QTimer::singleShot(delays[attempt], this, [this, kind, id, remove, attempt, pending] {
            request("subscriptionStatus", {kind, id},
                    [this, kind, id, remove, attempt, pending](QJsonObject result) {
                        const QString target = remove ? "not-subscribed" : "subscribed";
                        if (result["code"] != 200) {
                            finish(failure(pending, true));
                        } else if (result["value"] == target) {
                            finish(ok({{"state", target}}));
                        } else {
                            confirm(kind, id, remove, attempt + 1);
                        }
                    });
        });
    }

    void supplemental(const QString &id, bool favorite) {
        const bool enabled =
            m_values["addToLibrary"] == true && number(id) && (!favorite || m_values["inLibrary"] != true);
        const auto complete = [this, id, favorite](bool added) {
            if (!added && (favorite || m_source == SourceMode::Web)) {
                finish(failure(
                    favorite ? QStringLiteral("喜爱请求已受理，但加入资料库失败，请在 Apple Music 中确认。")
                             : QStringLiteral("歌单修改已受理，但加入资料库失败，请在 Apple Music 中确认。"),
                    true));
            } else if (favorite) {
                confirm("song", id, false);
            } else {
                // 系统版歌单已经成功追加，附加资料库失败不回滚主操作。
                finish(ok({{"applied", true}}));
            }
        };
        if (!enabled) {
            complete(true);
            return;
        }
        write("addLibrary", {{"id", id}},
              [complete](QJsonObject result) { complete(result["code"] == 200 && result["value"] == true); });
    }

    void favorite(const QString &kind) {
        const auto id = m_values["id"].toString();
        const bool remove = kind == "song" && m_values["like"] == false;
        const bool libraryOnly = library(id);
        if (libraryOnly && !(remove && m_source != SourceMode::Web)) {
            finish(failure(QStringLiteral("此资源没有 Apple Music 目录关联，无法设为喜爱。")));
            return;
        }
        if (!libraryOnly &&
            !(kind == "playlist" ? identifier(id) && id.startsWith("pl.") && id.size() > 3 : number(id))) {
            invalid();
            return;
        }
        if (!remove && !(kind == "song" ? m_values["like"] == true : m_values["t"] == 1)) {
            finish(failure(QStringLiteral("请在 Apple Music 中取消收藏。")));
            return;
        }
        write(remove ? "removeRating" : "setFavorite", {{"id", id}, {"kind", kind}},
              [this, id, remove, kind, libraryOnly](QJsonObject result) {
                  if (result["code"] != 200) {
                      finish(result);
                      return;
                  }
                  if (result["value"] != true) {
                      invalid();
                      return;
                  }
                  if (remove && libraryOnly) {
                      finish(ok({{"state", "not-subscribed"}}));
                      return;
                  }
                  // 原生可同时存在目录评分与资料库评分。补清另一身份不能重试第一笔 DELETE。
                  const auto related = m_values["libraryId"].toString();
                  if (remove && m_source != SourceMode::Web && identifier(related)) {
                      write("removeRating", {{"id", "library-" + related}, {"kind", "song"}},
                            [this, id](QJsonObject) { confirm("song", id, true); });
                  } else if (!remove && kind == "song") {
                      supplemental(id, true);
                  } else {
                      confirm(kind, id, remove);
                  }
              });
    }

    void append(const QString &pid, const QString &track, bool native = false) {
        write(native ? "appendNative" : "append", {{"pid", pid}, {"tracks", track}},
              [this, pid, track, native](QJsonObject result) {
                  if (result["code"] != 200) {
                      if (!native && m_source == SourceMode::IOS && result["rejected"] == true) {
                          append(pid, track, true);
                      } else {
                          finish(result);
                      }
                      return;
                  }
                  if (result["value"] != true) {
                      invalid();
                      return;
                  }
                  supplemental(track, false);
              });
    }

    void playlist() {
        const bool create = m_route == "/playlist/create";
        const bool rename = m_route == "/playlist/name/update";
        const bool reorder = m_route == "/playlist/tracks/order";
        const bool remove = m_route == "/playlist/tracks" && m_values["op"] == "del";
        if ((rename || reorder || remove) && m_source != SourceMode::IOS) {
            finish(failure(QStringLiteral("请在音乐 App 中编辑此歌单。")));
            return;
        }
        const auto pid = m_values[rename ? "id" : "pid"].toString();
        if (!create && !library(pid)) {
            invalid();
            return;
        }
        QString command;
        QJsonObject data;
        if (create || rename) {
            const auto name = m_values["name"].toString().trimmed();
            if (name.isEmpty() || name.toUcs4().size() > 100) {
                invalid();
                return;
            }
            command = create ? "create" : "rename";
            data["name"] = name;
            if (rename) {
                data["id"] = pid;
            }
        } else if (reorder) {
            const auto expected = m_values["expected"].toArray();
            const auto order = m_values["ids"].toArray();
            if (expected.size() < 2 || expected.size() != order.size()) {
                invalid();
                return;
            }
            command = "reorder";
            data = {{"pid", pid}, {"expected", expected}, {"ids", order}};
        } else {
            const auto track = m_values["tracks"].toString();
            if (!number(track) && !library(track)) {
                invalid();
                return;
            }
            if (m_values["op"] == "add") {
                append(pid, track);
                return;
            }
            if (!remove) {
                invalid();
                return;
            }
            command = "remove";
            data = {{"pid", pid}, {"tracks", track}, {"libraryId", m_values["libraryId"]}};
        }
        write(command, data, [this, create, rename](QJsonObject result) {
            if (result["code"] != 200) {
                finish(result);
                return;
            }
            const auto value = result["value"].toObject();
            const auto item = value["item"].toObject();
            if (value["applied"] != true ||
                (create && (item["kind"] != "playlist" || !library(item["id"].toString()))) ||
                (rename && value["name"].toString().isEmpty())) {
                finish(failure(QStringLiteral("平台未确认歌单修改，请刷新后核实"), true));
                return;
            }
            finish(result);
        });
    }

  public:
    Request(QObject *owner, SourceMode source, const QJsonArray &args, Send send, Reply reply)
        : QObject(owner), m_source(source), m_route(args.at(0).toString()), m_values(args.at(1).toObject()),
          m_send(std::move(send)), m_reply(std::move(reply)) {
    }

    void start() {
        if (m_source == SourceMode::Local || m_source == SourceMode::Mock) {
            invalid();
            return;
        }
        if (m_route == "/playlist/create" || m_route == "/playlist/name/update" ||
            m_route == "/playlist/tracks" || m_route == "/playlist/tracks/order") {
            playlist();
            return;
        }
        static const QHash<QString, QString> kinds{{"/like", "song"},
                                                   {"/album/sub", "album"},
                                                   {"/playlist/subscribe", "playlist"},
                                                   {"/artist/sub", "artist"}};
        const auto kind = kinds.value(m_route);
        if (kind.isEmpty()) {
            invalid();
            return;
        }
        favorite(kind);
    }
};
}

void run(QObject *context, SourceMode source, const QJsonArray &args, Send send, Reply reply) {
    (new Request(context, source, args, std::move(send), std::move(reply)))->start();
}
}
