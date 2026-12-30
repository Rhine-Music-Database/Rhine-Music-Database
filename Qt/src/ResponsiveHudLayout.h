#pragma once
#include "ResponsiveHudCanvas.h"
#include "LyricPronunciation.h"
#include "SongDetailCard.h"
#include "CollectionDetailCard.h"
#include "DiscoverMusicCard.h"
#include "ResponsiveHudContent.h"
#include "PlayerBar.h"
#include "PlaybackQueueCard.h"
#include "AudioCacheCard.h"
#include "SettingsCard.h"
#include "UiMotion.h"
#include "HudScroll.h"
#include <optional>

// 宽屏不经过移动布局；共享卡片模型与已有路由是两个布局的唯一业务输入。
class ResponsiveHudLayout {
  public:
    static constexpr double BottomGestureInset = 34;
    static constexpr double TopSafeInset = 60;
    static constexpr double NavigationHitHeight = 48;
    static constexpr double SongInfoGap = 8;
    static constexpr double SongInfoHeight = 48;
    static constexpr double SourceWidth = 1920;
    /**
     * 按舞台宽度重排。trailingInset 是窗口右侧被系统占用的宽度（舞台坐标），
     * 内容列只使用其左侧；为 0 时与原行为逐项相同。
     */
    void resize(double stageWidth, double windowWidth = 393., double trailingInset = 0.);
    /** 全幅背景使用的设计宽度：内容列 393 加上右侧系统占用对应的设计宽度。 */
    double pageWidth() const {
        return m_pageWidth;
    }
    double archiveListY() const {
        return m_archiveListY;
    }
    bool compact() const {
        return m_compact;
    }
    bool savedOverview() const {
        return m_savedOverview;
    }
    bool showsSongPage() const {
        return m_fields.value("songPanelTop").isDouble();
    }
    double sourceWidth(double actual) const {
        return m_compact ? SourceWidth : actual;
    }
    void setPlayer(const PlayerBar::State &v) {
        m_player = v;
    }
    void setQueue(const PlaybackQueueCard::Model &model);
    bool queueMatches(quint64 revision, const QJsonArray &tracks, int current) const;
    void previewQueueMove(int from, int to, double centerY);
    void finishQueueMove(bool commit);
    struct QualityOption {
        QString id;
        QString title;
        QString caption;
        QString detail;
    };
    struct QualityModel {
        QString actual;
        QString badge;
        QString caption;
        QString selected;
        QVector<QualityOption> options;
        bool systemManaged = false;
        bool fromSettings = false;
    };
    void setQuality(QualityModel model) {
        m_quality = std::move(model);
    }
    void setAudioCache(const AudioCacheCard::Model &v) {
        m_audioCache = v;
    }
    void setSong(const SongDetailCard::Model &v) {
        m_song = v;
    }
    void setCollection(const CollectionDetailCard::Model &v) {
        m_collection = v;
    }
    void setDiscover(const DiscoverMusicCard::Model &v) {
        m_discover = v;
    }
    struct SettingsMatch {
        QString category;
        QString title;
        QString note;
        QString settingId;
        QString renderer;
        QString action;
    };
    struct SettingsCategory {
        QString id;
        QString name;
        QString icon;
    };
    struct SettingsPage {
        QString tuningTab;
        SettingsCard::Model model;
        QVector<SettingsCategory> categories;
        QList<SettingsMatch> matches;
        QHash<QString, QVector<ResponsiveHudContent::Item>> custom;
        QString title;
        QString focus;
        QString target;
        QString targetRenderer;
        QString targetAction;
        bool showCategories = true;
        bool searching = false;
    };
    void setSettings(SettingsPage page) {
        m_settings = std::move(page);
    }
    QRectF settingsViewport() const;
    QRectF searchArea() const;
    QRectF scrollViewport() const;
    double scrollMaximum(const QString &discoverRail = {}) const;
    double scrollOffset(const QString &discoverRail = {}) const;
    double unit() const { return m_unit; }
    double touchHeight() const { return m_settingsTouchSize * m_unit; }
    double searchOffset() const { return m_scroll * m_unit; }
    void setSearchOffset(double offset);
    void resetSearchScroll();
    void revealSearchRow(double top, double bottom, double viewportHeight);
    std::optional<double> settingsScroll() const {
        return m_settings ? std::optional{m_settings->model.scroll} : std::nullopt;
    }
    double settingsScrollMaximum() const {
        return m_settingsMaximum;
    }
    QPair<int, int> resultWindow(int count, bool search, bool gallery, bool liked) const;
    QVector<QPair<int, int>> discoverVisibleEntries(const DiscoverMusicCard::Model &model) const;
    void focusDiscoverSection(const QString &id);
    void setAuxiliary(QVector<ResponsiveHudContent::Item> items) {
        m_auxiliary = std::move(items);
    }
    void prepare(const QString &scope, bool home, bool appleGlass = false, double nativeBottomBarInset = 0.);
    void arrange(QJsonArray &commands, QJsonArray &hits, const QJsonObject &source, const QString &scope,
                 Glyphs &glyphs, QVector<HudGlassSurface> *glassSurfaces = nullptr);
    QJsonObject state(QJsonObject source) const;
    bool scroll(double distance, const QString &discoverRail = {});
    bool stopFlick();
    bool startFlick(double stageVelocity, const QString &discoverRail,
                    std::optional<double> settingsOffset = std::nullopt);
    double advanceFlick(double *settingsOffset = nullptr);
    bool scrollToTop();
    bool nearEnd() const;
    bool animating(double time) const;
    double tabIndicator(const QString &group, double target);
    // 主界面滚动结束后把固定在第二行的选中项交给音乐层应用。
    int takeArchiveSelection() {
        const int value = m_archiveSourceIndices.value(m_archiveSelection, m_archiveSelection);
        m_archiveSelection = -1;
        return value;
    }
    double takeArchiveScrollTravel() {
        const double travel = m_archiveScrollTravel;
        m_archiveScrollTravel = 0.;
        return travel;
    }
    bool archiveScrolling() const;
    void setMotion(double time, bool reduced) {
        m_time = time;
        m_reduced = reduced;
    }
    bool handleAction(const QString &action);
    bool qualityMenuVisible() const {
        return m_compact && m_menu == Menu::Quality;
    }

  private:
    static constexpr double MiniPlayerNavigationHeight = 110.;
    static constexpr double GlassTabBottomInset = 16.;
    static constexpr double GlassTabHeight = 60.;
    static constexpr double GlassMiniGap = 8.;
    static constexpr double GlassMiniHeight = 52.;
    static constexpr double GlassFooterHeight =
        GlassTabBottomInset + GlassTabHeight + GlassMiniGap + GlassMiniHeight;
    static constexpr double ImmersiveGlassHeight = 124.;
    static constexpr double ImmersiveGlassFooterHeight = GlassTabBottomInset + ImmersiveGlassHeight;
    double glassFooterHeight() const;
    double m_nativeBottomBarInset = 0.;
    double settingsContentTop() const;
    double m_settingsTouchSize = 44.;
    bool m_compact = false;
    bool m_appleGlass = false;
    enum class Menu { None, Song, Lyrics, Mode, Quality, Queue };
    static constexpr double MenuDuration = .16;
    static constexpr double PlaybackListTop = 120.;
    static constexpr double QueueRow = 68.;
    static constexpr double MinInlineQueueHeight = 112.;
    bool m_locateCurrent = false;
    bool m_currentOffscreen = false;
    Menu m_menu = Menu::None;
    bool m_menuClosing = false;
    double m_menuStart = -1.;
    int m_menuPage = 0;
    double m_menuAnchorY = 0.;
    bool blockingMenu() const {
        return m_menu != Menu::None && !(m_menu == Menu::Quality && m_quality.systemManaged);
    }
    void setMenu(Menu menu);
    void drawMenu(ResponsiveHudCanvas &c, const QJsonObject &source, bool queuePage);
    void actionMenu(ResponsiveHudCanvas &c, bool queuePage, const QJsonObject &source);
    struct PlaybackMode {
        const char *key;
        const char *title;
        const char *symbol;
    };
    static constexpr PlaybackMode PlaybackModes[] = {
        {"off", "顺序播放", "list.number"},
        {"all", "列表循环", "repeat"},
        {"one", "单曲循环", "repeat.1"},
        {"shuffle", "随机播放", "shuffle"},
    };
    static int modeIndex(const QString &mode);
    static QString modeLabel(const QString &mode);
    static constexpr double SavedCompactTop = 174.;
    static constexpr double SavedHeaderTravel = 80.;
    static constexpr double SavedRowHeight = 76.;
    double savedListTop() const;
    double savedViewportTop() const;
    bool m_savedOverview = true;
    // 一级页和暂时被评论覆盖的队列只保存最近的滚动位置，切换来源或查询后不复用旧位置。
    struct PageOffset {
        QString scope;
        double scroll = 0.;
    };
    QHash<QString, PageOffset> m_pageOffsets;
    bool m_lyricsPage = false;
    bool m_followLyrics = true;
    // 主界面 tab 槽：选中项固定在第二行，滚动时整列带阻尼移动。
    static constexpr double ArchiveRowHeight = 48.;
    bool archiveSnapPending() const;
    bool m_archiveActive = false;
    int m_archiveCount = 0;
    QVector<int> m_archiveSourceIndices;
    double m_archiveOffset = 0;
    bool m_archiveDragging = false;
    bool m_archiveReleaseRequested = false;
    double m_archiveLastScroll = 0;
    std::optional<UiMotion::ReelCurve> m_archiveCurve;
    struct Indicator {
        double from = 0;
        double target = 0;
        double start = -1;
    };
    QHash<QString, Indicator> m_indicators;
    // 列表顶部在舞台坐标中的位置，供触摸手势判断从哪块区域开始滚动。
    double m_archiveListY = 0;
    int m_archiveSelection = -1;
    double m_archiveScrollTravel = 0.;
    QString m_archiveKey;
    int m_archiveSelected = -1;
    double m_unit = 1;
    double m_pageWidth = 393.;
    double m_height = 852;
    double m_scroll = 0;
    double m_previousListScroll = 0;
    double m_maximum = 0;
    double archiveScrollMaximum() const;
    void scrollDiscoverRail(const QString &group, double designDistance);
    struct ScrollFlick {
        HudScroll::Flick curve;
        QString discoverRail;
        bool settings = false;
    };
    std::optional<ScrollFlick> m_scrollFlick;
    QString m_scope;
    bool m_scopeChanged = false;
    QJsonObject m_fields;
    // 竖屏发现页的横向轨道状态只存在于移动布局；桌面共享卡片不读取这些字段。
    struct DiscoverRail {
        enum Style { Standard, Spotlight, Personal, Tracks };
        Style style = Standard;
        double width = 0.;
        double height = 0.;
        int rows = 1;
        double heading = 38.;
        double gap = 18.;
        double stride() const { return width + 12.; }
        double sectionHeight() const { return heading + height + gap; }
        double maximum(int count) const {
            const int columns = (count + rows - 1) / rows;
            return std::max(0., columns * stride() - 12. - 353.);
        }
    };
    static DiscoverRail discoverRail(const DiscoverMusicCard::Section &section, bool glass);
    QHash<QString, double> m_discoverHorizontal;
    QHash<QString, double> m_discoverHorizontalMaximum;
    QJsonArray m_discoverSwipeZones;
    QString m_discoverTabKey;
    // 歌词排版缓存：文档、注音、可用宽度或字号变化时重新换行。
    QJsonObject m_lyricDocument;
    QJsonArray m_lyricAnnotations;
    double m_lyricTextWidth = 0;
    double m_lyricFontScale = 1.;
    bool m_lyricTranslationVisible = true;
    int m_lyricLastIndex = -1;
    int m_lyricPrefetchIndex = -1;
    int m_lyricLineUpdates = 0;
    QVector<LyricPronunciation::Row> m_lyricRows;
    double m_lyricContentHeight = 0;
    // 复用的歌词滚动：与桌面歌词面板相同的曲线，不逐帧重排。
    double m_time = 0;
    bool m_reduced = false;
    double m_lyricScroll = 0;
    std::optional<double> m_lyricTarget;
    std::optional<UiMotion::ReelCurve> m_lyricCurve;
    std::optional<UiMotion::ReelCurve> m_scrollCurve;
    PlayerBar::State m_player;
    PlaybackQueueCard::Model m_queue;
    quint64 m_queueRevision = 0;
    CollectionDetailCard::Reorder m_queueDrag;
    QualityModel m_quality;
    AudioCacheCard::Model m_audioCache;
    std::optional<SongDetailCard::Model> m_song;
    std::optional<CollectionDetailCard::Model> m_collection;
    std::optional<DiscoverMusicCard::Model> m_discover;
    std::optional<SettingsPage> m_settings;
    double m_settingsMaximum = 0.;
    static constexpr double SettingsTransitionDuration = .24;
    int m_settingsDepth = -1;
    double m_settingsTransitionStart = -1.;
    double m_settingsDirection = 1.;
    QVector<ResponsiveHudContent::Item> m_auxiliary;
    struct SongLayout {
        double panelTop = 260;
        double panelTransition = 32;
        double infoTop = 116;
        double lyricsTop = 172;
        double progressTop = 382;
        double footerTop = 0;
        double bodyOffset = 0;
        int titleLines = 1;
        bool compact = false;
        double compactTitleTop = 0;
        double compactTitleSize = 0;
        double compactTitleSpacing = 1.2;
        double compactLikeSize = 20;
        double compactLikeTop = 0;
        double compactMetaTop = 0;
        double compactArtistSize = 12;
        double compactProgressTop = 0;
        double compactTransportCenter = 0;
    };
    SongLayout songLayout(Glyphs &glyphs) const;
    SongLayout m_songLayout;
    void player(ResponsiveHudCanvas &c, bool immersive, const QString &active, double seekFocus,
                bool nativeTabs, bool discoverAvailable = true);
    double archive(ResponsiveHudCanvas &c, const QJsonObject &source);
    static QString trackCounter(int index, int total);
    double archiveListTop(bool appleGlass = false) const;
    double song(ResponsiveHudCanvas &c, Glyphs &glyphs, const QJsonObject &source);
    void collectionHeader(ResponsiveHudCanvas &c, const QString &title);
    double collectionSummary(ResponsiveHudCanvas &c);
    double profileSummary(ResponsiveHudCanvas &c);
    double collectionRows(ResponsiveHudCanvas &c, double y);
    double m_collectionSummaryHeight = 0.;
    bool m_collectionSelecting = false;
    double m_collectionScroll = 0.;
    double discover(ResponsiveHudCanvas &c);
    double queue(ResponsiveHudCanvas &c, bool newScope, const QJsonObject &source);
    double queueModes(ResponsiveHudCanvas &c, const QJsonObject &source, double bottom);
    double upcomingQueue(ResponsiveHudCanvas &c, const QJsonObject &source);
    double qualityPage(ResponsiveHudCanvas &c, const QJsonObject &source);
    double audioCachePage(ResponsiveHudCanvas &c);
    void settings(ResponsiveHudCanvas &c, const QJsonObject &source);
    double pluginsPage(ResponsiveHudCanvas &c, const QJsonObject &source);
    double pluginDetailPage(ResponsiveHudCanvas &c, const QJsonObject &source);
    double pluginInstallPage(ResponsiveHudCanvas &c, const QJsonObject &source);
    void savedHeader(ResponsiveHudCanvas &c, const QJsonObject &s);
    double library(ResponsiveHudCanvas &c, const QJsonObject &source);
    double lyrics(ResponsiveHudCanvas &c, Glyphs &glyphs, const QJsonObject &source, double viewTop,
                  double viewBottom);
    double commentsHeader(ResponsiveHudCanvas &c, const QJsonObject &source);
    double commentsPage(ResponsiveHudCanvas &c, const QJsonObject &source);
};
