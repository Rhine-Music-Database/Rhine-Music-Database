#include "AccountReloadChecks.h"
#include "../support/TestSong.h"
#include "Host.h"
#include "MusicLibrary.h"
#include "ProviderRegistry.h"
#include <QDebug>
#include <QScopeGuard>
#include <algorithm>

namespace AccountReloadChecks {
using TestFixtures::song;

bool checkAccountCacheScope(const QString &root, const QJsonObject &content) {
    Host host(root, false);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString first = "account-scope-a";
    const QString second = "account-scope-b";
    auto manifests = previous;
    for (const auto &id : {first, second}) {
        QJsonObject manifest{{"id", id}};
        manifest["display"] = QJsonObject{{"name", id}};
        manifest["capabilities"] = QJsonObject{};
        manifests.append(QJsonObject{{"manifest", manifest}});
    }
    registry.load(root, manifests);
    MusicLibrary music(&host, content);
    music.provider = music.api.provider = first;
    const QString firstPrefKey = "account-id-" + music.accountKey();
    host.setPreference(firstPrefKey, "cached-user");
    if (host.preference(firstPrefKey) != "cached-user") {
        qCritical() << "Failed to persist first provider account preference";
        return false;
    }
    music.uid = "cached-user";
    music.nickname = "缓存账号";
    music.switchProvider(second);
    return music.uid.isEmpty() && music.nickname == QStringLiteral("未登录") && music.provider == second;
}

/** 插件重载后不作废账号代数，正在查看的歌单目录与曲目保持不变。 */
bool checkPluginReloadArchivePreservation(const QString &root, const QJsonObject &content) {
    Host host(root, true);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString id = "reload-test";
    auto manifests = previous;
    QJsonObject manifest{{"id", id}};
    manifest["display"] = QJsonObject{{"name", id}};
    manifest["capabilities"] = QJsonObject{};
    manifests.append(QJsonObject{{"manifest", manifest}});
    registry.load(root, manifests);

    MusicLibrary music(&host, content);
    music.provider = music.api.provider = id;
    music.lists[2] = QJsonArray{
        QJsonObject{{"kind", "playlist"}, {"id", "pl-1"}, {"key", "playlist:pl-1"}, {"title", "歌单A"},
                    {"provider", id}, {"trackCount", 1}},
        QJsonObject{{"kind", "playlist"}, {"id", "pl-2"}, {"key", "playlist:pl-2"}, {"title", "歌单B"},
                    {"provider", id}, {"trackCount", 1}}};
    music.refreshArchive();
    if (!music.directory) {
        qCritical() << "Initial refreshArchive did not open a directory";
        return false;
    }
    music.directory->updateSongs(QJsonArray{song(1)}, {});
    const auto genBefore = music.accountGeneration();
    const auto dirBefore = music.directory;
    const auto keyBefore = music.directory->item["key"].toString();

    music.reloadPluginState();
    music.refreshArchive();
    if (music.accountGeneration() != genBefore) {
        qCritical() << "accountGeneration changed on plugin reload:" << genBefore << "->"
                    << music.accountGeneration();
        return false;
    }
    if (music.directory != dirBefore || !music.directory ||
        music.directory->item["key"].toString() != keyBefore || music.directory->songs.isEmpty()) {
        qCritical() << "Active archive directory or songs lost after plugin reload";
        return false;
    }
    const auto cols = music.archiveColumns();
    const bool hasActive = std::any_of(cols.cbegin(), cols.cend(),
                                       [](const auto &col) { return !col.songs.isEmpty(); });
    if (!hasActive) {
        qCritical() << "Active archive column missing or empty after plugin reload";
        return false;
    }
    return true;
}

/** 登录已失效状态下重载插件，不得抹除失效标记或从缓存恢复旧账号。 */
bool checkPluginReloadExpiredAccount(const QString &root, const QJsonObject &content) {
    Host host(root, false);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString id = "reload-expired-test";
    auto manifests = previous;
    QJsonObject manifest{{"id", id}};
    manifest["display"] = QJsonObject{{"name", id}};
    manifest["capabilities"] = QJsonObject{};
    manifests.append(QJsonObject{{"manifest", manifest}});
    registry.load(root, manifests);

    MusicLibrary music(&host, content);
    music.provider = music.api.provider = id;
    const QString prefKey = "account-id-" + music.accountKey();
    host.setPreference(prefKey, "stale-user");
    if (host.preference(prefKey) != "stale-user") {
        qCritical() << "Failed to persist test account preference";
        return false;
    }
    music.accountExpired = true;
    music.uid.clear();
    music.nickname = QStringLiteral("登录已失效");
    music.reloadPluginState();
    if (!music.accountExpired || !music.uid.isEmpty() || music.nickname != QStringLiteral("登录已失效")) {
        qCritical() << "Expired account state corrupted on plugin reload:"
                    << "expired=" << music.accountExpired << "uid=" << music.uid
                    << "nickname=" << music.nickname;
        return false;
    }
    return true;
}

/** 插件重载作废在途详情请求时，必须清理条目的加载标记，避免后续归档加载卡死。 */
bool checkPluginReloadClearsInflightArchiveLoad(const QString &root, const QJsonObject &content) {
    Host host(root, true);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString id = "reload-inflight-test";
    auto manifests = previous;
    QJsonObject manifest{{"id", id}};
    manifest["display"] = QJsonObject{{"name", id}};
    manifest["capabilities"] = QJsonObject{};
    manifests.append(QJsonObject{{"manifest", manifest}});
    registry.load(root, manifests);

    MusicLibrary music(&host, content);
    music.provider = music.api.provider = id;
    music.frame["mode"] = "archive";
    music.lists[2] = QJsonArray{QJsonObject{{"kind", "playlist"}, {"id", "pl-1"}, {"key", "playlist:pl-1"},
                                            {"title", "歌单A"}, {"provider", id}, {"trackCount", 1}}};
    music.refreshArchive();
    const auto beforeCols = music.archiveColumns();
    const bool anyLoadingBefore = std::any_of(beforeCols.cbegin(), beforeCols.cend(),
                                              [](const auto &col) { return col.loading; });
    if (!anyLoadingBefore) {
        qCritical() << "Expected an in-flight archive load before plugin reload";
        return false;
    }
    music.reloadPluginState();
    const auto afterCols = music.archiveColumns();
    const bool anyLoadingAfter = std::any_of(afterCols.cbegin(), afterCols.cend(),
                                             [](const auto &col) { return col.loading; });
    if (anyLoadingAfter || music.directoryLoading) {
        qCritical() << "Stale archive loading state remained after plugin reload:"
                    << "anyLoadingAfter=" << anyLoadingAfter
                    << "directoryLoading=" << music.directoryLoading;
        return false;
    }
    return true;
}

/** 插件重载后，账号代数不变但来源代数递增，账号资料与能力查询的在途守卫必须失效。 */
bool checkPluginReloadAccountRequests(const QString &root, const QJsonObject &content) {
    Host host(root, true);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString id = "reload-account-guard-test";
    auto manifests = previous;
    QJsonObject manifest{{"id", id}};
    manifest["display"] = QJsonObject{{"name", id}};
    manifest["capabilities"] = QJsonObject{};
    manifests.append(QJsonObject{{"manifest", manifest}});
    registry.load(root, manifests);

    MusicLibrary music(&host, content);
    music.provider = music.api.provider = id;
    const auto accountGen = music.accountGeneration();
    const auto sourceGen = music.sourceGeneration();
    const auto guard = music.validAccountSource(accountGen);
    if (!guard()) {
        qCritical() << "Expected validAccountSource guard to be active before reload";
        return false;
    }
    music.reloadPluginState();
    if (music.accountGeneration() != accountGen || music.sourceGeneration() != sourceGen + 1 || guard()) {
        qCritical() << "Account source guard did not invalidate on plugin reload:"
                    << "accountGen=" << music.accountGeneration() << "sourceGen=" << music.sourceGeneration()
                    << "guard=" << guard();
        return false;
    }
    return true;
}

/** 顶层歌单被移除时应退回总览并提示；嵌套子目录不应被误删。 */
bool checkArchiveRemovedWhileOpen(const QString &root, const QJsonObject &content) {
    Host host(root, true);
    auto &registry = ProviderRegistry::instance();
    QJsonArray previous;
    for (const auto &id : registry.ids()) {
        const auto manifest = registry.manifest(id);
        if (!manifest.isEmpty()) {
            previous.append(QJsonObject{{"manifest", manifest}});
        }
    }
    const auto restoreRegistry = qScopeGuard([&] { registry.load(root, previous); });
    const QString id = "reload-remove-test";
    auto manifests = previous;
    QJsonObject manifest{{"id", id}};
    manifest["display"] = QJsonObject{{"name", id}};
    manifest["capabilities"] = QJsonObject{};
    manifests.append(QJsonObject{{"manifest", manifest}});
    registry.load(root, manifests);

    // 场景 A：正在浏览顶层歌单时歌单被移除，应重置 directory 并设置提示文案。
    {
        MusicLibrary music(&host, content);
        music.provider = music.api.provider = id;
        music.lists[2] = QJsonArray{QJsonObject{{"kind", "playlist"}, {"id", "pl-1"}, {"key", "playlist:pl-1"},
                                                {"title", "歌单A"}, {"provider", id}, {"trackCount", 1}}};
        music.refreshArchive();
        if (!music.directory || music.directory->parent != nullptr) {
            qCritical() << "Expected top-level archive directory";
            return false;
        }
        music.lists[2] = {};
        music.refreshArchive();
        if (music.directory != nullptr || music.status != QStringLiteral("歌单已被插件移除，已返回总览")) {
            qCritical() << "Top-level removal did not reset directory or status:"
                        << "dir=" << bool(music.directory) << "status=" << music.status;
            return false;
        }
    }
    // 场景 B：正在浏览嵌套子目录（parent != nullptr）时，不应被误判为顶层歌单移除并强行清空。
    {
        MusicLibrary music(&host, content);
        music.provider = music.api.provider = id;
        music.lists[2] = QJsonArray{QJsonObject{{"kind", "playlist"}, {"id", "pl-1"}, {"key", "playlist:pl-1"},
                                                {"title", "歌单A"}, {"provider", id}, {"trackCount", 1}}};
        music.refreshArchive();
        auto nested = std::make_shared<MusicDirectory>();
        nested->parent = music.directory;
        music.directory = nested;
        music.lists[2] = {};
        music.refreshArchive();
        if (music.directory != nested) {
            qCritical() << "Nested directory was unexpectedly cleared when archive column was removed";
            return false;
        }
    }
    return true;
}
} // namespace AccountReloadChecks
