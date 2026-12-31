#include "WebMusic.h"
#include "WebSongInfo.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <utility>
#include <QUuid>
#include <cmath>
#include <algorithm>

namespace {
constexpr int FrameLimit = 1024 * 1024;
constexpr int MaxRequests = 32;

QString messageFor(const QString &code) {
    static const QHash<QString, QString> messages{
        {"AUTH", "请先登录 Apple Music"},
        {"DEVELOPER", "Apple Music 连接凭证需要更新，请稍后重试"},
        {"INVALID_RESPONSE", "Apple Music 数据无效，请刷新后重试"},
        {"PARTIAL", "已提交操作，未能确认同步到资料库，请刷新核对"},
        {"CANCELLED", "已取消 Apple Music 操作"},
        {"DENIED", "Apple 拒绝访问，请检查订阅和资料库权限"},
        {"SUBSCRIPTION", "需要有效的 Apple Music 订阅"},
        {"DRM", "当前系统无法播放此受保护的内容"},
        {"NO_CATALOG", "这首资料库歌曲没有可播放的目录版本"},
        {"UNAVAILABLE", "歌曲不可用，未改播其他曲目"},
        {"NETWORK", "无法连接 Apple Music 或签发服务，请重试"},
        {"TIMEOUT", "Apple Music 请求超时，请重试"},
        {"RATE", "请求过于频繁，请稍后重试"},
        {"SIZE", "Apple Music 返回的数据过大"},
        {"HOST", "Apple Music 播放组件不可用，请重新连接"},
        {"UNSUPPORTED", "Apple Music 暂不支持此操作"},
        {"UNCONFIRMED", "Apple Music 已受理，尚未确认同步，请稍后刷新"},
        {"PLAYBACK", "Apple Music 播放失败，请检查授权和输出设备"}};
    return messages.value(code, QStringLiteral("Apple Music 请求未完成，请重试"));
}

QJsonObject failure(const QString &code) {
    QJsonObject value{{"code", code == "AUTH" ? 401 : 503},
                      {"authExpired", code == "AUTH"},
                      {"message", messageFor(code)},
                      {"failureLayer", "upstream"}};
    if (code == "PARTIAL" || code == "UNCONFIRMED") {
        value["writeAttempted"] = true;
        value["verification"] = "unconfirmed";
        value["retryable"] = false;
    }
    return value;
}

QByteArray encode(const QJsonObject &command) {
    return QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n';
}
}

QString WebMusic::executable() {
    // 服务与 WebKit 宿主是同一个已签名应用中的相邻 helper，禁止从 PATH 或插件目录装载。
    return QDir::cleanPath(QCoreApplication::applicationDirPath() +
                           "/../../../RhineMusicWebHost.app/Contents/MacOS/RhineMusicWebHost");
}

WebMusic::WebMusic(QString program, QString savedProfile, std::function<void()> changed)
    : m_program(std::move(program)), m_changed(std::move(changed)) {
    const QUuid profile(savedProfile);
    if (!profile.isNull()) {
        m_profile = profile.toString(QUuid::WithoutBraces);
    }
    m_process.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &WebMusic::readFrames);
    connect(&m_process, &QProcess::finished, this, [this] {
        if (!m_closing) {
            terminate(QStringLiteral("HOST"));
        }
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!m_closing && error == QProcess::FailedToStart) {
            terminate(QStringLiteral("HOST"));
        }
    });
}

WebMusic::~WebMusic() {
    m_changed = {};
    terminate(QStringLiteral("CANCELLED"));
}

void WebMusic::start() {
    if (m_process.state() != QProcess::NotRunning) {
        return;
    }
    m_process.start(m_program, QStringList{});
    m_process.write(encode({{"v", 1}, {"op", "init"}, {"profile", m_profile}}));
}

/** 来源专属请求。任何未声明操作都不能通过本入口执行控制命令或传入脚本、URL。 */
void WebMusic::request(const QString &operation, const QJsonArray &arguments, Reply reply) {
    if (m_closing || WebSongInfo::supports(operation) ||
        !descriptor()["operations"].toObject()[operation].toBool()) {
        reply({{"body", failure("UNSUPPORTED")}}, {});
        return;
    }
    if (m_loggingOut) {
        // 若用户已发起新请求，不再等待旧宿主的清理回调。
        terminate(QStringLiteral("CANCELLED"));
    }
    QJsonArray args = arguments;
    if (operation == "loginBegin" && m_profile.isEmpty()) {
        // 匿名目录查询使用临时存储。只有用户明确登录时才建立独立的持久 WebKit 空间。
        terminate(QStringLiteral("CANCELLED"));
        m_profile = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if ((operation == "account" && m_profile.isEmpty()) ||
        (!m_authorized &&
         (operation == "mutate" || operation == "likedState" || operation == "subscriptionStatus" ||
          operation == "userPlaylists" || operation == "likedSongs" || operation == "likedAlbums"))) {
        reply({{"body", failure("AUTH")}}, {});
        return;
    }
    if (operation == "playback") {
        if (!m_authorized && m_profile.isEmpty()) {
            reply({{"body", failure("AUTH")}}, {});
            return;
        }
        invalidatePlayback();
        if (!m_authorized) {
            // 播放服务可在界面启动前恢复队列。只验证原档案，不唤起授权窗口。
            const auto generation = m_generation;
            send("account", {},
                 [this, args, generation, reply = std::move(reply)](QJsonObject result, QString error) {
                     if (m_closing || m_loggingOut || generation != m_generation) {
                         reply({{"body", failure("CANCELLED")}}, {});
                     } else if (!m_authorized || result["body"].toObject()["code"] != 200) {
                         reply(result, error);
                     } else {
                         request("playback", args, std::move(reply));
                     }
                 });
            return;
        }
        m_state = {{"requested", !args.at(2).toBool()}, {"buffering", true}, {"ended", m_ended}};
    } else if (operation == "trackPage") {
        args = {QJsonObject{{"id", args.at(0).toObject()["id"]}}, args.at(1)};
    } else if (operation == "likedState") {
        args = {args.at(0)};
    } else if (operation == "detail") {
        const auto item = args.at(0).toObject();
        args = {QJsonObject{{"kind", item["kind"]},
                            {"id", item["id"]},
                            {"libraryId", item["libraryId"]},
                            {"appleFavorites", item["appleFavorites"].toBool()}}};
    } else if (operation == "userPlaylists") {
        args = {args.at(1).toInt()};
    }
    send(operation, args, std::move(reply));
}

void WebMusic::send(const QString &operation, const QJsonArray &args, Reply reply) {
    const auto id = ++m_serial;
    const auto frame =
        encode({{"v", 1}, {"id", id}, {"generation", m_generation}, {"op", operation}, {"args", args}});
    // 停止和登出不能被并发目录请求挤掉，超限时停止宿主以免旧音频继续播放。
    if (frame.size() > FrameLimit || m_pending.size() >= MaxRequests) {
        if (operation == "logout" || operation == "playback" ||
            (operation == "control" && args.at(0) == "stop")) {
            terminate(QStringLiteral("RATE"));
        }
        if (reply) {
            reply({{"body", failure(frame.size() > FrameLimit ? "SIZE" : "RATE")}}, {});
        }
        return;
    }
    auto *timeout = new QTimer(this);
    timeout->setSingleShot(true);
    m_pending.insert(id, {operation, m_generation, std::move(reply), timeout, {}});
    connect(timeout, &QTimer::timeout, this, [this, id, operation] {
        if (!m_pending.contains(id)) {
            return;
        }
        // 播放和授权超时必须关闭可能迟到发声或弹出窗口的进程。
        if (operation == "loginBegin" || operation == "playback" || operation == "control" ||
            operation == "logout") {
            terminate(QStringLiteral("TIMEOUT"));
        } else {
            finish(id, {}, QStringLiteral("TIMEOUT"));
        }
    });
    const bool interactive = operation == "loginBegin" || operation == "playback";
    const bool stop = operation == "control" && args.at(0) == "stop";
    timeout->start(stop ? 2000 : interactive ? 180000 : operation == "logout" ? 5000 : 45000);
    start();
    if (m_process.write(frame) != frame.size()) {
        terminate(QStringLiteral("HOST"));
    }
}

void WebMusic::readFrames() {
    if (m_closing) {
        m_process.readAllStandardOutput();
        return;
    }
    m_buffer += m_process.readAllStandardOutput();
    while (!m_buffer.isEmpty()) {
        const auto end = m_buffer.indexOf('\n');
        if (end > FrameLimit || (end < 0 && m_buffer.size() > FrameLimit)) {
            terminate(QStringLiteral("SIZE"));
            return;
        }
        if (end < 0) {
            return;
        }
        const auto frame = QJsonDocument::fromJson(m_buffer.left(end)).object();
        m_buffer.remove(0, end + 1);
        if (frame["v"].toInt() != 1) {
            terminate(QStringLiteral("HOST"));
            return;
        }
        receive(frame);
    }
}

void WebMusic::receive(const QJsonObject &frame) {
    if (m_loggingOut && m_pending.value(frame["id"].toInteger()).operation != "logout") {
        return;
    }
    if (frame["event"] == "state") {
        updateState(frame);
        return;
    }
    if (frame["event"] == "revoked") {
        m_profile.clear();
        m_authorized = false;
        if (m_revoked) {
            m_revoked();
        }
        stopPlayback();
        if (m_changed) {
            m_changed();
        }
        return;
    }
    const auto id = frame["id"].toInteger();
    auto pending = m_pending.find(id);
    if (pending == m_pending.end()) {
        return;
    }
    if (frame.contains("part")) {
        // 分片跟随请求生命周期。缺片、乱序、超限或超时都不能把部分结果写进资料库。
        auto &bytes = pending->partial;
        const auto part = QByteArray::fromBase64(frame["part"].toString().toLatin1(),
                                                 QByteArray::AbortOnBase64DecodingErrors);
        if ((pending->operation != "detail" && pending->operation != "discover") ||
            frame["offset"].toInteger(-1) != bytes.size() || !frame["last"].isBool() || part.isEmpty() ||
            part.size() > FrameLimit / 2 || bytes.size() + part.size() > 32 * FrameLimit) {
            finish(id, {}, QStringLiteral("INVALID_RESPONSE"));
            return;
        }
        bytes.append(part);
        if (!frame["last"].toBool()) {
            return;
        }
        const auto result = QJsonDocument::fromJson(bytes).object();
        if (result["v"] != 1 || result["id"].toInteger(-1) != id || !result.contains("value")) {
            finish(id, {}, QStringLiteral("INVALID_RESPONSE"));
            return;
        }
        finish(id, result, result["error"].toString());
        return;
    }
    if (!pending->partial.isEmpty()) {
        finish(id, {}, QStringLiteral("INVALID_RESPONSE"));
        return;
    }
    finish(id, frame, frame["error"].toString());
}

void WebMusic::updateState(const QJsonObject &frame) {
    if (!m_authorized) {
        return;
    }
    const auto sequence = frame["seq"].toInteger();
    if (frame["generation"].toInteger(-1) != m_generation || sequence <= m_sequence || m_closing) {
        return;
    }
    m_sequence = sequence;
    const auto state = frame["state"].toObject();
    if (state["ended"].toBool()) {
        ++m_ended;
        ++m_generation;
    }
    for (const auto *field : {"playing", "requested", "buffering", "seekable"}) {
        m_state[field] = state[field].toBool();
    }
    for (const auto *field : {"position", "duration", "volume"}) {
        m_state[field] = qMax(0., state[field].toDouble());
    }
    m_state["ended"] = m_ended;
    m_state["finished"] = state["ended"].toBool();
    const auto error = state["error"].toString();
    m_state["error"] = error.isEmpty() ? QString() : messageFor(error);
    m_changed();
}

void WebMusic::finish(qint64 id, const QJsonObject &result, const QString &error) {
    if (!m_pending.contains(id)) {
        return;
    }
    auto request = m_pending.take(id);
    request.timeout->stop();
    request.timeout->deleteLater();
    if (request.operation == "logout" && !m_closing) {
        terminate(QStringLiteral("CANCELLED"));
        return;
    }
    const bool wasAuthorized = m_authorized;
    auto problem = error;
    auto value = result.value("value");
    const bool playback = request.operation == "playback" || request.operation == "control";
    if (playback && request.generation != m_generation) {
        problem = "CANCELLED";
    } else if (playback && !problem.isEmpty()) {
        m_state = {{"ended", m_ended}, {"error", messageFor(problem)}, {"playing", false}};
        if (m_changed) {
            m_changed();
        }
    }
    if (request.operation == "account" || request.operation == "loginBegin") {
        if (problem.isEmpty() && (!value.toObject()["authorized"].toBool() || m_profile.isEmpty())) {
            problem = "AUTH";
        }
        // 只以个人 storefront 接口为准。临时断网和签发错误不代表用户撤销授权。
        if (problem.isEmpty() && request.operation == "account") {
            m_authorized = true;
        }
        value = QJsonObject{{"uid", m_profile}, {"nickname", "Apple Music"}};
    } else if (request.operation == "userPlaylists" && problem.isEmpty()) {
        auto page = value.toObject();
        auto items = page["items"].toArray();
        for (auto it = items.begin(); it != items.end(); ++it) {
            auto item = (*it).toObject();
            if (item.take("owned").toBool()) {
                item["creatorID"] = m_profile;
            }
            *it = item;
        }
        page["items"] = items;
        value = page;
    }
    if (problem == "AUTH") {
        m_profile.clear();
        m_authorized = false;
        if (m_revoked) {
            m_revoked();
        }
    }
    if (wasAuthorized != m_authorized && m_changed) {
        m_changed();
    }
    if (request.reply) {
        const auto body = problem.isEmpty() ? QJsonObject{{"code", 200}, {"value", value}} : failure(problem);
        request.reply({{"body", body}}, {});
    }
}

void WebMusic::invalidatePlayback() {
    ++m_generation;
    m_sequence = 0;
    // 切歌时立即撤销旧计时器。迟到的交互超时不能把正在播放的新宿主结束掉。
    const auto requests = m_pending.keys();
    for (const auto id : requests) {
        const auto operation = m_pending.value(id).operation;
        if (operation == "playback" || operation == "control") {
            finish(id, {}, QStringLiteral("CANCELLED"));
        }
    }
}

void WebMusic::stopPlayback() {
    invalidatePlayback();
    m_state = {{"ended", m_ended}, {"playing", false}, {"requested", false}};
    if (!m_closing && m_process.state() != QProcess::NotRunning) {
        send("control", {"stop", 0});
    }
}

void WebMusic::control(QString action, double value) {
    if (m_closing || m_loggingOut || !std::isfinite(value)) {
        return;
    }
    if (action == "stop") {
        stopPlayback();
        return;
    }
    // 自然结束后 JS 已释放当前项，Qt 保存音量供下次装载，不再控制旧代。
    if (m_state.value("finished").toBool()) {
        if (action == "volume") {
            m_state["volume"] = std::clamp(value, 0., 1.);
            if (m_changed) {
                m_changed();
            }
        }
        return;
    }
    if (action == "manual-pause") {
        action = "pause";
    } else if (action == "manual-resume") {
        action = "resume";
    }
    if (m_process.state() != QProcess::NotRunning &&
        (action == "pause" || action == "resume" || action == "seek" || action == "volume")) {
        send("control", {action, value});
    }
}

void WebMusic::cancelLogin() {
    for (const auto &request : std::as_const(m_pending)) {
        if (request.operation == "loginBegin") {
            terminate(QStringLiteral("CANCELLED"));
            return;
        }
    }
}

void WebMusic::logout() {
    if (m_closing || m_loggingOut) {
        return;
    }
    m_authorized = false;
    m_profile.clear();
    stopPlayback();
    if (m_process.state() != QProcess::NotRunning) {
        m_loggingOut = true;
        send("logout", {});
    }
}

/** 切换来源或服务退出时，在放行其他播放器之前回收旧宿主，旧回包只能结算一次。 */
void WebMusic::terminate(const QString &error) {
    if (m_closing) {
        return;
    }
    m_closing = true;
    m_loggingOut = false;
    m_authorized = false;
    ++m_generation;
    m_buffer.clear();
    const auto outstanding = m_pending.keys();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.closeWriteChannel();
        if (!m_process.waitForFinished(300)) {
            m_process.kill();
            m_process.waitForFinished(1000);
        }
    }
    if (m_process.isOpen()) {
        m_process.readAllStandardOutput();
    }
    m_state = {{"ended", m_ended}, {"playing", false}, {"requested", false}};
    if (error != "CANCELLED") {
        m_state["error"] = messageFor(error);
    }
    for (const auto id : outstanding) {
        if (m_pending.contains(id)) {
            finish(id, {}, error);
        }
    }
    m_closing = false;
    if (m_changed) {
        m_changed();
    }
}
