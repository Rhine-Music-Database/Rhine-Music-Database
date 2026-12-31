#pragma once

#include "MusicLibrary.h"
#include "SettingsSchema.h"
#include "WebMusic.h"

// 只在社区版选择该内置来源时呈现。使用现有偏好绑定和 MusicLibrary 的写入意图。
inline void appendWebMusicSettings(QVector<SettingsSchema::SettingDescriptor> &list,
                                   const QVector<SettingsSchema::SettingChoice> &choices) {
    using namespace SettingsSchema;
    const auto add = [&](const QString &id, int order, const QString &title, const QString &label,
                         const QString &description) {
        list.append(SettingDescriptor{.id = id,
                                      .section = SectionId::Playback,
                                      .kind = SettingKind::Choice,
                                      .binding = {.kind = BindingKind::Preference,
                                                  .preferenceKey = id,
                                                  .action = id,
                                                  .actionPrefix = "setting:" + id + ":"},
                                      .storage = StorageType::OnOff,
                                      .order = order,
                                      .titleEn = title,
                                      .titleZh = label,
                                      .description = description,
                                      .showDescription = true,
                                      .defaultValue = "off",
                                      .choices = choices,
                                      .visible = [](const SettingsContext &context) {
                                          return context.music && context.music->provider == WebMusic::Id;
                                      }});
    };
    add("apple-add-playlist-songs", 145, "ADD PLAYLIST SONGS", "添加播放列表歌曲到资料库",
        "向自己的歌单添加歌曲时，同时将歌曲加入资料库。关闭后莱茵不额外请求入库。");
    add("apple-add-favorite-songs", 150, "ADD FAVORITE SONGS", "添加喜爱歌曲到资料库",
        "将歌曲设为喜爱时，同时将歌曲加入资料库。关闭后莱茵只提交喜爱操作。");
}
