#pragma once
#include "Catalog.h"
#include "PlaylistImport.h"
#include "PlaylistOut.h"
#include "Recording.h"
#include <QSet>
#include <atomic>
#include <memory>

namespace AppleMusic {
class ImportJob final : public QObject {
  public:
    ImportJob(QJsonObject options, PlaylistImport::Dispatch dispatch, PlaylistImport::Reply update);
    void start(PlaylistImport::Load load);
    void interrupt() {
        m_interrupted.store(true);
    }

  private:
    using Reply = PlaylistImport::Reply;
    struct Search {
        qsizetype index = 0;
        QList<Song::SearchTerm> queries;
        QSet<QString> seen;
        QJsonArray candidates;
    };
    struct Index {
        QSet<QString> ids;
        QSet<QString> codes;
        QSet<QString> recordings;
        bool insert(const QJsonObject &item, bool all = false);
    };

    const QJsonObject m_options;
    const bool m_favorites;
    const QString m_target;
    const bool m_manual;
    std::atomic_bool m_interrupted{false};
    bool m_waitedForLibrary = false;
    PlaylistImport::Dispatch m_dispatch;
    Reply m_update;
    PlaylistOut::Playlist m_list;
    QString m_name;
    QString m_playlist;
    QList<QJsonObject> m_sources;
    QList<QJsonObject> m_matches;
    qsizetype m_duplicates = 0;
    qsizetype m_finished = 0;
    qsizetype m_next = 0;
    int m_matching = 0;
    qsizetype m_matched = 0;
    QStringList m_codes;
    QHash<QString, QJsonArray> m_isrc;
    QSet<QString> m_retryISRC;
    Index m_existing;
    PageSequence m_playlists;
    QList<QJsonObject> m_tracks;
    QJsonArray m_unmatched;
    QJsonArray m_failed;
    qsizetype m_cursor = 0;
    qsizetype m_written = 0;
    qsizetype m_splitEnd = 0;
    QStringList m_library;

    void parsed(const QByteArray &data, int status, int retryAfter);
    void request(QString operation, QJsonArray args, Reply reply);
    void command(QString action, QJsonObject payload, Reply reply, int attempt = 0);
    void preload(qsizetype offset);
    void match();
    void lookup(qsizetype index, const QJsonArray &rows);
    void search(const std::shared_ptr<Search> &state);
    void accept(qsizetype index, QJsonObject candidate, const QString &reason = {});
    void collect();
    void favorites(qsizetype offset, int attempt = 0);
    void scan(int offset);
    void filter();
    void prepareWrite();
    void write();
    void append(qsizetype end, bool fallback);
    void record(qsizetype end, const QString &error);
    void addLibrary(qsizetype offset, bool incomplete = false);
    void progress(const QString &stage, qsizetype completed, qsizetype total, const QString &title);
    void fail(const QString &message);
    void finish(bool libraryIncomplete = false);
};
}
