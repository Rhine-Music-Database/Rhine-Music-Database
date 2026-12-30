#include "PlaybackQueue.h"
#include "MusicApi.h"
#include "ProviderRegistry.h"
#include <QBitArray>
#include <QPointer>
#include <QRandomGenerator>
#include <QSet>
#include <algorithm>

namespace {
// 与目录分页一致，避免单次请求携带过多 ID。
constexpr int FetchBatchSize = 100;

/** 去重并剔除无效条目，队列只接受完整歌曲。 */
QJsonArray sanitized(const QJsonArray &values) {
    QJsonArray result;
    QSet<QString> seen;
    for (const auto &value : values) {
        const auto track = value.toObject();
        if (track["kind"] != "song" || track["id"].toString().isEmpty()) {
            continue;
        }
        const auto key = PlaybackQueue::identity(track);
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);
        result.append(track);
    }
    return result;
}

QString trackKey(const QJsonValue &value) {
    return PlaybackQueue::identity(value.toObject());
}

// 补页前后同一行的绝对位置可能改变，用同曲目在队列中第几次出现来定位。
int occurrenceAt(const QJsonArray &items, int row) {
    if (row < 0 || row >= items.size()) {
        return 0;
    }
    const auto key = trackKey(items.at(row));
    int occurrence = 0;
    for (int i = 0; i < row; ++i) {
        if (trackKey(items.at(i)) == key) {
            ++occurrence;
        }
    }
    return occurrence;
}

// 老存档的顺序只有歌曲身份。对同一首歌的后续行额外保存出现序号，
// 这样第二个 A 被固定到随机队首时，退出随机仍能找到原来的第二行。
QJsonArray orderKeys(const QJsonArray &items, const QList<int> &rows) {
    QHash<QString, int> counts;
    QJsonArray keys;
    for (const auto &item : items) {
        const auto key = trackKey(item);
        const int occurrence = counts[key]++;
        if (occurrence == 0) {
            keys.append(key);
        } else {
            keys.append(QJsonObject{{"key", key}, {"occurrence", occurrence}});
        }
    }
    QJsonArray result;
    for (int row : rows) {
        result.append(keys.at(row));
    }
    return result;
}

QList<int> orderedRows(const QJsonArray &values, const QJsonArray &order, const auto &keyFor) {
    QHash<QString, QList<int>> rows;
    if (!order.isEmpty()) {
        for (int row = 0; row < values.size(); ++row) {
            rows[keyFor(values.at(row))].append(row);
        }
    }
    QBitArray placed(values.size());
    QList<int> result;
    result.reserve(values.size());
    QHash<QString, int> legacyOccurrences;
    for (const auto &entry : order) {
        const auto key = entry.isString() ? entry.toString() : entry.toObject()["key"].toString();
        const auto matches = rows.constFind(key);
        if (matches == rows.cend()) {
            continue;
        }
        // 旧版保存为重复的纯字符串，按它们在存档中的先后逐行匹配。
        int occurrence = 0;
        if (entry.isObject()) {
            occurrence = entry.toObject()["occurrence"].toInt(-1);
        } else if (matches->size() > 1) {
            occurrence = legacyOccurrences[key]++;
        }
        const auto row = matches->value(occurrence, -1);
        if (row >= 0 && !placed.testBit(row)) {
            placed.setBit(row);
            result.append(row);
        }
    }
    for (int row = 0; row < values.size(); ++row) {
        if (!placed.testBit(row)) {
            result.append(row);
        }
    }
    return result;
}

QJsonArray orderedEntries(const QJsonArray &values, const QJsonArray &order, const auto &keyFor,
                          int *selectedRow = nullptr) {
    if (order.isEmpty()) {
        return values;
    }
    const auto rows = orderedRows(values, order, keyFor);
    if (selectedRow) {
        *selectedRow = int(rows.indexOf(*selectedRow));
    }
    QJsonArray result;
    for (int row : rows) {
        result.append(values.at(row));
    }
    return result;
}

} // namespace

PlaybackQueue::PlaybackQueue(MusicApi *api, QObject *parent) : QObject(parent), m_api(api) {
}

QString PlaybackQueue::identity(const QJsonObject &track) {
    return track["provider"].toString() + ":" + track["id"].toString();
}

const QJsonArray &PlaybackQueue::items() const {
    return m_items;
}

int PlaybackQueue::size() const {
    return int(m_items.size());
}

bool PlaybackQueue::isEmpty() const {
    return m_items.isEmpty();
}

QJsonObject PlaybackQueue::at(int row) const {
    if (row < 0 || row >= m_items.size()) {
        return {};
    }
    return m_items.at(row).toObject();
}

int PlaybackQueue::index() const {
    return m_index;
}

QJsonObject PlaybackQueue::current() const {
    return at(m_index);
}

const QString &PlaybackQueue::collectionKey() const {
    return m_collectionKey;
}

int PlaybackQueue::indexOf(const QJsonObject &track) const {
    const auto key = identity(track);
    for (int row = 0; row < m_items.size(); ++row) {
        if (identity(m_items.at(row).toObject()) == key) {
            return row;
        }
    }
    return -1;
}

int PlaybackQueue::indexOfId(const QString &id) const {
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items.at(row).toObject()["id"].toString() == id) {
            return row;
        }
    }
    return -1;
}

int PlaybackQueue::nativePlaybackIndex(const QString &id, const QString &mode, int reportedRow) const {
    // 原生队列可能在两次轮询之间推进多行。编辑队列后，旧行号仍须和当前曲目核对。
    if (reportedRow >= 0 && reportedRow < size() && at(reportedRow)["id"] == id) {
        return reportedRow;
    }
    const int expected = nextIndex(mode);
    return at(expected)["id"].toString() == id ? expected : indexOfId(id);
}

bool PlaybackQueue::isLoading() const {
    return m_snapshotLoading || (m_loading && sameRequestScope());
}

bool PlaybackQueue::sameRequestScope() const {
    return !m_api || (m_api->provider == m_requestProvider && m_api->accountEpoch() == m_requestEpoch);
}

void PlaybackQueue::cancelLoad() {
    ++m_generation;
    m_loading = false;
    m_snapshotLoading = false;
    m_pendingShuffle = false;
    m_pendingNext.clear();
    m_ids = {};
    m_missing = {};
    m_resolved.clear();
    m_collectionKey.clear();
    m_collectionTemporary = false;
    m_collectionOrder = {};
    m_selectedKey.clear();
}

void PlaybackQueue::publish(const QJsonArray &values, const QString &selectedKey, int occurrence) {
    m_items = values;
    m_index = -1;
    if (!selectedKey.isEmpty()) {
        for (int row = 0; row < m_items.size(); ++row) {
            if (trackKey(m_items.at(row)) == selectedKey && occurrence-- == 0) {
                m_index = row;
                break;
            }
        }
    }
    emit changed();
}

void PlaybackQueue::replace(const QJsonArray &values, const QJsonObject &selected) {
    cancelLoad();
    m_orderBeforeShuffle = {};
    publish(sanitized(values), selected.isEmpty() ? QString() : identity(selected));
}

void PlaybackQueue::syncSnapshot(const QJsonArray &values, int row, const QString &collectionKey,
                                 bool temporary, bool loading) {
    cancelLoad();
    m_orderBeforeShuffle = {};
    // 服务已生成可播放队列。当前曲也能再次排到下一首，去重会让后续操作的行号错位。
    m_items = values;
    m_snapshotLoading = loading;
    m_index = row >= 0 && row < m_items.size() ? row : -1;
    m_collectionKey = collectionKey;
    m_collectionTemporary = temporary;
}

void PlaybackQueue::select(int row) {
    moveTo(row);
}

void PlaybackQueue::selectTrack(const QJsonObject &track) {
    const auto key = identity(track);
    if (m_index >= 0 && m_index < m_items.size() && identity(at(m_index)) == key) {
        return;
    }
    const auto found = indexOf(track);
    if (found >= 0) {
        moveTo(found);
        return;
    }
    if (track["kind"] == "song" && !track["id"].toString().isEmpty()) {
        if (!m_orderBeforeShuffle.isEmpty() && !m_orderBeforeShuffle.contains(key)) {
            m_orderBeforeShuffle.append(key);
        }
        m_items.append(track);
        m_index = int(m_items.size()) - 1;
        m_selectedKey = key;
        emit changed();
    }
}

// 未补全的 ID 不占可见行号。按同曲出现次数找到它在完整列表中的位置。
int PlaybackQueue::loadingRow(int row) const {
    if (row < 0) {
        return -1;
    }
    const auto id = at(row)["id"].toString();
    int occurrence = occurrenceAt(m_items, row);
    for (int i = 0; i < m_ids.size(); ++i) {
        if (m_ids.at(i) == id && occurrence-- == 0) {
            return i;
        }
    }
    return -1;
}

bool PlaybackQueue::enqueueNext(const QJsonArray &tracks) {
    return insertTracks(tracks, true);
}

bool PlaybackQueue::enqueue(const QJsonObject &track, bool next) {
    return insertTracks({track}, next);
}

/** 单曲与批量入队共用一次发布，同时维护补页中的 ID 顺序和随机前的顺序。 */
bool PlaybackQueue::insertTracks(const QJsonArray &tracks, bool next) {
    if (tracks.isEmpty()) {
        return false;
    }
    QSet<QString> keys;
    for (const auto &value : tracks) {
        const auto song = value.toObject();
        const auto key = identity(song);
        if (song["kind"] != "song" || song["id"].toString().isEmpty() || keys.contains(key) ||
            (m_api && ((m_api->provider == "local") != (song["provider"] == "local")))) {
            return false;
        }
        keys.insert(key);
    }
    // 当前行不能被移动。同曲已排过一次时移动那一行，否则新增一次播放。
    const auto insertBatch = [&](const QJsonArray &values, int currentRow, const auto &keyFor,
                                 const auto &convert, QList<int> *positions = nullptr) {
        QJsonArray result;
        auto remaining = keys;
        const int after = next ? currentRow : int(values.size()) - 1;
        for (int row = -1; row < values.size(); ++row) {
            if (row >= 0 && (row == currentRow || !remaining.remove(keyFor(values.at(row))))) {
                if (positions) {
                    (*positions)[row] = int(result.size());
                }
                result.append(values.at(row));
            }
            if (row == after) {
                for (const auto &song : tracks) {
                    result.append(convert(song.toObject()));
                }
            }
        }
        return result;
    };
    if (m_loading) {
        const auto keyForId = [this](QJsonValue id) { return m_provider + ":" + id.toString(); };
        m_ids = insertBatch(m_ids, loadingRow(m_index), keyForId,
                            [](const QJsonObject &song) { return song["id"]; });
        if (next && m_pendingShuffle) {
            m_pendingNext.unite(keys);
        } else {
            m_pendingNext.subtract(keys);
        }
        for (const auto &song : tracks) {
            m_resolved.insert(keyForId(song.toObject()["id"]), song.toObject());
        }
    }
    QList<int> positions(size(), -1);
    auto items =
        insertBatch(m_items, m_index, trackKey, [](const QJsonObject &song) { return song; }, &positions);
    const int currentRow = positions.value(m_index, -1);
    if (!m_orderBeforeShuffle.isEmpty()) {
        QList<int> original;
        for (int row : orderedRows(m_items, m_orderBeforeShuffle, trackKey)) {
            if (positions.at(row) >= 0) {
                original.append(positions.at(row));
            }
        }
        const int first = next ? currentRow + 1 : int(items.size() - tracks.size());
        const int insertAt = next ? int(original.indexOf(currentRow)) + 1 : int(original.size());
        original.insert(insertAt, tracks.size(), 0);
        for (int i = 0; i < tracks.size(); ++i) {
            original[insertAt + i] = first + i;
        }
        m_orderBeforeShuffle = orderKeys(items, original);
    }
    m_items = items;
    m_index = currentRow;
    emit changed();
    return true;
}

bool PlaybackQueue::remove(int row) {
    if (row < 0 || row >= m_items.size() || row == m_index) {
        return false;
    }
    if (m_loading) {
        m_pendingNext.remove(identity(at(row)));
        const auto pending = loadingRow(row);
        if (pending >= 0) {
            m_ids.removeAt(pending);
        }
    }
    QList<int> original;
    if (!m_orderBeforeShuffle.isEmpty()) {
        original = orderedRows(m_items, m_orderBeforeShuffle, trackKey);
        original.removeOne(row);
        for (int &index : original) {
            if (index > row) {
                --index;
            }
        }
    }
    m_items.removeAt(row);
    if (!m_orderBeforeShuffle.isEmpty()) {
        m_orderBeforeShuffle = orderKeys(m_items, original);
    }
    if (row < m_index) {
        --m_index;
    }
    emit changed();
    return true;
}

bool PlaybackQueue::moveUpcoming(int from, int to) {
    // 补全中的队列还会按 ID 顺序重新发布。随机模式只调整本轮，退出时仍恢复原顺序。
    if (m_loading || m_snapshotLoading || from <= m_index || to <= m_index || from >= size() ||
        to >= size() || from == to) {
        return false;
    }
    QList<int> original;
    if (!m_orderBeforeShuffle.isEmpty()) {
        // 只有越过同曲的另一行时才会改变出现序号，常规拖动不重建整份顺序。
        const auto key = trackKey(m_items.at(from));
        const auto first = m_items.cbegin() + std::min(from + 1, to);
        const auto last = m_items.cbegin() + std::max(from, to + 1);
        if (std::any_of(first, last, [&](const auto &value) { return trackKey(value) == key; })) {
            original = orderedRows(m_items, m_orderBeforeShuffle, trackKey);
        }
        for (int &index : original) {
            if (index == from) {
                index = to;
            } else if (index > from && index <= to) {
                --index;
            } else if (index < from && index >= to) {
                ++index;
            }
        }
    }
    const auto track = m_items.takeAt(from);
    m_items.insert(to, track);
    if (!original.isEmpty()) {
        m_orderBeforeShuffle = orderKeys(m_items, original);
    }
    emit changed();
    return true;
}

void PlaybackQueue::updateCurrent(const QJsonObject &track) {
    if (m_index < 0 || m_index >= m_items.size() || identity(at(m_index)) != identity(track)) {
        return;
    }
    m_items.replace(m_index, track);
    emit changed();
}

void PlaybackQueue::clearUpcoming(const QJsonObject &current) {
    cancelLoad();
    m_orderBeforeShuffle = {};
    if (current.isEmpty() || current["kind"] != "song") {
        m_items = {};
        m_index = -1;
    } else {
        m_items = QJsonArray{current};
        m_index = 0;
    }
    emit changed();
}

void PlaybackQueue::clear() {
    cancelLoad();
    m_orderBeforeShuffle = {};
    m_items = {};
    m_index = -1;
    emit changed();
}

void PlaybackQueue::moveTo(int row) {
    if (row < 0 || row >= m_items.size() || row == m_index) {
        return;
    }
    m_index = row;
    m_selectedKey = identity(at(row));
    emit changed();
}

void PlaybackQueue::setShuffle(bool enabled, bool reshuffle) {
    m_shuffle = enabled;
    if (enabled) {
        if (reshuffle) {
            if (m_loading) {
                m_pendingShuffle = true;
            } else {
                shuffle();
            }
        }
        return;
    }
    m_pendingShuffle = false;
    m_pendingNext.clear();
    if (m_orderBeforeShuffle.isEmpty()) {
        return;
    }
    if (m_loading) {
        const auto keyForId = [this](const QJsonValue &id) { return m_provider + ':' + id.toString(); };
        m_ids = orderedEntries(m_ids, m_orderBeforeShuffle, keyForId);
        m_missing = orderedEntries(m_missing, m_orderBeforeShuffle, keyForId);
    }
    m_items = orderedEntries(m_items, m_orderBeforeShuffle, trackKey, &m_index);
    m_orderBeforeShuffle = {};
    emit changed();
}

/** 打乱一次可见队列，当前曲目固定在本轮起点；加载中的队列等全部曲目补全后再统一打乱。 */
void PlaybackQueue::shuffle() {
    if (m_loading) {
        m_pendingShuffle = true;
        return;
    }
    m_pendingShuffle = false;
    auto original = orderedRows(m_items, m_orderBeforeShuffle, trackKey);
    // 按行号打乱，只固定当前行和补页期间手动指定的下一批，不能跳过同曲的其他行。
    QList<int> rows;
    rows.reserve(size());
    if (m_index >= 0) {
        rows.append(m_index);
    }
    int next = m_index + 1;
    while (next < size() && m_pendingNext.contains(trackKey(m_items.at(next)))) {
        rows.append(next++);
    }
    m_pendingNext.clear();
    const int fixed = int(rows.size());
    for (int row = 0; row < size(); ++row) {
        if (row < m_index || row >= next) {
            rows.append(row);
        }
    }
    std::shuffle(rows.begin() + fixed, rows.end(), *QRandomGenerator::global());
    QList<int> positions(size());
    QJsonArray shuffled;
    for (int row : rows) {
        positions[row] = int(shuffled.size());
        shuffled.append(m_items.at(row));
    }
    for (auto &row : original) {
        row = positions.at(row);
    }
    m_orderBeforeShuffle = orderKeys(shuffled, original);
    m_items = shuffled;
    m_index = m_index < 0 ? -1 : 0;
    emit changed();
}

QJsonArray PlaybackQueue::orderBeforeShuffle() const {
    return m_orderBeforeShuffle;
}

int PlaybackQueue::nextIndex(const QString &mode) const {
    if (m_items.isEmpty()) {
        return -1;
    }
    const auto count = int(m_items.size());
    if (mode == "one") {
        return std::max(m_index, 0);
    }
    const auto next = m_index + 1;
    return mode == "off" && next >= count ? -1 : next % count;
}

int PlaybackQueue::navigate(int direction, const QString &mode) {
    if (m_items.isEmpty()) {
        return -1;
    }
    // 单曲循环的前后项都指向当前歌曲，手动切换与播放结束共用同一索引。
    if (mode == "one") {
        return m_index >= 0 ? m_index : 0;
    }
    if (direction == 1) {
        const auto selected = nextIndex(mode);
        if (selected >= 0) {
            moveTo(selected);
        }
        return selected;
    }
    const auto count = int(m_items.size());
    auto selected = m_index + direction;
    if (selected >= count && mode == "off") {
        return -1;
    }
    selected = (selected % count + count) % count;
    moveTo(selected);
    return selected;
}

void PlaybackQueue::selectCollectionTrack(const QString &key, const QJsonArray &ids, const QJsonArray &known,
                                          const QJsonObject &track, bool restart, bool temporary) {
    auto order = ids;
    if (order.isEmpty()) {
        for (const auto &value : known) {
            order.append(identity(value.toObject()));
        }
    }
    if (!restart && !key.isEmpty() && key == m_collectionKey && order == m_collectionOrder && sameRequestScope()) {
        m_collectionTemporary = temporary;
        const auto id = track["id"];
        if (m_loading && track["kind"] == "song" && !id.toString().isEmpty()) {
            if (!m_ids.contains(id)) {
                m_ids.append(id);
            }
            const auto resolvedKey = m_provider + ":" + id.toString();
            if (!m_resolved.contains(resolvedKey)) {
                m_resolved.insert(resolvedKey, track);
            }
        }
        selectTrack(track);
        return;
    }

    replace(known, track);
    selectTrack(track);
    m_collectionKey = key;
    m_collectionTemporary = temporary;
    m_collectionOrder = std::move(order);
    loadTracks(ids, known, m_shuffle);
}

void PlaybackQueue::load(const QJsonArray &ids, const QJsonArray &known) {
    cancelLoad();
    loadTracks(ids, known);
}

void PlaybackQueue::loadTracks(const QJsonArray &ids, const QJsonArray &known, bool shuffleWhenLoaded,
                               std::optional<int> restoredOccurrence) {
    m_requestProvider = m_api ? m_api->provider : QString();
    m_requestEpoch = m_api ? m_api->accountEpoch() : 0;
    m_provider = m_requestProvider.isEmpty() ? ProviderRegistry::instance().fallbackId() : m_requestProvider;
    if (m_index >= 0 && m_index < m_items.size()) {
        m_selectedKey = identity(m_items.at(m_index).toObject());
    }
    QSet<QString> seen;
    const auto appendID = [this, &seen](const QString &id, bool allowRepeated = false) {
        if (id.isEmpty()) {
            return;
        }
        const auto key = m_provider + ":" + id;
        if (!allowRepeated && seen.contains(key)) {
            return;
        }
        seen.insert(key);
        m_ids.append(id);
    };
    // 歌单导入按 ID 去重，存档中的 ID 顺序则是用户编辑后的实际播放次数。
    for (const auto &value : ids) {
        appendID(value.toString(), restoredOccurrence.has_value());
    }
    // 已在队列中的完整曲目（例如刚插入的当前曲）必须保留，不能被补全过程挤掉。
    const auto absorb = [this, &appendID](const QJsonArray &values) {
        for (const auto &value : values) {
            const auto track = value.toObject();
            if (track["kind"] != "song" || track["id"].toString().isEmpty()) {
                continue;
            }
            m_resolved.insert(m_provider + ":" + track["id"].toString(), track);
            appendID(track["id"].toString());
        }
    };
    absorb(orderedEntries(m_items, m_orderBeforeShuffle, trackKey));
    absorb(known);
    m_missing = {};
    for (const auto &value : m_ids) {
        const auto key = m_provider + ":" + value.toString();
        if (seen.remove(key) && !m_resolved.contains(key)) {
            m_missing.append(value);
        }
    }
    m_loading = m_api && !m_missing.isEmpty();
    m_pendingShuffle = shuffleWhenLoaded && m_shuffle && m_loading;
    const auto generation = m_generation;
    if (restoredOccurrence) {
        publish(orderedResolved(), m_selectedKey, *restoredOccurrence);
    } else {
        publishResolved();
    }
    if (generation == m_generation) {
        if (m_loading) {
            fetchNext();
        } else if (shuffleWhenLoaded && m_shuffle) {
            shuffle();
        }
    }
}

QJsonArray PlaybackQueue::orderedResolved() const {
    QJsonArray result;
    for (const auto &value : m_ids) {
        const auto track = m_resolved.value(m_provider + ":" + value.toString());
        if (!track.isEmpty()) {
            result.append(track);
        }
    }
    return result;
}

void PlaybackQueue::publishResolved() {
    // 补全期间用户可能换曲，优先使用当前索引对应的歌曲身份。
    auto selected = m_selectedKey;
    if (m_index >= 0 && m_index < m_items.size()) {
        selected = identity(at(m_index));
    }
    publish(orderedResolved(), selected, occurrenceAt(m_items, m_index));
}

void PlaybackQueue::fetchNext() {
    QJsonArray batch;
    QJsonArray rest;
    for (const auto &id : m_missing) {
        if (m_resolved.contains(m_provider + ":" + id.toString())) {
            continue;
        }
        if (batch.size() < FetchBatchSize) {
            batch.append(id);
        } else {
            rest.append(id);
        }
    }
    m_missing = rest;
    if (batch.isEmpty()) {
        const bool shouldShuffle = m_pendingShuffle && m_shuffle;
        m_loading = false;
        m_pendingShuffle = false;
        publishResolved();
        if (shouldShuffle) {
            shuffle();
        }
        return;
    }
    const auto generation = m_generation;
    m_api->call(
        "songs", {QJsonValue(batch)},
        [this, generation](MusicReply result) {
            if (generation != m_generation) {
                return;
            }
            if (!sameRequestScope()) {
                cancelLoad();
                emit changed();
                return;
            }
            // 保留已解析曲目。连续选曲不自动重试失败的补全。
            if (!result.ok()) {
                m_loading = false;
                m_pendingShuffle = false;
                m_pendingNext.clear();
                publishResolved();
                return;
            }
            for (const auto &value : result.value.toArray()) {
                const auto track = value.toObject();
                if (track["kind"] == "song" && !track["id"].toString().isEmpty()) {
                    const auto key = m_provider + ":" + track["id"].toString();
                    if (!m_resolved.contains(key)) {
                        m_resolved.insert(key, track);
                    }
                }
            }
            publishResolved();
            if (generation == m_generation) {
                fetchNext();
            }
        },
        [owner = QPointer(this), generation] { return owner && owner->m_generation == generation; });
}

void PlaybackQueue::restore(const QJsonArray &saved, int savedIndex, bool hydrate,
                            const QString &collectionKey, bool temporary,
                            const QJsonArray &orderBeforeShuffle) {
    cancelLoad();
    m_orderBeforeShuffle = {};
    m_items = {};
    m_index = -1;
    QJsonArray ids;
    for (int row = 0; row < saved.size(); ++row) {
        const auto track = saved.at(row).toObject();
        if (track["kind"] != "song" || track["id"].toString().isEmpty()) {
            continue;
        }
        ids.append(track["id"]);
        if (!track["deferred"].toBool()) {
            if (row == savedIndex) {
                m_index = size();
            }
            m_items.append(track);
        }
    }
    if (m_shuffle) {
        m_orderBeforeShuffle = orderBeforeShuffle;
    }
    m_collectionKey = collectionKey;
    m_collectionTemporary = temporary;
    if (hydrate && ids.size() > m_items.size()) {
        // 同曲目较早的占位行可能直接使用存档里另一行的元数据，首次发布须按完整存档计数。
        loadTracks(ids, {}, false, occurrenceAt(saved, savedIndex));
    } else {
        emit changed();
    }
}

QJsonArray PlaybackQueue::toJson() const {
    return m_items;
}
