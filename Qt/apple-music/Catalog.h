#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace AppleMusic {
// 每个列表独立持有，只为连续的下一页保留服务端原始总数，不缓存曲目。
class PageSequence final {
  public:
    QJsonObject advance(QJsonObject page, int offset);

  private:
    qint64 m_total = 0;
    qint64 m_next = 0;
};

// Swift 和 JS 只传递经过筛选的 SDK 字段。应用界面和缓存始终使用这里生成的记录。
class Catalog final {
  public:
    explicit Catalog(QString provider);
    QJsonObject resolveLink(const QString &link) const;
    QJsonValue present(const QString &operation, const QJsonArray &arguments, const QJsonValue &response,
                       const QString &profile = {}) const;
    static bool favoritePlaylist(const QJsonObject &item);

  private:
    QJsonObject record(QJsonObject fields, const QJsonObject &reference = {}) const;
    QJsonArray items(const QJsonArray &rows, QJsonArray *ids = nullptr, const QString &owner = {}) const;
    const QString m_provider;
    const bool m_web;
};
}
