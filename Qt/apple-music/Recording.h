#pragma once
#include <QJsonArray>
#include <QJsonObject>

namespace AppleMusic::Song {
QString number(const QJsonValue &value);
QJsonObject bestLyrics(const QJsonObject &track, const QJsonArray &choices);
QString displayArtist(const QJsonObject &track);
QStringList queries(const QJsonObject &track);

struct SearchTerm {
    QString term;
    bool includesArtist;
};

struct Match {
    QString id;
    int tier = 0;
    bool album = false;
    double difference = 0;
    bool remasterMismatch = false;
    bool transliterated = false;
    QString inferredTitle;
    QString reason;

    bool precedes(const Match &other) const;
    double score() const;
    bool highConfidence() const;
};

// 导入和资料匹配共用录音判定，只有目录导入依据可播放性、ISRC 与检索方式进一步筛选。
QList<SearchTerm> catalogQueries(const QJsonObject &track);
QString fingerprint(const QJsonObject &track);
Match selectRecording(const QJsonObject &track, const QJsonArray &candidates);
QString exactRecording(const QJsonObject &track, const QJsonArray &candidates);

// 同一录音最多用四个查询。低置信度的跨文字艺名匹配不能阻止后续的精确匹配。
class RecordingMatches {
  public:
    void append(const QJsonObject &track, const QJsonArray &songs, const QStringList &excluded = {});
    bool confident(bool acceptTransliteration = false) const;
    QStringList ids() const;

  private:
    QList<Match> m_hits;
    bool m_ambiguous = false;
    QString m_inferred;
};
}
