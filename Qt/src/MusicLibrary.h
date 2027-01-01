#pragma once
#include "MusicPlayer.h"
#ifdef RHINE_APPLE_MUSIC_LIVE
#include "../apple-music/Catalog.h"
#endif
#include "MusicSearchBrowse.h"
#include "CommentsController.h"
#include "LocalMusicLibrary.h"
#include "LocalCollections.h"
#include <QHash>
#include <QSet>
#include <array>
#include <memory>
#include <optional>

class MusicDiscover;
class QTimer;
class RenderCacheStorage;

struct MusicDirectory {
    std::shared_ptr<MusicDirectory> parent;
    QJsonObject item;
    QJsonArray songs;
    QJsonArray manualOrder;
    QString sortField = "none";
    bool sortDescending = false;
    QJsonArray orderedSongs() const;
    QJsonArray manualPlaybackIds() const;
    int movementToSlot(int lane, int row) const;
    void updateSongs(QJsonArray values, QString field, std::optional<bool> descending = std::nullopt,
                     std::optional<QJsonArray> order = std::nullopt);
    mutable QJsonArray cachedSongs;
    mutable QJsonArray sortedSongs;
    mutable QString cachedSortField;
    mutable bool cachedSortDescending = false;
    QJsonArray ids;
    QJsonArray albums;
    int cursor = 0;
    int prefetchedCursor = -1;
    int index = 0;
    QString lastSelectedTrack;
    int anchor = 0;
    int page = 0;
    int parentPhysical = 0;
    int parentLane = 0;
    QJsonObject parentItem;
    int albumCursor = 0;
    int artistSongCursor = 0;
    bool artistSongsPaged = false;
    bool artistSongsMore = false;
    bool playArtistWhenLoaded = false;
    bool albumsMore = false;
    bool albumsLoading = false;
};

// Apple Music 的歌单目录和歌曲共用个人库请求。只持久化完整目录的时间，不持久化待办请求。
struct ApplePlaylistRefresh {
    qint64 fetchedMs = 0;
    bool pending = false;

    bool begin(bool force, bool loading, qint64 now, qint64 lifetime) {
        // 已有请求时合并自动校验；写入之后的强制刷新必须晚于旧请求。
        if (!force && (loading || (fetchedMs > 0 && fetchedMs <= now && now - fetchedMs < lifetime))) {
            return false;
        }
        fetchedMs = 0;
        pending = loading;
        return !pending;
    }

    void received(const QJsonObject &page, qint64 now) {
        const bool complete = page["items"].isArray() && !page["incomplete"].toBool() && !page["more"].toBool();
        fetchedMs = complete && !pending ? now : 0;
    }
};

class MusicLibrary : public QObject {
    Q_OBJECT
  public:
    using Completion = std::function<void(bool)>;
    struct ArchiveColumn {
        QString key;
        QString title;
        QString kind;
        QString subtitle;
        int position = 0;
        int selected = 0;
        QJsonArray songs;
        bool loading = false;
        int total = -1;
        QString collection;
        QString cover;
        bool liked = false;
        int sourceLane = 0;
        QJsonObject sourceItem;
    };
    void restoreArchivePlaybackSelection();
    void refreshArchive();
    bool archiveViewing() const;
    quint64 archiveContentRevision() const { return m_archiveContentRevision; }
    QVector<ArchiveColumn> archiveColumns(bool savedOnly = false) const;
    bool openSavedColumn(const QString &key, bool details);
    QHash<int, QJsonObject> archiveSlotSpines() const;
    int archiveColumnPosition() const;
    int archiveColumnStepOffset(bool forward) const;
    QString archivePlaybackKey() const;
    bool archiveSelectionIsPlaybackSource() const;
    bool directoryIsPlaybackSource() const;
    bool archiveCanReturnToPlaybackSource() const;
    bool archiveReturnToPlaybackSource();
    enum class TrackAction { Preview, Play, Details };
    bool archiveMoveDetailTrack(int step, TrackAction action);
    int archiveTrackIndex() const;
    int archiveSourceLane() const;
    int archiveTrackLane() const;
    enum class ArchivePlaylistState { None, Loading, RetryableFailure };
    ArchivePlaylistState archivePlaylistState() const;
    bool retryArchivePlaylist();
    void prefetchArchiveOverview(std::optional<int> position);
    enum class PluginArchivePreload { Catalog, Tracks, Ready, Deferred };
    void preloadPluginArchive();
    PluginArchivePreload pluginArchivePreloadStage() const;
    void finishPluginArchivePreload();
    bool archiveMoveColumn(int step, bool fromDetail = false, bool play = false);
    bool archiveSelectColumnAtPosition(int position, const QString &expectedKey = {});
    bool archiveMoveTrack(int step, bool play);
    bool archiveCommitTrackTarget(qint64 index, bool play);
    bool archivePlayPendingTrack();
    bool archiveTrackHasMore() const;
    bool archiveSelectTrack(int index, bool play);
    /** Home / End 的落点：首曲或当前歌单末曲；分页未完成时指向声明末曲，空歌单落在 0。 */
    int archiveJumpTarget(bool toEnd) const;
    bool playSelectedArchiveTrack();
    bool appendSelectedArchiveTrack();
    bool queueSelectedArchiveTrackNext();
    bool selectArchiveTrack(qint64 index, TrackAction action, bool cyclic, bool explicitSelection = true);
    bool archiveHasReturn() const;
    bool archiveBack();
    bool restoreArchiveView();
    bool openArchiveCollection(QJsonObject item, bool play = false, bool fromDiscovery = false);
    bool openArchiveSourceTrack(int lane, const QJsonObject &item, bool open);
    bool openSearchCollection(QJsonObject item);
    bool hidePlaylist(const QJsonObject &item);
    bool restoreHiddenPlaylist(const QString &id);
    QJsonArray hiddenPlaylists() const;
    bool isHiddenPlaylist(const QJsonObject &item) const;
    bool openArchiveSnapshot(QString title, QJsonArray songs, QJsonObject selected, bool play,
                             bool fromDiscovery = false);
    bool openDiscoveredSong(QString title, const QJsonArray &songs, const QJsonObject &song);
    MusicLibrary(Host *host, const QJsonObject &content, QObject *parent = nullptr);
    ~MusicLibrary() override;
    QJsonObject sessionState() const;
    bool restoreSessionState(const QJsonObject &saved);
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    bool deferWebSession(const QJsonObject &saved, std::function<void()> resume);
    bool webSessionPending() const { return bool(m_resumeWebSession); }
    void queueWebImportPlaylist(const QString &id);
#endif
    void changed();
    bool isLocal() const {
        return provider == "local";
    }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    bool isAppleMusic() const;
#else
    static constexpr bool isAppleMusic() {
#ifdef RHINE_MUSICKIT
        return true;
#else
        return false;
#endif
    }
#endif
    bool isSiren() const {
        return provider == "siren";
    }
    void refreshLocal();
    void refreshApplePlaylists(bool force = true);
#ifdef RHINE_APPLE_MUSIC_LIVE
    void refreshAfterAppleImport();
#endif
    void ensureLocalCollections();
    static QString localLikedPlaylistId();
    static bool isLocalLikedItem(const QJsonObject &value);
    QJsonArray localLikedSongs() const;
    void loadSirenSource(int lane);
    void loadSirenCatalog();
    void refreshSirenPlaylists();
    void searchSirenLocal(QString query, QString kind, int start, bool more);
    bool openSirenAllSongs();
    void clearCaches(StorageCoordinator::Completion done);
    void storageStats(StorageCoordinator::Completion done);
    void loadAudioCache(std::function<void(QJsonObject)> done);
    void deleteAudioCache(const QStringList &keys, std::function<void(QJsonObject)> done);
    void clearAudioCache(std::function<void(QJsonObject)> done);
    void setAudioCacheLimit(qint64 limitMiB, std::function<void(QJsonObject)> done);
    void registerRenderCache(RenderCacheStorage &cache);
    void clearHistory(StorageCoordinator::Completion done);
    void searchLocal(QString text, QString kind = {});
    void importLocal(const QStringList &paths);
    std::unique_ptr<LocalMusicLibrary> local;
    std::unique_ptr<LocalCollections> collections;
    void reloadSirenCollections();
    void observe(int selected);
    void choose(QJsonObject value, bool containerDetails = false,
                std::optional<bool> showDetails = std::nullopt);
    void search(QString text, QString kind = {}, bool more = false);
    void searchAll(QString text, bool commit = true);
    void resumePendingSearch();
    void loadMoreSearch(const QString &tag);
    bool searchHasMore(const QString &tag) const;
    bool searchCanRetry() const;
    QString searchOnlineName() const;
    QJsonObject searchIndexProgress() const;
    QList<QJsonObject> cachedSearchPlaylists(const QJsonObject &song) const;
    quint64 searchPlaylistRevision() const { return m_searchPlaylistRevision; }
    bool openSearchPlaylistTrack(const QJsonObject &song, const QString &playlistId);
    void suggest(QString text);
    void removeSearchHistory(int index);
    void showSource(int lane);
    void selectResult(int index, int lane, bool open = true);
    void selectLibraryIndex(int index);
    void next(int direction);
    void loadMoreSource(int lane);
    void refreshPersonal(int lane);
    void schedulePersonalRefresh(int lane);
    void cancelPersonalRefresh();
    int personalRefreshDelayMs = 2000;
    void loadTrackPage(int start);
    void sameAlbum();
    void openSongAlbum();
    void loadSongWiki();
    void play(bool byUser = true);
    bool isCurrentPlaybackTrack(const QJsonObject &item) const;
    void playDirectory(bool includeAllSongSources = false);
    bool playDirectoryIndex(int index, bool byUser = true);
    bool playSourceIndex(int lane, int index, bool byUser = true);
    void playCollection(QJsonObject value);
    void playArchive(QJsonObject value);
    void playOfficial(QJsonObject value = {});
    struct QueueSource {
        QJsonArray ids;
        QJsonArray items;
    };
    QueueSource directorySource() const;
    QueueSource currentSource() const;
    QString sourceURL(QJsonObject value = {}) const;
    void setGroupView(QString name, QVector<int> indices = {}, int lane = 0);
    QJsonArray sourceItems(int lane) const;
    QJsonArray libraryItems() const;
    QString libraryName() const;
    QVector<int> sourceOrder() const;
    bool laneVisible(int lane) const;
    int libraryTotal() const;
    int libraryIndex() const;
    QString providerName() const;
    QString accountKey() const;
    QString identityName() const;
    bool editable() const;
    bool sourceLoading() const {
        return restoringAccount || searchLoading || personalLoading || sirenCatalogLoading;
    }
    quint64 selectionGeneration() const {
        return m_selectionGeneration;
    }
    QString sourceMessage(int lane) const;
    bool restoringAccount = false;
    bool accountExpired = false;
    quint64 accountGeneration() const {
        return m_accountGeneration;
    }
    quint64 sourceGeneration() const {
        return m_sourceGeneration;
    }
    /// 同时校验账号代数与插件来源代数，防止插件重载前的在途账号请求回写新状态。
    MusicApi::Valid validAccountSource(quint64 accountToken);
    void switchProvider(QString provider, QString edition = {}, Completion done = {});
    void reloadPluginState();
    void restoreAccount(Completion done = {}, bool bypassCache = false);
    void restoreIdentityName();
    bool isSmsLogin() const;
    void startLogin();
    void cancelLogin(Completion done = {});
    void sendLoginCode(QString phone);
    void captchaLogin(QString phone, QString captcha);
    int smsRetrySeconds() const;
    void logout();
    int loginRetrySeconds() const;
    bool canRegenerateLogin() const;
    void mutate(QString route, QJsonObject values, std::function<void(QJsonObject)> success,
                Completion done = {});
    bool viewingFavoriteSongs() const;
    enum class LikeAction { Toggle, Remove };
    void like(QJsonObject value = {}, LikeAction action = LikeAction::Toggle, Completion done = {});
    void removeArchiveTrack(const QJsonObject &song);
    void subscribe(QJsonObject value = {});
    int playlistNameMaxLength() const;
    void playlistForm(QString kind, QString name, QString id = {}, Completion done = {});
    void playlistTrack(QString id, QJsonObject value = {}, bool remove = false, Completion done = {});
    void enterDirectory(QJsonObject value, bool playWhenLoaded = false);
    bool openDaily();
    void loadArtistAlbums();
    void openSongArtist(int index = 0);
    void anchorDirectorySelectionToSlot(int physical);
    void observeDirectory(int physical);
    void selectDirectory(int index, QString mode = "archive", QString axis = "row", int direction = 1,
                         bool explicitSelection = true);
    void navigateDirectory(int step, QString axis = {});
    void loadDirectoryPage(std::optional<int> selectAfter = std::nullopt, bool explicitSelection = true);
    void setManualOrder(const QJsonArray &ordered);
    bool canSyncPlaylistOrder() const;
    void syncPlaylistOrder(const QJsonArray &ordered, Completion done);
    void setDirectorySort(QString field, bool descending);
    void showDirectoryInfo(bool refreshPlaylist = true);
    void returnToDirectory(bool allowCollectionDetails = true);
    void leaveDirectory(bool restore = true);
    void followPlayback(QJsonObject track, bool showDetails = true, bool trackChanged = false);
    bool archiveOverviewActive = false;
    bool followPlaybackDetails = true;
    bool followPlaybackForLyrics = false;
    // 开启“切歌不打开详情”后，跟随播放只同步列表选择，不迁入详情场景。
    bool skipDetailOnSwitch = false;
    Host *host;
    MusicApi api;
    MusicPlayer player;
    CommentsController comments;
    std::unique_ptr<MusicDiscover> discover;
    MusicSearchBrowse searchBrowse{this};
    std::array<QJsonArray, 5> lists;
    std::array<int, 5> totals{};
    std::array<int, 5> offsets{};
    std::array<int, 5> sirenOffsets{};
    QJsonArray sirenSongs;
    QJsonArray sirenAlbums;
    bool sirenCatalogLoading = false;
    bool m_pendingSirenSearch = false;
    std::array<bool, 5> hasMore{true, true, true, true, true};
    std::array<int, 5> rowMemory{};
    std::array<QVector<int>, 5> physicalSlots;
    QStringList columns{"搜索结果", "喜欢的歌曲", "我的歌单", "收藏歌单", "收藏专辑"};
    QJsonObject current;
    QJsonArray tracks;
    QJsonArray trackIDs;
    // 记录当前单曲被选中时所在的歌曲列表
    QJsonArray playContext;
    QHash<QString, QJsonObject> details;
    QString searchKind = "song";
    QString keyword;
    QString status = "输入关键词检索音乐";
    QString provider;
    QString providerVariant;
    QString uid;
    QString nickname = "未登录";
    QHash<QString, QString> identityNames;
    int selectedPhysical = -1;
    int selectedLane = 0;
    struct PendingSceneSelection {
        int previous = -1;
        int target = -1;
    };
    std::optional<PendingSceneSelection> m_pendingSceneSelection;
    bool detailLoading = false;
    QString coverImage;
    QString coverKey;
    QString qr;
    QString qrKey;
    QString loginStatus;
    QString loginPhase = "idle";
    QString loginMethod = "qr";
    QJsonObject loginDiagnostics;
    bool accountLoading = false;
    bool wantsSongDetails = false;
    std::shared_ptr<MusicDirectory> directory;
    bool directoryLoading = false;
    bool directoryInfo = false;
    bool searchLoading = false;
    bool personalLoading = false;
    bool trackLoad = false;
    bool albumLoaded = false;
    bool writeLoading = false;
    bool favoritePending(const QJsonObject &track) const {
        return writeLoading && !m_syncingFavoriteId.isEmpty() && track["id"] == m_syncingFavoriteId &&
               track["provider"].toString(provider) == provider;
    }
    QString pendingUnfavoriteRow() const {
        return writeLoading && directory && directory == m_removingFrom.lock() ? m_syncingFavoriteId : QString{};
    }
    bool privateSelection = false;
    int searchCursor = 0;
    int playlistCursor = 0;
    int albumCursor = 0;
    int likedCursor = 0;
    int trackCursor = 0;
    std::optional<QJsonArray> likedIDs;
    void replaceLikedIDs(QJsonArray values);
    void applyFavoriteStates(const QJsonObject &page);
    void clearLikedIDs();
    void insertLikedID(QString id);
    void removeLikedID(const QString &id);
    bool hasLikedID(const QString &id) const;
    // 播放与选中曲目会交替查询喜欢状态；保留少量曲目结果，避免缓存互相覆盖。
    mutable QHash<QString, std::optional<bool>> m_songLikedCache;
    mutable QStringList m_songLikedCacheOrder;
    QSet<QString> m_likedIDIndex;
    QSet<QString> subscriptions;
    QHash<QString, QString> subscriptionStates;
    void loadSubscriptionStatus(const QJsonObject &value);
    bool isSubscribed(const QJsonObject &value) const;
    std::optional<bool> songLiked(const QJsonObject &value) const;
    QJsonObject capabilities;
    QString vipLevel = "unknown";
#ifdef RHINE_MUSICKIT
    bool canOfferAppleSubscription() const {
        return !uid.isEmpty() && vipLevel == "none" && m_canBecomeSubscriber;
    }
#endif
    void refreshAccountFeatures();
    bool canCreatePlaylist() const;
    bool canRenamePlaylist(const QJsonObject &value) const;
    bool canEditPlaylist(const QJsonObject &value) const;
    bool canRemovePlaylistTrack(const QJsonObject &value) const;
    bool canMutate(const QString &route) const;
    bool supportsOperation(const QString &operation) const;
    bool commentsAvailable() const;
    QStringList searchHistory;
    QStringList suggestions;
    QString groupName;
    QVector<int> groupIndices;
    int groupLane = -1;
    QJsonObject frame;
    quint64 revision = 0;

  signals:
    void invalidated();
    void archivePlaybackScrollRequested();
    void playbackInvalidated();
    void selectionRequested(int index, QJsonObject navigation);
    void modeRequested(QString mode);
    void navigationRequested(QString axis, int direction);
    void musicIdentityRequested(QString key);
    void musicClearRequested();
    void archiveCollectionCacheCleared();
    void pluginLoginSucceeded();
    void favoriteFeedback(QString message);
    void favoriteAnnouncement(QString message);

  private:
    enum class Change { General, ArchiveSelection };
    void changed(Change change);
    void publishChange(Change change);
    void choose(QJsonObject value, bool containerDetails, std::optional<bool> showDetails, Change change);
    static constexpr int ArchiveCollectionCacheLimit = 16;
    static constexpr int ArchiveCollectionCachedSongs = 600;
    static constexpr int ArchiveCollectionCachedIds = 20000;
    static constexpr qint64 ArchiveCollectionFreshnessMs = 15 * 60 * 1000;
    static constexpr qint64 ArchiveCollectionUnknownFetchMs = -1;
    struct ArchiveEntry {
        QJsonObject item;
        std::shared_ptr<MusicDirectory> folder;
        int lane = 0;
        bool loaded = false;
        bool loading = false;
        quint64 request = 0;
        qint64 fetchedMs = 0;
        quint64 cacheGeneration = 0;
        bool needsDetails = false;
        int sourceLane = 0;
        bool needsRevalidation = false;
        ArchivePlaylistState retryState = ArchivePlaylistState::None;
        bool refreshing = false;
        QSet<QString> removedAppleTrackIds;
        int removalReadAttempt = 0;
    };
    bool m_archiveInitialized = false;
    bool m_archiveRefreshScheduled = false;
    quint64 m_archiveContentRevision = 0;
    quint64 m_archiveAccountGeneration = 0;
    std::optional<quint64> m_startupArchiveAccount;
    std::optional<bool> m_loginPlaylistCatalogReady;
    std::optional<bool> m_startupArchiveTracksReady;
    QString m_startupArchiveKey;
    quint64 m_archiveRequest = 0;
    quint64 m_archiveDetailRequest = 0;
    quint64 m_archiveCacheGeneration = 0;
    QString m_archiveAccount;
    QStringList m_archiveOrder;
    std::array<QJsonArray, 4> m_archiveSourceItems;
    QHash<QString, ArchiveEntry> m_archiveEntries;
    QJsonObject m_restoredArchiveCollections;
    QHash<QString, QJsonObject> m_archiveManualOrders;
    void rememberArchiveOrder();
    void restoreArchiveOrder(const QString &key, MusicDirectory &folder) const;
    QSet<int> m_archiveRequestedLanes;
    QHash<int, int> m_archiveRequestedCursors;
    QString m_archiveKey;
    QString m_archiveOverviewKey;
    QString m_archiveRevalidationKey;
    QTimer *m_archiveOverviewTimer = nullptr;
    QString m_archiveReturnKey;
    QString m_archiveReturnDestination;
    int m_archiveReturnTrack = 0;
    QString m_archiveLastRegularKey;
    struct ArchiveTrackRequest {
        QString key;
        qint64 index = 0; // 循环导航时保存相对于当前曲目的步数。
        TrackAction action = TrackAction::Preview;
        int attemptedCursor = -1;
        bool playAll = false;
        bool cyclic = false;
        bool explicitSelection = false;
        QJsonObject playbackSong;
        QJsonObject preferredTrack;
        bool followingPlayback = false;
    };
    std::optional<ArchiveTrackRequest> m_archivePendingTrack;
    QString m_archivePlaybackKey;
    std::shared_ptr<MusicDirectory> m_archivePlaybackFolder;
    bool isArchivePlaybackFolder(const std::shared_ptr<MusicDirectory> &folder) const;
    void rememberArchivePlaybackSource(const std::shared_ptr<MusicDirectory> &folder);
    void scheduleArchiveRefresh();
    QString archiveItemKey(const QJsonObject &item) const;
    QString collectionPlaybackKey(const QJsonObject &item) const;
    void playDirectoryTrack(const QJsonObject &song, const QueueSource &source, bool restart = false);
    QString archiveKeyAtPosition(int position) const;
    int archiveTemporaryStart() const;
    QStringList archiveColumnOrder() const;
    bool isOnlineArchivePlaylist(const QJsonObject &item) const;
    bool isNeteaseArchivePlaylist(const QJsonObject &item) const;
    bool archivePlaylistNeedsRevalidation(const ArchiveEntry &entry) const;
    void startArchiveDwell();
    void scheduleArchiveRevalidation();
    void advanceArchiveLoads();
    void archivePlaylistEdited(const QString &id, bool tracksChanged);
    void appleFavoriteAdded(const QJsonObject &song);
    void scheduleAppleFavorites(int attempt = 0);
    QString m_syncingFavoriteId;
    QJsonArray m_pendingAppleFavorites;
    QSet<QString> m_removedAppleFavorites;
    std::weak_ptr<MusicDirectory> m_removingFrom;
    MusicApi::Valid m_pendingLikedRefresh;
    bool discardOldLikedRead(int lane);
    void resumeLikedRefresh();
    ApplePlaylistRefresh m_applePlaylists;
#ifdef RHINE_APPLE_MUSIC_LIVE
    AppleMusic::PageSequence m_appleSongs, m_appleAlbums, m_applePlaylistPages;
    AppleMusic::PageSequence m_indexAlbums, m_indexPlaylists;
    void advanceApplePage(MusicReply &result, int lane, bool first);
#endif
    quint64 m_appleFavoriteRefresh = 0;
    void activateArchiveColumn(const QString &key, bool play = false, bool preserveDetail = false,
                               Change change = Change::General, const QJsonObject &playbackSong = {},
                               bool followingPlayback = false,
                               const QJsonObject &previewSong = {});
    bool openArchiveCollectionColumn(QJsonObject item, bool play, const QString &temporaryKey,
                                     const QJsonObject &previewSong = {});
    void requestArchivePlaybackScroll(const QString &key, int index);
    bool selectArchiveSongForDetail(const QJsonObject &song, bool followingPlayback = false);
    QString archiveLikedColumn() const;
    QString archivePlaybackSourceColumn() const;
    bool selectArchivePlaybackTrack(const QString &key, int index, bool followingPlayback);
    bool selectArchivePlaybackFallback(const QJsonObject &song, bool followingPlayback = false);
    void updateArchiveQueueEntry(ArchiveEntry &entry, const QJsonArray &songs);
    void refreshArchivePlaybackQueue();
    void loadArchiveColumn(const QString &key, bool refresh = false);
    void finishArchiveLoad(const QString &key, quint64 request, MusicReply reply);
    void loadRestoredArchiveDetails();
    bool refreshArchivePlaylistForUse(bool play, const QJsonObject &preferredTrack = {});
    void playDirectoryItems(bool includeAllSongSources = false);
    void advanceArchiveTrackPage();
    mutable QJsonObject m_hiddenDocument;
    mutable QString m_hiddenPath;
    mutable QString m_hiddenScope;
    mutable QJsonArray m_hiddenRecords;
    mutable QSet<QString> m_hiddenIds;
    mutable bool m_hiddenLoaded = false;
    void syncHiddenPlaylists() const;
    bool writeHiddenPlaylists() const;
    QJsonArray visiblePlaylistItems(const QJsonArray &items) const;
    StorageCoordinator m_storage;
    struct SearchPage {
        int offset = 0;
        bool loading = false;
        bool more = true;
        QString error;
    };
    struct IndexedCollection {
        QJsonObject item;
        QJsonArray songs;
        QJsonArray ids;
        int cursor = 0;
        bool complete = false;
        bool refresh = false;
        qint64 retryAt = 0;
    };
    bool m_searchAll = false;
    bool m_searchCommitted = false;
    int m_searchQueryLimit = 100;
    std::unique_ptr<MusicApi> m_searchOnlineApi;
    QHash<QString, SearchPage> m_searchPages;
    QJsonArray m_searchOnlineMatches;
    std::array<QJsonArray, 4> m_searchLibraryLanes;
    QJsonArray m_searchLibraryMatches;
    void loadSearchPages(const QString &tag, bool retryFailed = false);
    void refreshSearchLibrary();
    QJsonArray sirenArtistMatches(const QString &query) const;
    void mergeSearchResults();
    void rememberSearch(const QString &query);
    void saveSearchHistory();

    void maintainSearchIndex();
    void resetSearchIndex();
    static constexpr int SearchIndexPlaylistPage = 30;
    static constexpr int IndexDelayMs = 5000;
    void scheduleSearchIndex(int delay = IndexDelayMs);
    void advanceSearchIndex();
    void addSearchCollections(const QJsonArray &items);
    void refreshSearchCollection(const QJsonObject &item, bool remove = false);
    void publishSearchIndex();
    QString m_searchIndexAccount;
    quint64 m_searchIndexGeneration = 0;
    QTimer *m_searchIndexTimer = nullptr;
    bool m_searchIndexBusy = false;
    bool m_searchIndexPlaylistsPending = false;
    bool m_searchIndexAlbumsPending = false;
    int m_searchIndexAlbumOffset = 0;
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    int m_webSearchPlaylistOffset = 0;
    QSet<QString> m_webImportPlaylists;
#endif
    qint64 m_searchPlaylistRetryAt = 0;
    qint64 m_searchAlbumRetryAt = 0;
    QHash<QString, IndexedCollection> m_searchCollections;
    QStringList m_searchCollectionOrder;
    struct CachedSearchPlaylist {
        QJsonObject item;
        QSet<QString> songs;
    };
    QHash<QString, CachedSearchPlaylist> m_cachedSearchPlaylists;
    QMultiHash<QString, QString> m_cachedSongPlaylists;
    QString m_searchPlaylistScope;
    quint64 m_searchPlaylistRevision = 0;
    void syncSearchPlaylistScope();
    void cacheSearchPlaylist(const QJsonObject &item, const QJsonArray &ids, const QJsonArray &songs = {});
    void forgetSearchPlaylist(const QJsonObject &item);
    void searchInternal(QString text, QString kind, bool more);
    void setSearchStatus(QString message);
    QString m_searchStatus;
    void invalidateSongLikedCache();
    struct Cooldown {
        qint64 deadline = 0;
        QString message;
        quint64 token = 0;
    };
    struct Cancellation {
        QVector<Completion> waiters;
    };
    QHash<QString, std::shared_ptr<Cancellation>> m_cancellations;
    QHash<QString, Cooldown> m_cooldowns;
    quint64 m_generation = 0;
    quint64 m_selectionGeneration = 0;
    quint64 m_collectionPlayGeneration = 0;
    quint64 m_accountGeneration = 0;
#ifdef RHINE_MUSICKIT
    quint64 m_vipRequest = 0;
    bool m_canBecomeSubscriber = false;
    bool m_cloudLibraryEnabled = false;
#endif
    /// 插件重载时递增：只作废旧来源的在途请求，不代表账号发生变化。
    quint64 m_sourceGeneration = 0;
    quint64 m_directoryGeneration = 0;
    quint64 m_wikiGeneration = 0;
    quint64 m_suggestGeneration = 0;
    quint64 m_subscriptionGeneration = 0;
    quint64 m_playbackLikeGeneration = 0;
    QString m_playbackLikeContext;
    void refreshPlaybackLike();
    void resetLikeState();
    quint64 m_loginGeneration = 0;
    quint64 m_cooldownGeneration = 0;
    qint64 m_smsRetryAtMs = 0;
    MusicApi m_identityApi;
    MusicApi::Valid valid(quint64 token, const quint64 *counter);
    void loadCover(const QJsonObject &value);
    void loadLikedIDs(int lane, quint64 token, QString user);
    void replaceSourceList(int lane, QJsonArray nextItems);
    void refreshPersonalInPlace(int lane);
    void completePersonalPage(int lane, const MusicReply &result);
    void completePersonal(int lane, QString error = {});
    QTimer *m_stayRefreshTimer = nullptr;
    int m_stayRefreshLane = -1;
    quint64 m_stayRefreshGeneration = 0;
    int m_pendingLane = -1;
    bool m_playLiked = false;
    struct SourcePlayback {
        int lane = 0;
        quint64 account = 0;
        quint64 search = 0;
        quint64 selection = 0;
        int cursor = 0;
        bool awaitingPage = false;
    };
    std::optional<SourcePlayback> m_sourcePlayback;
    bool m_sourcePlaybackScheduled = false;
    void continueSourcePlayback();
    QString m_accountError;
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    std::function<void()> m_resumeWebSession;
    int m_webRestoreAttempt = 0;
    bool retryWebAccount(bool confirmingLogin);
#endif
    std::array<QString, 5> m_sourceErrors;
    void restoreCachedAccount();
    void rememberIdentityName(QString provider, QString name);
    void reportLoginFailure(const QJsonObject &details, QString message = {});
    void updateLoginCooldown(QString source, Cooldown cooldown);
    void prepareQR(quint64 token);
    void pollQR(quint64 token, int count);
    void confirmLogin(quint64 token, bool captcha = false);
    void updateSmsCooldown();
    void failLogin(const MusicReply &result);
};
