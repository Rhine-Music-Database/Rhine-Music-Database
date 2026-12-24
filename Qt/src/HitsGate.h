#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <utility>

/** 滚动只改变命中区域时，保留已有的 QML 委托、输入对象和辅助功能节点。 */
class HitListModel final : public QAbstractListModel {
  public:
    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : int(m_rows.size());
    }
    QHash<int, QByteArray> roleNames() const override {
        return {{Qt::UserRole, "modelData"}};
    }
    QVariant data(const QModelIndex &index, int role) const override {
        return index.isValid() && role == Qt::UserRole ? m_rows.value(index.row()) : QVariant{};
    }
    void publish(const QVariantList &rows) {
        const int previous = rowCount();
        const int next = int(rows.size());
        if (next < previous) {
            beginRemoveRows({}, next, previous - 1);
            m_rows.resize(next);
            endRemoveRows();
        }
        const int common = qMin(previous, next);
        for (int row = 0; row < common;) {
            if (m_rows.at(row) == rows.at(row)) {
                ++row;
                continue;
            }
            const int first = row;
            do {
                m_rows[row] = rows.at(row);
                ++row;
            } while (row < common && m_rows.at(row) != rows.at(row));
            emit dataChanged(index(first), index(row - 1), {Qt::UserRole});
        }
        if (next > previous) {
            beginInsertRows({}, previous, next - 1);
            for (int row = previous; row < next; ++row) {
                m_rows.append(rows.at(row));
            }
            endInsertRows();
        }
    }

  private:
    QVariantList m_rows;
};

/// 同步阻塞（插件校验、市场刷新等）期间嵌套事件循环照常跑帧；若此时发布新的
/// 命中项，QML 会在正在派发的信号处理里重建 Repeater 委托，触发 Qt fail-fast。
/// 阻塞期间只记录最新命中，解除阻塞后再按最新值发布。
class HitsGate {
  public:
    /// true 表示调用方现在应把 value() 发布给 QML。
    bool submit(const QVariantList &hits, bool blocking) {
        if (blocking) {
            if (hits == m_published) {
                // 回到已发布值：待发布项作废，否则解除阻塞时会把过期值发出去。
                m_pending.clear();
                m_pendingSet = false;
                return false;
            }
            m_pending = hits;
            m_pendingSet = true;
            return false;
        }
        m_pending.clear();
        m_pendingSet = false;
        if (hits == m_published) {
            return false;
        }
        m_published = hits;
        return true;
    }

    /// 阻塞结束但暂未跑下一帧时，补发阻塞期间最后记录的待发布命中。
    bool flush() {
        if (!m_pendingSet) {
            return false;
        }
        m_pendingSet = false;
        if (m_pending == m_published) {
            m_pending.clear();
            return false;
        }
        m_published = std::move(m_pending);
        m_pending.clear();
        return true;
    }

    const QVariantList &value() const {
        return m_published;
    }
    bool pending() const {
        return m_pendingSet;
    }

  private:
    QVariantList m_published;
    QVariantList m_pending;
    bool m_pendingSet = false;
};
