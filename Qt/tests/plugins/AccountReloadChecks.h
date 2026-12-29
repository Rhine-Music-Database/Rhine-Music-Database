#pragma once

#include <QJsonObject>

namespace AccountReloadChecks {
bool checkAccountCacheScope(const QString &root, const QJsonObject &content);
bool checkPluginReloadArchivePreservation(const QString &root, const QJsonObject &content);
bool checkPluginReloadExpiredAccount(const QString &root, const QJsonObject &content);
bool checkPluginReloadClearsInflightArchiveLoad(const QString &root, const QJsonObject &content);
bool checkPluginReloadAccountRequests(const QString &root, const QJsonObject &content);
bool checkArchiveRemovedWhileOpen(const QString &root, const QJsonObject &content);
} // namespace AccountReloadChecks
