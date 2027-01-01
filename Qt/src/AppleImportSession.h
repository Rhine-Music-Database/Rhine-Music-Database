#pragma once
#include "../apple-music/PlaylistImport.h"

class MusicLibrary;

namespace AppleMusic {
// 只在用户使用导入时创建。账号、来源和生命周期仍由原有 MusicLibrary 管理。
class ImportSession final : public QObject {
  public:
    using Reply = PlaylistImport::Reply;
    ImportSession(MusicLibrary &library, std::function<void()> reset);
    void start(QJsonObject options, Reply update, PlaylistImport::Load load = {});
    void search(const QString &term, Reply reply);
    void cancel() {
        m_task.cancel();
    }
    bool running() const {
        return m_task.running();
    }

  private:
    MusicLibrary &m_library;
    PlaylistImport m_task;
    std::function<bool()> m_current;
    bool m_dirty = false;
    bool bind();
    void request(const QString &operation, const QJsonArray &args, Reply reply);
    void refresh();
};
}
