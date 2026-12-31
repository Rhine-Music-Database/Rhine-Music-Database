#include "NativeHud.h"
#include "MusicDiscover.h"
#include "DiscoverMusicCard.h"
#include <algorithm>
#include <cmath>

bool NativeHud::stopCompactFlick() {
    return m_responsive.stopFlick();
}

bool NativeHud::compactArchiveScrolling() const {
    return m_responsive.archiveScrolling();
}

void NativeHud::reportArchiveScroll() {
    const double travel = m_responsive.takeArchiveScrollTravel();
    if (travel != 0.) {
        emit archiveScrolled(travel);
    }
}

QString NativeHud::archiveSwipeScope() const {
    const auto account = QString::number(m_music->accountGeneration()) + ":" + m_music->provider + ":";
    if (isLikedArchive()) {
        return account + "liked:" + m_likedArchiveSort + ":";
    }
    const auto folder = m_music->directory;
    if (!folder) {
        return {};
    }
    const auto kind = folder->item["kind"].toString();
    if (kind != "playlist" && kind != "album") {
        return {};
    }
    const auto id = folder->item["id"].toString(folder->item["key"].toString());
    return account + kind + ":" + id.toUtf8().toHex() + ":" + folder->sortField +
           (folder->sortDescending ? ":desc:" : ":asc:");
}

bool NativeHud::canRemoveArchiveTrack() const {
    if (m_music->viewingFavoriteSongs()) {
        if (m_music->isLocal() || m_music->isSiren()) {
            return m_music->collections != nullptr;
        }
        return !m_music->uid.isEmpty() && !m_music->accountExpired && m_music->canMutate("/like");
    }
    const auto folder = m_music->directory;
    return folder && m_music->canRemovePlaylistTrack(folder->item);
}

void NativeHud::setArchiveSwipe(const QString &token, double distance) {
    m_archiveSwipeDistance = std::isfinite(distance) ? std::clamp(distance, 0., 180.) : 0.;
    m_archiveSwipeToken = m_archiveSwipeDistance > 0. ? token : QString{};
}

void NativeHud::archiveSwipeAction(const QString &action) {
    const auto token = action.section(':', 2);
    if (!m_responsive.compact() || frame["mode"] != "archive" || !modal.isEmpty() || closing ||
        lyricsMode || commentsMode || m_archiveOverviewSelection || token != m_archiveSwipeToken ||
        m_archiveSwipeDistance <= 0.) {
        return;
    }
    setArchiveSwipe({}, 0.);
    const auto scope = archiveSwipeScope();
    if (scope.isEmpty()) {
        return;
    }
    // 按展示顺序重新校验歌曲，避免排序、切换账号或异步刷新后操作了同一位置的新曲目。
    const int row = token.section(':', 0, 0).toInt();
    const auto sourceRow = isLikedArchive() ? m_likedArchiveRawIndices.at(row).toInt(-1) : row;
    const auto song = m_music->libraryItems().at(sourceRow).toObject();
    const auto id = song["id"].toString();
    if (song["kind"] != "song" || id.isEmpty() || token != QString::number(row) + ":" + scope + id) {
        return;
    }
    if (action.startsWith("mobile:swipe-next:")) {
        showQueueFeedback(true, m_music->player.enqueue(song, true));
    } else if (action.startsWith("mobile:swipe-busy:") || m_music->writeLoading) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        if ((m_music->provider == "apple" || m_music->isAppleMusic()) && m_music->viewingFavoriteSongs()) return;
#else
        if (m_music->provider == "apple" && m_music->viewingFavoriteSongs()) return;
#endif
        emit m_music->favoriteFeedback(m_music->writeLoading ? QStringLiteral("正在同步，请稍后再试")
                                                          : QStringLiteral("同步已完成，请重新左滑"));
    } else if (canRemoveArchiveTrack()) {
        m_music->removeArchiveTrack(song);
    }
}

void NativeHud::dragCompactScroll(double stageDistance, const QString &discoverRail) {
    if (!m_responsive.compact() || compactSettingsOpen() || closing || frame["viewer"].toBool() ||
        !std::isfinite(stageDistance) || stageDistance == 0.) {
        return;
    }
    stopCompactFlick();
    if (!discoverRail.isEmpty()) {
        if (modal == "discover") {
            m_responsive.scroll(stageDistance, discoverRail);
        }
        return;
    }
    if (lyricsMode && modal.isEmpty()) {
        revealLyricsControls();
    }
    if (m_responsive.scroll(stageDistance)) {
        reportArchiveScroll();
        const bool archive = modal.isEmpty() && frame["mode"] == "archive" && !lyricsMode && !commentsMode;
        continueCompactScroll(stageDistance, archive);
    }
}

bool NativeHud::flickCompactScroll(double stageVelocity, const QString &discoverRail) {
    if (compactSettingsOpen() || closing || frame["viewer"].toBool() ||
        (!discoverRail.isEmpty() && modal != "discover")) {
        return false;
    }
    return m_responsive.startFlick(stageVelocity, discoverRail);
}

void NativeHud::continueCompactScroll(double movement, bool archive) {
    if (movement <= 0. || !m_responsive.nearEnd() || closing || (archive && m_archiveOverviewSelection)) {
        return;
    }
    auto &music = *m_music;
    if (modal == "search" && isPlaylistSearchScoped()) {
        ensurePlaylistSearchLoaded();
    } else if (compactSearchOpen() && query.trimmed().isEmpty()) {
        auto &browse = music.searchBrowse;
        if (searchDetailOpen() && browse.sections.size() == 1 && browse.sections.first().error.isEmpty()) {
            browse.load(0);
        }
    } else if (modal == "search" && query.trimmed() == music.keyword && !music.searchLoading &&
               music.searchHasMore(m_searchTag)) {
        music.loadMoreSearch(m_searchTag);
    } else if (modal == "saved" && !music.sourceLoading() && music.hasMore[musicCollection]) {
        music.loadMoreSource(musicCollection);
    } else if (commentsMode && music.comments.hasMore && !music.comments.loadingMore) {
        music.comments.loadMore();
    } else if (archive && music.directory) {
        music.loadDirectoryPage();
    } else if (archive && music.hasMore[music.selectedLane] && music.groupLane != music.selectedLane &&
               !music.sourceLoading()) {
        music.loadMoreSource(music.selectedLane);
    }
}

// 轨道绝对定位、滚轮增量和触控板平滑帧使用同一范围、状态写回和分页策略。
void NativeHud::scrollPanel(HudRail::Id id, double value, ScrollMode mode) {
    const auto &entry = m_rails[id];
    const auto target = [&](double previous) {
        return std::clamp(mode == ScrollMode::Relative ? previous + value : value, 0., entry.maximum);
    };
    const auto forward = [&](double previous) {
        return mode == ScrollMode::Relative ? value > 0. : value > previous;
    };
    const auto moveRows = [&](HudScroll::RowScroll &state, int &field) {
        if (entry.rowHeight > 0.) {
            const int reach = int(std::lround(entry.maximum / entry.rowHeight));
            state.sync(field, entry.rowHeight, reach);
            state.seek(target(state.position), reach, field);
        }
    };
    auto &music = *m_music;
    switch (id) {
    case HudRail::Queue:
        moveRows(m_queueRowScroll, queueOffset);
        break;
    case HudRail::Picker:
        moveRows(m_pickerRowScroll, listOffset);
        break;
    case HudRail::Local:
        moveRows(m_localRowScroll, listOffset);
        break;
    case HudRail::AudioCache:
        moveRows(m_audioCacheRowScroll, audioCacheOffset);
        break;
    case HudRail::LyricsPlain:
        moveRows(m_lyricsPlainRowScroll, m_lyricsPlainOffset);
        break;
    case HudRail::Card: {
        const bool load = forward(m_cardRowScroll.position);
        moveRows(m_cardRowScroll, trackOffset);
        if (load) {
            loadDetailAfterScroll();
        }
        break;
    }
    case HudRail::Comments: {
        const bool load = forward(commentsScroll);
        commentsScroll = target(commentsScroll);
        if (load && commentsScroll >= entry.maximum - 160.) {
            music.comments.loadMore();
        }
        break;
    }
    case HudRail::Album: {
        const bool load = forward(m_songTrackScroll);
        m_songTrackScroll = target(m_songTrackScroll);
        if (load) {
            music.loadTrackPage(int((m_songTrackScroll + m_songTrackViewport.height()) / SongAlbumTrackRowHeight));
        }
        break;
    }
    case HudRail::Compact: {
        const double previous = m_responsive.scrollOffset();
        dragCompactScroll((target(previous) - previous) * m_responsive.unit(), {});
        break;
    }
    case HudRail::Discover: {
        const bool load = forward(discoverScroll);
        discoverScroll = target(discoverScroll);
        if (load && discoverScroll >= entry.maximum - 120. && !music.discover->loading &&
            music.discover->more) {
            music.discover->load(music.discover->tab, true);
        }
        break;
    }
    case HudRail::Lyrics: {
        const auto previous = m_lyricsBrowse.value_or(m_lyricsScroll);
        if (m_lyricsBrowse || target(previous) != previous) {
            m_lyricsBrowse = target(previous);
            m_lyricsLineUpdates = 0;
        }
        break;
    }
    case HudRail::Settings:
        settingsScroll = target(settingsScroll);
        break;
    case HudRail::DesktopLyrics:
        desktopLyricsScroll = target(desktopLyricsScroll);
        break;
    case HudRail::Saved: {
        const bool load = forward(savedScroll);
        savedScroll = target(savedScroll);
        if (load && savedScroll >= entry.maximum - 160. && !music.sourceLoading() &&
            music.hasMore[musicCollection]) {
            music.loadMoreSource(musicCollection);
        }
        break;
    }
    case HudRail::Search:
    case HudRail::SearchSpotlight: {
        const bool compact = compactSearchOpen();
        const double previous = compact ? m_responsive.searchOffset() : searchScroll;
        searchScroll = target(previous);
        if (compact) {
            m_responsive.setSearchOffset(searchScroll);
        }
        if (forward(previous)) {
            loadMoreSearchNearEnd();
        }
        break;
    }
    case HudRail::PluginMarket:
        pluginMarketScroll = target(pluginMarketScroll);
        break;
    case HudRail::PluginInstalled:
        pluginInstalledScroll = target(pluginInstalledScroll);
        break;
    case HudRail::SongText:
        m_songTextScroll = target(m_songTextScroll);
        break;
    default:
        break;
    }
}

void NativeHud::wheel(double x, double y, double delta, std::optional<int> steps,
                      std::optional<double> distance) {
    if (frame.isEmpty() || !std::isfinite(delta) || shortcutSettingsVisible() || closing) {
        return;
    }
    const int step = steps.value_or(int(delta < 0.) - int(delta > 0.));
    if (delta == 0. && step == 0 && distance.value_or(0.) == 0.) {
        return;
    }
    const auto move = [&](HudRail::Id id, double stepSize = HudScroll::DefaultWheelStep) {
        const double row = m_rails[id].rowHeight;
        scrollPanel(id, HudScroll::movement(distance, step, row > 0. ? row : stepSize), ScrollMode::Relative);
    };
    if (compactSettingsOpen()) {
        if (m_responsive.settingsViewport().contains(x, y)) {
            dragSettings(HudScroll::movement(distance, step, HudScroll::DefaultWheelStep));
        }
        return;
    }
    if (m_responsive.compact() && !spotlightSearchOpen()) {
        if (compactSearchOpen() && !compactSearchViewport().contains(x, y)) {
            return;
        }
        const auto bounds = m_responsive.state(sourceState())["playerBounds"].toObject();
        if (!bounds.isEmpty() && y >= bounds["y"].toDouble()) {
            return;
        }
        // 没有底栏的列表仍有固定页头与手势安全区，滚轮和触屏共用内容边界。
        if (bounds.isEmpty() && !compactSearchOpen()) {
            const auto viewport = m_responsive.scrollViewport();
            if (!viewport.isEmpty() && !viewport.contains(x, y)) {
                return;
            }
        }
        const bool archive = modal.isEmpty() && frame["mode"] == "archive" && !lyricsMode && !commentsMode;
        if (archive && y < m_responsive.archiveListY()) {
            return;
        }
        if (archive && !m_archiveOverviewSelection) {
            m_scene.pointer("pointercancel", 0, 0, 0);
        }
        dragCompactScroll(HudScroll::movement(distance, step, HudScroll::DefaultWheelStep), {});
        return;
    }
    if (modal == "settings" || modal == "tuning") {
        setExpandedPreference({});
    }
    if (playerBounds && playerBounds->contains(x, y)) {
        return;
    }
    const auto rail = railAt(x, y);
    if (rail != HudRail::None) {
        move(static_cast<HudRail::Id>(rail));
        return;
    }
    if (desktopSettingsOpen()) {
        if (desktopSettingsViewport().contains(x, y)) {
            move(HudRail::Settings, 66.);
        }
        return;
    }
    if (frame["viewer"].toBool()) {
        if (delta != 0) {
            m_scene.pointer("wheel", x, y, -delta * 8);
        }
        return;
    }
    if (!modal.isEmpty()) {
        const auto bounds = modalBounds(width);
        const double localY = y - modalOffset();
        const auto inList = [&](double top, double bottom) {
            return x >= bounds.x() + 53 && x <= bounds.right() - 53 &&
                   localY >= bounds.top() + top && localY <= bounds.top() + bottom;
        };
        if (modal == "settings" && inList(SettingsViewportTop, SettingsViewportBottom)) {
            move(HudRail::Settings, 66.);
        } else if (modal == "desktop-lyrics" && inList(DesktopLyricsViewportTop, DesktopLyricsViewportBottom)) {
            move(HudRail::DesktopLyrics, 66.);
        } else if (modal == "playlist-picker") {
            move(HudRail::Picker);
        } else if (modal == "local" && inList(308., 636.)) {
            move(HudRail::Local);
        } else if (modal == "discover" && !categoryPicker) {
            const auto viewport = DiscoverMusicCard::layout(bounds, m_music->discover->items.size()).viewport;
            if (viewport.contains(x, localY)) {
                move(HudRail::Discover);
            }
        } else if (modal == "player") {
            move(HudRail::Queue);
        } else if (modal == "audio-cache") {
            move(HudRail::AudioCache);
        } else if (modal == "search" && searchViewport(bounds).adjusted(0, 0, 16, 0).contains(x, localY)) {
            move(aggregateSearchOpen() ? HudRail::SearchSpotlight : HudRail::Search, ResultRowHeight);
        } else if (modal == "plugins") {
            if (pluginMarketViewport(width).contains(x, localY)) {
                move(HudRail::PluginMarket, PluginMarketRowHeight);
            } else if (pluginInstalledViewport(width).contains(x, localY)) {
                move(HudRail::PluginInstalled, PluginInstalledRowHeight);
            }
        } else if (modal == "saved" && x >= bounds.x() + 53 && x <= bounds.right() - 10 &&
                   localY >= bounds.y() + ResultListTop && localY <= bounds.y() + ResultListBottom) {
            move(HudRail::Saved, ResultRowHeight);
        }
        return;
    }
    if (commentsMode) {
        if (x >= width * .56 - 4 && x <= width - 55 && y >= commentsListTop() && y <= CommentsListBottom) {
            move(HudRail::Comments, 65.);
        }
        return;
    }
    auto &music = *m_music;
    if (lyricsMode && music.current.value("kind") == "song" && x >= width * .56 && y >= 360 && y < 889) {
        if (m_lyricsPlainActive) {
            move(HudRail::LyricsPlain);
        } else if (!m_lyricsLayout.isEmpty()) {
            const double pixels = HudScroll::movement(distance, 0, 0.);
            scrollPanel(HudRail::Lyrics, pixels != 0. ? pixels : -delta / 120. * 65., ScrollMode::Relative);
        }
        return;
    }
    if (frame["mode"] == "detail") {
        if (music.current.value("kind") != "song") {
            const auto layout = containerLayout(width);
            if (x >= layout.x && x <= layout.x + layout.width && y >= layout.rowsY &&
                y <= layout.rowsY + layout.rowCount * layout.rowHeight) {
                move(HudRail::Card);
            }
        } else if (!lyricsMode && m_songTextViewport.contains(x, y)) {
            move(HudRail::SongText, 58.);
        } else if (!lyricsMode && m_songTrackViewport.contains(x, y)) {
            move(HudRail::Album, SongAlbumTrackRowHeight);
        }
        return;
    }
    if (frame["mode"] == "archive") {
        if (step != 0 && !music.archiveViewing()) {
            music.next(step);
        }
    } else if (delta != 0) {
        m_scene.pointer("wheel", x, y, -delta * 8);
    }
}
