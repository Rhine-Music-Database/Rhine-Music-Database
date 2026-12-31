#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace WebSongFormats {
QString number(const QJsonValue &value);
QJsonObject ttml(const QByteArray &bytes, const QString &catalogId);
QJsonObject lrc(const QString &synced, const QString &source, const QString &plain = {},
                const QString &translated = {});
QJsonObject bestLyrics(const QJsonObject &track, const QJsonArray &choices);
QStringList queries(const QJsonObject &track);
// 同一录音最多用四个查询。低置信度的跨文字艺名匹配不能阻止后续的精确匹配。
class RecordingMatches {
  public:
    void append(const QJsonObject &track, const QJsonArray &songs, const QStringList &excluded = {});
    bool confident() const;
    QStringList ids() const;

  private:
    struct Hit {
        QString id;
        int tier;
        bool album;
        double difference;
    };
    QList<Hit> m_hits;
    bool m_ambiguous = false;
    QString m_inferred;
};
QString wiki(const QJsonArray &blocks);
QJsonObject comments(const QJsonObject &page, bool replies, const QString &previous);
}
