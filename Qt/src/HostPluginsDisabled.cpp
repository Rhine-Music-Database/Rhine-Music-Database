#include "PluginService.h"
#include "PluginControl.h"

// 商店版保留 Host 接口，不链接插件市场、下载和安装流程。
QJsonArray PluginInstallSession::pluginManagerState() const {
    return {};
}

QJsonObject PluginInstallSession::pluginDetail(QString) const {
    return {};
}

QJsonObject PluginInstallSession::pluginMarketplaceState() const {
    return {};
}

void PluginInstallSession::checkPluginUpdates() {
}

void PluginInstallSession::refreshPluginMarketplace() {
}

QString PluginInstallSession::installMarketplacePlugin(QString) {
    return QStringLiteral("此版本不支持外部插件");
}

bool PluginInstallSession::pluginUpdateAvailable(QString) const {
    return false;
}

QString PluginInstallSession::setPluginEnabled(QString, bool) {
    return QStringLiteral("此版本不支持外部插件");
}

QString PluginInstallSession::rollbackPlugin(QString) {
    return QStringLiteral("此版本不支持外部插件");
}

QString PluginInstallSession::uninstallPlugin(QString) {
    return QStringLiteral("此版本不支持外部插件");
}

QString PluginInstallSession::importPluginPackage(const QUrl &) {
    return QStringLiteral("此版本不支持外部插件");
}

void PluginInstallSession::confirmPluginInstall() {
}

void PluginInstallSession::cancelPluginInstall() {
}

void PluginInstallSession::updateMarketplaceComparisons() {
}

void PluginInstallSession::recover() {
}

// Store builds retain only the inert interfaces used by the shared Qt views.
QString PluginCatalog::pluginRoot() const { return {}; }
QJsonObject PluginCatalog::pluginControlRequest(const QString &) const { return {}; }
QJsonArray PluginCatalog::refreshPluginCatalog(bool) { return {}; }
QJsonObject PluginCatalog::pluginCatalog() const { return {}; }
QString PluginCatalog::markPluginRuntimeFailure(const QString &, const QString &) { return {}; }
QString PluginCatalog::pluginProblem(const QString &) const { return {}; }
QString PluginCatalog::pluginDirectory(const QString &) const { return {}; }
QJsonArray PluginCatalog::installedPluginManifests() const { return {}; }
QStringList PluginCatalog::disabledPlugins() const { return {}; }
bool PluginCatalog::writeDisabledPlugins(const QStringList &) { return false; }
bool PluginCatalog::pluginSupportsLogin(const QString &) const { return false; }
bool PluginCatalog::pluginEnabled(QString) const { return false; }
bool ThirdPartyPlugins::prepareRuntime() { return false; }
void ThirdPartyPlugins::startRuntime() {}
void ThirdPartyPlugins::restartOnNextRequest() {}
void ThirdPartyPlugins::stopRuntime() {}
QJsonObject ThirdPartyPlugins::environment(const QString &, const QString &) const { return {}; }
QImage ThirdPartyPlugins::qualityBadge(const QString &, const QString &) const { return {}; }
int PluginControl::synchronousBlockingDepth() { return 0; }
std::function<void()> PluginControl::onSynchronousBlockingCleared(std::function<void()>) { return [] {}; }
