#pragma once
#include <QJsonObject>

namespace AppleMusic {
// 模式由编译进相应发行版的适配器选择。公共层只声明界面可用的操作，不持有账号或播放状态。
enum class SourceMode { Mac, IOS, Local, Mock, Web };
QJsonObject sourceDescriptor(SourceMode mode, const QString &id, const QJsonObject &strings);
}
