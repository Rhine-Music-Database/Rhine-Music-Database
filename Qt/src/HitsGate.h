#pragma once

#include <QVariantList>

/// 同步阻塞（插件校验、市场刷新等）期间事件循环照常跑帧，若此时发布新的
/// 命中项，QML 会在正在派的信号处理里重建 Repeater 委托，触发 Qt fail-fast。
/// 阻塞期间只记录最新结果，结束后补发一次。
class HitsGate {
public:
    /// true 表示调用方现在应把 value() 发布给 QML。
    bool submit(const QVariantList &hits, bool blocking) {
        if (blocking) {
            if (hits == m_published) {
                // 回到已发布值：待发布项作废，否则解除阻塞会把过期值发出去。
                m_pending.clear();
                m_pendingSet = false;
                return false;
            }
            m_pending = hits;
            m_pendingSet = true;
            return false;
        }
        if (m_pendingSet) {
            m_pendingSet = false;
            if (m_pending == m_published) {
                m_pending.clear();
                return false;
            }
            m_published = std::move(m_pending);
            m_pending.clear();
            return true;
        }
        if (hits == m_published) {
            return false;
        }
        m_published = hits;
        return true;
    }

    const QVariantList &value() const { return m_published; }
    bool pending() const { return m_pendingSet; }

private:
    QVariantList m_published;
    QVariantList m_pending;
    bool m_pendingSet = false;
};
