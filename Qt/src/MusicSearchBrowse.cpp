#include "MusicSearchBrowse.h"
#include "MusicData.h"
#include "MusicLibrary.h"
#include "ProviderRegistry.h"
#include "SearchArtwork.h"
#include <QPointer>

bool MusicSearchBrowse::current() const {
    return m_ready && m_provider == m_store->provider && m_account == m_store->accountGeneration();
}

MusicApi::Valid MusicSearchBrowse::valid() const {
    return [this, owner = QPointer(m_store), token = m_generation] {
        return owner && token == m_generation && current();
    };
}

void MusicSearchBrowse::reset() {
    ++m_generation;
    m_ready = loading = false;
    selected = -1;
    podcastCount = 0;
    showingPodcasts = false;
    categories.clear();
    sections.clear();
    error.clear();
}

void MusicSearchBrowse::assignArtwork() {
    QStringList names;
    names.reserve(categories.size());
    for (const auto &category : std::as_const(categories)) {
        names.append(category.name);
        if (category.isPodcast()) {
            ++podcastCount;
        }
    }
    const auto keys = SearchArtwork::keys(names);
    for (int i = 0; i < categories.size(); ++i) {
        categories[i].artwork = keys.at(i);
    }
}

void MusicSearchBrowse::ensure(bool retry) {
    if (current() && (!retry || loading)) {
        return;
    }
    reset();
    m_ready = true;
    m_account = m_store->accountGeneration();
    m_provider = m_store->provider;
    const auto &registry = ProviderRegistry::instance();
    if (m_store->isLocal() || m_store->isSiren() || !registry.capability(m_provider, "discover", false)) {
        return;
    }
    if (!registry.capability(m_provider, "categories", false)) {
        for (const auto &value : registry.discoverTabs(m_provider)) {
            const auto tab = value.toObject();
            const auto id = tab["id"].toString();
            if (id == "playlists" || id == "charts" || id == "albums") {
                categories.append(Category{{}, tab["label"].toString(id), id});
            }
        }
        assignArtwork();
        return;
    }
    if (m_store->isAppleMusic()) {
        categories.append(Category{{}, QStringLiteral("热门榜单"), {}});
    }
    loading = true;
    // 布局首次可见时只登记任务，避免同步缓存命中在绘制中重入。
    m_store->host->schedule(0, [this, alive = valid()] {
        if (!alive()) {
            return;
        }
        m_store->api.call(
            "categories", {},
            [this](MusicReply reply) {
                loading = false;
                if (!reply.ok()) {
                    error = reply.error;
                } else {
                    QSet<QString> seen;
                    for (const auto &entry : reply.value.toArray()) {
                        const auto item = entry.toObject();
                        const auto id = item["id"].toString();
                        const auto name = item["name"].toString().trimmed();
                        if (id.isEmpty() || name.isEmpty() || seen.contains(id)) {
                            continue;
                        }
                        seen.insert(id);
                        categories.append(Category{id, name, "categories"});
                    }
                    assignArtwork();
                    if (seen.isEmpty()) {
                        error = QStringLiteral("暂无可浏览的分类");
                    }
                }
                m_store->host->invalidate();
            },
            alive);
    });
}

void MusicSearchBrowse::select(int index) {
    if (!current() || index < -1 || index >= categories.size()) {
        return;
    }
    ++m_selection;
    sections.clear();
    selected = index;
    if (index < 0) {
        return;
    }
    const auto &category = categories.at(index);
    if (m_store->isAppleMusic()) {
        sections = {{"charts", QStringLiteral("热门歌曲")},
                    {"albums", QStringLiteral("热门专辑")},
                    {"playlists", QStringLiteral("热门歌单")}};
    } else {
        sections = {{category.tab, category.name}};
    }
    for (int i = 0; i < sections.size(); ++i) {
        load(i);
    }
}

void MusicSearchBrowse::load(int index) {
    if (!current() || index < 0 || index >= sections.size()) {
        return;
    }
    auto &section = sections[index];
    if (section.loading || !section.more) {
        return;
    }
    section.loading = true;
    section.error.clear();
    const auto id = categories.at(selected).id;
    const auto filter = m_store->isAppleMusic() && !id.isEmpty() ? "genre:" + id : id;
    m_store->api.call(
        "discover", {section.tab, section.offset, filter},
        [this, index](MusicReply reply) {
            auto &page = sections[index];
            page.loading = false;
            if (!reply.ok()) {
                page.error = reply.error;
            } else {
                const auto data = reply.value.toObject();
                const auto items = data["items"].toArray();
                const auto count = data["rawCount"].toInt(int(items.size()));
                page.items = MusicData::unique(page.items, items);
                page.offset += std::max(0, count);
                page.more = count > 0 && data["more"].toBool();
            }
            m_store->host->invalidate();
        },
        [this, alive = valid(), token = m_selection] { return alive() && token == m_selection; });
}
