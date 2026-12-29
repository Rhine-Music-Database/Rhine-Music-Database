#include "NativeHud.h"
#include "DiscoverArtwork.h"
#include "MusicData.h"
#include <algorithm>
#include <cmath>

bool NativeHud::searchDetailOpen() const {
    const auto &browse = m_music->searchBrowse;
    return compactSearchOpen() && query.trimmed().isEmpty() && !searchEditing && browse.current() &&
           browse.selected >= 0;
}

// 坐标相对搜索视口。布局、键盘定位、裁剪与滚动共用相同的矩形。
double NativeHud::layoutSearchBrowse() {
    const auto &browse = m_music->searchBrowse;
    const auto unit = m_responsive.unit();
    const auto w = m_responsive.searchArea().width();
    const auto gap = 11. * unit;
    const auto touch = std::max(m_responsive.touchHeight(), 44. * textScale() * unit);
    const auto row = std::max(touch, 62. * unit * textScale());
    m_browseEntries.clear();
    double y = 3. * unit;
    const auto status = [&](const QString &label, const QString &action = {}) {
        m_browseEntries.append({{0., y, w, touch}, label, action});
        y += touch;
    };
    if (searchDetailOpen()) {
        for (int i = 0; i < browse.sections.size(); ++i) {
            const auto &section = browse.sections.at(i);
            if (browse.sections.size() > 1 && !section.loading && section.error.isEmpty() &&
                section.items.isEmpty() && !section.more) {
                continue;
            }
            const auto suffix = QString::number(i);
            const bool preview = browse.sections.size() > 1 && !section.expanded;
            if (browse.sections.size() > 1) {
                m_browseEntries.append({{0., y, w, touch}, section.label, {}, -1, {}, true});
                y += touch;
            }
            const int count = preview ? std::min(4, int(section.items.size())) : int(section.items.size());
            for (int j = 0; j < count; ++j) {
                const auto item = section.items.at(j).toObject();
                m_browseEntries.append({{0., y, w, row},
                                        item["title"].toString(),
                                        "browse:item:" + suffix + ":" + QString::number(j),
                                        -1,
                                        item});
                y += row;
            }
            if (section.loading) {
                status("正在加载…");
            } else if (!section.error.isEmpty()) {
                status(section.error);
                status("重试", "browse:more:" + suffix);
            } else if (count < section.items.size() || section.more) {
                status(count < section.items.size() ? "查看全部" : "加载更多", "browse:more:" + suffix);
            } else if (!count) {
                status("暂无内容");
            }
            y += gap;
        }
        if (m_browseEntries.isEmpty()) {
            status("暂无内容");
        }
    } else if (searchEditing || (browse.categories.isEmpty() && !browse.loading && browse.error.isEmpty() &&
                                 !m_music->isLocal() && !m_music->isSiren())) {
        const auto &history = m_music->searchHistory;
        if (!history.isEmpty()) {
            const auto clearWidth = std::max(touch, 56. * textScale() * unit);
            m_browseEntries.append({{0., y, w - clearWidth, touch}, "最近搜索", {}, -1, {}, true});
            m_browseEntries.append({{w - clearWidth, y, clearWidth, touch}, "清空", "browse:clear"});
            y += touch;
            for (int i = 0; i < history.size(); ++i) {
                const auto suffix = QString::number(i);
                m_browseEntries.append({{0., y, w - touch, touch}, history.at(i), "browse:recent:" + suffix});
                m_browseEntries.append({{w - touch, y, touch, touch}, "×", "browse:remove:" + suffix});
                y += touch;
            }
        } else if (searchEditing) {
            status("暂无最近搜索");
        }
    } else {
        const int columns = textScale() > 1.3 ? 1 : 2;
        const auto card = (w - gap * (columns - 1)) / columns;
        const auto h = card * 9. / 16.;
        for (int i = 0; i < browse.categories.size(); ++i) {
            const auto &category = browse.categories.at(i);
            m_browseEntries.append({{(i % columns) * (card + gap), y + (i / columns) * (h + gap), card, h},
                                    category.name,
                                    "browse:category:" + QString::number(i),
                                    i});
        }
        y += ((browse.categories.size() + columns - 1) / columns) * (h + gap);
        if (browse.loading) {
            status("正在加载分类…");
        } else if (!browse.error.isEmpty()) {
            status(browse.error);
            status("重新加载分类", "browse:retry");
        }
    }
    return m_browseEntries.isEmpty() ? 0. : y + gap;
}

void NativeHud::drawSearchBrowse() {
    const auto &browse = m_music->searchBrowse;
    const auto u = m_responsive.unit();
    const auto viewport = compactSearchViewport();
    const auto offset = m_responsive.searchOffset();
    const auto centerLabel = [&](const QRectF &rect, const QString &label, double size, const QString &weight,
                                 QJsonArray color = {}) {
        text(fit(label, size * u, rect.width(), weight), rect.left(),
             rect.center().y() - size * u * textScale() / 2., size * u, weight, 0, color);
    };
    if (searchDetailOpen()) {
        const auto field = compactSearchInput();
        const QRectF back(viewport.x(), field.y(), m_responsive.touchHeight(), field.height());
        hit(back.x(), back.y(), back.width(), back.height(), "browse:back", "返回分类");
        save();
        translate(back.left() + 4. * u, back.center().y() - 10. * u);
        scale(u, u);
        op({"path", "M 14 2 L 6 10 L 14 18", 2.4, ink()});
        restore();
        const auto title = fit(browse.categories.at(browse.selected).name, 22. * u,
                               viewport.right() - back.right(), "bold");
        centeredText(title, back.right(), back.center().y(), 22. * u, "bold");
    }
    const auto start = hits.size();
    save();
    clip(viewport.x(), viewport.y(), viewport.width(), viewport.height());
    if (!reduced && lastTime - m_browseTransition < .16) {
        alpha(std::clamp((lastTime - m_browseTransition) / .16, 0., 1.));
    }
    const QRectF window(0., offset, viewport.width(), viewport.height());
    QStringList urls;
    for (const auto &entry : std::as_const(m_browseEntries)) {
        if (!entry.item.isEmpty() && entry.bounds.intersects(window)) {
            const auto cover = entry.item["cover"].toString();
            if (!cover.isEmpty()) {
                urls.append(cover);
            }
        }
    }
    if (!urls.isEmpty() && !m_browseArtwork) {
        m_browseArtwork = new DiscoverArtwork(m_host, this, 128);
    }
    if (m_browseArtwork) {
        m_browseArtwork->show(m_music->provider + ":" + QString::number(m_music->accountGeneration()) + ":" +
                                  QString::number(browse.selected),
                              urls);
    }
    const QJsonArray white{1., 1., 1., 1.};
    auto muted = ink();
    muted[3] = .74;
    for (int i = 0; i < m_browseEntries.size(); ++i) {
        const auto &entry = m_browseEntries.at(i);
        if (!entry.bounds.intersects(window)) {
            continue;
        }
        const auto r = entry.bounds.translated(viewport.x(), viewport.y() - offset);
        const bool remove = entry.action.startsWith("browse:remove:");
        if (i == m_browseFocus) {
            op({"fill-path", HudUi::roundedRectPath(r, 12. * u), ink()});
        }
        const auto color = i == m_browseFocus ? (dark ? QJsonArray{0, 0, 0, 1} : white) : ink();
        if (entry.category >= 0) {
            const auto tile = i == m_browseFocus ? r.adjusted(3 * u, 3 * u, -3 * u, -3 * u) : r;
            op({"rounded-image", browse.categories.at(entry.category).artwork, tile.x(), tile.y(), tile.width(), tile.height(),
                12. * u, true});
            text(fit(entry.label, 16. * u, tile.width() - 22. * u, "bold"), tile.x() + 11. * u,
                 tile.bottom() - (11. + 16. * textScale()) * u, 16. * u, "bold", 0., white);
        } else if (!entry.item.isEmpty()) {
            const auto cover =
                m_browseArtwork ? m_browseArtwork->image(entry.item["cover"].toString()) : QString();
            const auto edge = 46. * u;
            const QRectF coverRect(r.x(), r.center().y() - edge / 2., edge, edge);
            if (!cover.isEmpty()) {
                op({"rounded-image", cover, coverRect.x(), coverRect.y(), edge, edge, 7. * u, true});
            } else {
                op({"fill-path", HudUi::roundedRectPath(coverRect, 7. * u), QJsonArray{.5, .5, .5, .18}});
                centerLabel(coverRect.adjusted(15 * u, 0, 0, 0), "♪", 18., "demibold", color);
            }
            const auto label = r.adjusted(58. * u, 0., -6. * u, 0.);
            centerLabel(label.translated(0., -10. * u * textScale()), entry.label, 16., "demibold", color);
            centerLabel(label.translated(0., 11. * u * textScale()), MusicData::searchSubtitle(entry.item),
                        13., "regular", i == m_browseFocus ? color : muted);
        } else {
            centerLabel(r.adjusted(remove ? r.width() / 2. - 6. * u : 4. * u, 0, -4. * u, 0), entry.label,
                        remove          ? 21.
                        : entry.heading ? 18.
                                        : 15.,
                        entry.heading ? "bold" : "regular", color);
        }
        if (!entry.action.isEmpty()) {
            const auto label = remove ? "删除最近搜索 " + m_browseEntries.at(i - 1).label : entry.label;
            hit(r.x(), r.y(), r.width(), r.height(), entry.action, label);
        }
    }
    restore();
    HudScroll::clipHits(hits, int(start), viewport);
}

void NativeHud::searchBrowseAction(const QString &action) {
    if (!compactSearchOpen() || closing) {
        return;
    }
    auto &browse = m_music->searchBrowse;
    const auto parts = action.split(':');
    const auto command = parts.value(1);
    bool ok = false;
    const int index = parts.value(2).toInt(&ok);
    const auto enter = [&] {
        m_browseFocus = -1;
        m_browseTransition = lastTime;
        resetResultViews();
    };
    if (command == "cancel" || command == "back") {
        if (searchDetailOpen()) {
            browse.select(-1);
        }
        if (!query.isEmpty()) {
            setQuery({}, true);
        }
        searchEditing = false;
        enter();
        m_restoreBrowseOffset = true;
    } else if (command == "edit" && !searchDetailOpen()) {
        if (!searchEditing && query.trimmed().isEmpty()) {
            m_browseGridOffset = m_responsive.searchOffset() / m_responsive.unit();
            enter();
        }
        searchEditing = true;
    } else if (command == "suggest" && ok && searchEditing && index >= 0 &&
               index < m_music->suggestions.size()) {
        setQuery(m_music->suggestions.at(index), true);
    } else if (!query.trimmed().isEmpty() || !browse.current()) {
        return;
    } else if (command == "retry" && !searchDetailOpen()) {
        browse.ensure(true);
    } else if (command == "category" && ok && !searchEditing && !searchDetailOpen() && index >= 0 &&
               index < browse.categories.size()) {
        m_browseGridOffset = m_responsive.searchOffset() / m_responsive.unit();
        browse.select(index);
        enter();
    } else if (command == "clear") {
        m_music->removeSearchHistory(-1);
        m_browseFocus = -1;
    } else if (ok && (command == "recent" || command == "remove") && index >= 0 &&
               index < m_music->searchHistory.size()) {
        if (command == "recent") {
            setQuery(m_music->searchHistory.at(index), true);
        } else {
            m_music->removeSearchHistory(index);
        }
        m_browseFocus = -1;
    } else if (ok && searchDetailOpen() && index >= 0 && index < browse.sections.size()) {
        auto &section = browse.sections[index];
        if (command == "more") {
            if (!section.expanded && browse.sections.size() > 1 && section.items.size() > 4) {
                section.expanded = true;
            } else {
                browse.load(index);
            }
            m_browseFocus = -1;
        } else if (command == "item") {
            const int position = parts.value(3).toInt(&ok);
            if (!ok || position < 0 || position >= section.items.size()) {
                return;
            }
            const auto item = section.items.at(position).toObject();
            if (item["provider"].toString(m_music->provider) != m_music->provider) {
                return;
            }
            if (item["kind"] == "song") {
                QJsonArray songs;
                for (const auto &row : std::as_const(section.items)) {
                    const auto song = row.toObject();
                    if (song["kind"] == "song" &&
                        song["provider"].toString(m_music->provider) == m_music->provider) {
                        songs.append(song);
                    }
                }
                if (!m_music->openArchiveSnapshot(browse.categories.at(browse.selected).name, songs, item,
                                                  true)) {
                    m_music->player.play(item, songs);
                }
            } else if (!m_music->openSearchCollection(item)) {
                m_music->enterDirectory(item);
            }
            if (lyricsMode) {
                lyricsMode = false;
                m_music->followPlaybackForLyrics = false;
                suspendLyricsControls();
                m_lyricsBrowse.reset();
            }
            tab = "overview";
            resetTrackOffset();
            bodyOffset = 0;
            closeModal();
        }
    }
    m_host->invalidate();
}

bool NativeHud::searchBrowseKey(const QString &key) {
    if (key == "Escape" && (searchDetailOpen() || searchEditing || !query.isEmpty())) {
        searchBrowseAction("browse:cancel");
        return true;
    }
    if (!query.trimmed().isEmpty() || m_browseEntries.isEmpty() || !m_music->searchBrowse.current()) {
        return false;
    }
    if (key == "Enter" && m_browseFocus >= 0 && m_browseFocus < m_browseEntries.size()) {
        const auto action = m_browseEntries.at(m_browseFocus).action;
        searchBrowseAction(action);
        return true;
    }
    const bool forward = key == "Tab" || key == "ArrowDown" || key == "ArrowRight";
    if (!forward && key != "Backtab" && key != "ArrowUp" && key != "ArrowLeft") {
        return false;
    }
    const int size = int(m_browseEntries.size());
    const int step = forward ? 1 : -1;
    int index = m_browseFocus < 0 && !forward ? 0 : m_browseFocus;
    if (m_browseFocus >= 0 && index < size && m_browseEntries.at(index).category >= 0 && textScale() <= 1.3 &&
        (key == "ArrowDown" || key == "ArrowUp")) {
        index += step;
    }
    for (int i = 0; i < size; ++i) {
        index = (index + step + size) % size;
        const auto &entry = m_browseEntries.at(index);
        if (!entry.action.isEmpty()) {
            m_browseFocus = index;
            m_responsive.revealSearchRow(entry.bounds.top(), entry.bounds.bottom(),
                                         compactSearchViewport().height());
            m_host->invalidate();
            break;
        }
    }
    return true;
}
