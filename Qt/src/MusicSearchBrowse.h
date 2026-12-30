#pragma once
#include "MusicApi.h"

class MusicLibrary;

// 搜索页浏览不占用发现页的 tab、分类或分页游标，也不写入关键字结果列。
class MusicSearchBrowse {
  public:
    explicit MusicSearchBrowse(MusicLibrary *store) : m_store(store) {
    }
    struct Category {
        QString id;
        QString name;
        QString tab;
        QString artwork;
        bool isPodcast() const { return id.startsWith("podcast:"); }
        // Apple Music 的全库榜单不带流派 ID，也不指定单个发现栏目。
        bool isCharts() const { return id.isEmpty() && tab.isEmpty(); }
    };
    struct Section {
        QString tab;
        QString label;
        QJsonArray items;
        QString error;
        int offset = 0;
        bool loading = false;
        bool more = true;
        bool expanded = false;
    };
    void ensure(bool retry = false);
    void reset();
    void select(int index);
    void load(int section);
    bool current() const;

    QVector<Category> categories;
    QVector<Section> sections;
    int podcastCount = 0;
    bool showingPodcasts = false;
    bool hasGroups() const { return podcastCount > 0 && podcastCount < categories.size(); }
    int selected = -1;
    bool loading = false;
    QString error;

  private:
    void assignArtwork();
    MusicApi::Valid valid() const;
    MusicLibrary *m_store;
    QString m_provider;
    quint64 m_account = 0;
    quint64 m_generation = 0;
    quint64 m_selection = 0;
    bool m_ready = false;
};
