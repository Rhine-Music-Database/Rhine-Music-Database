#include "NativeHud.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include "AppBrand.h"
#include "ProviderRegistry.h"
#include <QBuffer>
#include <QImage>
#ifdef RHINE_MUSICKIT
#include <QTimer>
#endif
#if RHINE_SENTRY
#include "SentryTelemetry.h"
#endif

bool NativeHud::onboardingVisible() const {
    return !m_onboardingPage.isEmpty() && frame["mode"] != "boot" && modal.isEmpty();
}

QJsonObject NativeHud::onboardingState() const {
    QJsonObject guide{{"page", m_onboardingPage},
                      {"visible", onboardingVisible()},
                      {"brand", RHINE_PRODUCT_NAME},
                      {"desktop", PlatformFeatures::desktopHudAvailable()},
                      {"community", PlatformFeatures::ExternalPlugins},
                      {"glass", SettingsSchema::isGlassCaseAppearance(m_host->preference("case-appearance"))},
                      {"theme", themeMode}};
#ifdef Q_OS_IOS
    const auto safe = PlatformFeatures::safeAreaInsets();
    guide["safeTop"] = safe.top();
    guide["safeBottom"] = safe.bottom();
    guide["safeLeft"] = safe.left();
    guide["safeRight"] = safe.right();
#endif
    if (m_onboardingPage == "platform") {
#ifdef RHINE_MUSICKIT
        guide["appleMusic"] = true;
        int permission = 0;
#ifndef USE_MUSICKIT_MOCK
        permission = PlatformFeatures::musicAuthorization();
#endif
        // 系统已授权时仍需完成账号确认和本地连接状态写入。
        guide["authorization"] = m_host->authenticated() ? 3 : (permission == 3 ? 0 : permission);
        guide["busy"] = m_music->accountLoading;
#ifndef USE_MUSICKIT_LOCAL
        guide["subscription"] = m_music->vipLevel;
        if (guide["authorization"] == 3) {
            guide["busy"] = m_music->accountLoading || m_music->vipLevel == "checking";
#ifndef USE_MUSICKIT_MOCK
            guide["canSubscribe"] = m_music->canOfferAppleSubscription();
#endif
        }
#endif
        if (m_music->loginPhase == "failed" || m_music->accountLoading) {
            guide["status"] = m_music->loginStatus;
        }
#elif defined(RHINE_APP_STORE) && defined(Q_OS_IOS)
        guide["appleMusic"] = true;
        guide["authorization"] = PlatformFeatures::musicAuthorization();
#elif defined(RHINE_APP_STORE)
        guide["appleMusic"] = false;
#else
        const auto market = m_host->pluginMarketplaceState();
        QJsonArray platforms;
        auto appendBuiltin = [&](const QString &id, const QString &name) {
            platforms.append(QJsonObject{{"id", id},
                                         {"name", name},
                                         {"builtin", true},
                                         {"official", true},
                                         {"installed", true},
                                         {"login", false},
                                         {"connected", m_music->provider == id}});
        };
        // 内置曲库放在列表最前，选中即可直接进入下一步。
        appendBuiltin(QStringLiteral("siren"), QStringLiteral("塞壬唱片"));
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        const bool webSource = m_music->isAppleMusic();
        platforms.append(QJsonObject{{"id", WebMusic::Id},
                                     {"name", "Apple Music"},
                                     {"builtin", true},
                                     {"login", true},
                                     {"busy", webSource && (m_music->accountLoading || m_music->restoringAccount)},
                                     {"connected", webSource && !m_music->uid.isEmpty() && !m_music->accountExpired}});
#endif
        if (PlatformFeatures::LocalMusic) {
            appendBuiltin(QStringLiteral("local"), QStringLiteral("本地音乐"));
        }
        for (const auto &entry : market["plugins"].toArray()) {
            const auto plugin = entry.toObject();
            const auto id = plugin["id"].toString();
            // 引导页仅展示官方插件，第三方插件统一在完整插件市场管理。
            if (id == "siren" || id == "local" || !plugin["official"].toBool()) {
                continue;
            }
            platforms.append(QJsonObject{{"id", id},
                                         {"name", plugin["name"]},
                                         {"official", plugin["official"]},
                                         {"installed", !plugin["installedVersion"].toString().isEmpty()},
                                         {"login", plugin["canLogin"]},
                                         {"connected", m_music->provider == id && !m_music->uid.isEmpty() &&
                                                           !m_music->accountExpired}});
        }
        guide["platforms"] = platforms;
        guide["busy"] = !m_onboardingInstall.isEmpty() || market["loading"].toBool();
        guide["installing"] = !m_onboardingInstall.isEmpty();
        guide["progress"] = market["installProgress"];
        guide["status"] = m_onboardingError.isEmpty() ? market["status"].toString() : m_onboardingError;
        if (m_onboardingLogin) {
            // 直接导出结构化登录状态，避免抓取命令式 loginPanel 布局项。
            guide["login"] = onboardingLoginState();
        }
#endif
    } else if (m_onboardingPage == "preset") {
        guide["preset"] = SettingsSchema::read(*SettingsSchema::find("playback-preset"), settingsContext()).canonical;
    } else if (m_onboardingPage == "privacy") {
#if RHINE_SENTRY
        guide["consentAction"] = QLatin1String(RhineSentry::ConsentKey);
        guide["configured"] = !m_host->offline && RhineSentry::configured();
        guide["enabled"] = !m_host->offline && RhineSentry::enabled();
        guide["active"] = RhineSentry::active();
#endif
    }
#ifdef RHINE_MUSICKIT
    if (m_onboardingFinishing) {
        guide["finishing"] = true;
        const auto stage = m_music->pluginArchivePreloadStage();
        guide["finishStatus"] = stage == MusicLibrary::PluginArchivePreload::Catalog
                                    ? QStringLiteral("正在读取歌单目录…")
                                    : QStringLiteral("正在预载资料库曲目…");
    }
#endif
    return guide;
}

/** 直接从音乐库与插件注册表构造引导页内嵌登录的结构化状态，二维码按键缓存。 */
QJsonObject NativeHud::onboardingLoginState() const {
    const auto &music = *m_music;
    const auto &registry = ProviderRegistry::instance();
    QJsonArray variants;
    for (const auto &value : registry.variants(music.provider)) {
        const auto entry = value.toObject();
        const auto id = entry["id"].toString();
        if (id.isEmpty()) {
            continue;
        }
        variants.append(QJsonObject{
            {"id", id},
            {"label", entry["label"].toString(registry.nameForVariant(music.provider, id))},
            {"selected", music.providerVariant == id}});
    }
    QJsonArray methods;
    for (const auto &value : registry.loginMethods(music.provider)) {
        const auto entry = value.toObject();
        const auto id = entry["id"].toString();
        if (id.isEmpty()) {
            continue;
        }
        methods.append(QJsonObject{
            {"id", id},
            {"label", entry["label"].toString(id)},
            {"selected", music.loginMethod == id}});
    }
    const auto methodDescriptor = registry.loginMethod(music.provider, music.loginMethod);
    const auto type = methodDescriptor["type"].toString();
    const bool isQr =
        type == "qr" || (type.isEmpty() && (music.loginMethod == "qr" || music.loginMethod == "wechat"));
    QJsonObject login{{"provider", music.provider},
                      {"name", music.providerName()},
                      {"hint", registry.text(music.provider, "loginHint")},
                      {"deviceNotice", registry.text(music.provider, "deviceNotice")},
                      {"variants", variants},
                      {"methods", methods},
                      {"qr", isQr},
                      {"status", music.loginStatus}};
    if (isQr) {
        if (music.qr != m_onboardingImageKey) {
            m_onboardingImageKey = music.qr;
            if (music.qr.isEmpty()) {
                m_onboardingImageUrl.clear();
            } else {
                const auto image = m_host->image(music.qr);
                QByteArray bytes;
                QBuffer buffer(&bytes);
                image.save(&buffer, "PNG");
                m_onboardingImageUrl =
                    image.isNull() ? QString()
                                   : "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
            }
        }
        login["image"] = m_onboardingImageUrl;
        login["canRegenerate"] = music.canRegenerateLogin();
        login["retrySeconds"] = music.loginRetrySeconds();
    }
    return login;
}

/** 结束引导页内嵌登录。cancel 为真时同时取消尚未完成的二维码或短信登录。 */
void NativeHud::endOnboardingLogin(bool cancel) {
    if (!m_onboardingLogin) {
        return;
    }
    m_onboardingLogin = false;
    m_onboardingImageKey.clear();
    m_onboardingImageUrl.clear();
    if (cancel) {
        m_music->cancelLogin();
    }
}

bool NativeHud::deferForOnboarding(std::function<void()> work) {
    if (m_onboardingPage.isEmpty()) {
        return false;
    }
    endOnboardingLogin(false);
    m_onboardingDeferred = std::move(work);
    m_host->invalidate();
    return true;
}

void NativeHud::completeOnboarding() {
    endOnboardingLogin(true);
#ifdef RHINE_MUSICKIT
    m_onboardingPreloadActive = false;
    m_onboardingFinishing = false;
    if (m_onboardingPreloadTimer) {
        m_onboardingPreloadTimer->stop();
    }
    m_music->finishPluginArchivePreload();
#endif
    m_host->setPreference("onboarding", "done");
    m_onboardingPage.clear();
    // 引导期间完成登录时，此时才初始化资料库。
    if (auto work = std::exchange(m_onboardingDeferred, {})) {
        work();
    }
    m_host->invalidate();
}

#ifdef RHINE_MUSICKIT
void NativeHud::beginOnboardingPreload() {
    if (m_onboardingPreloadActive || !m_host->authenticated() || m_music->uid.isEmpty() ||
        m_music->vipLevel == "none") {
        return;
    }
    m_onboardingPreloadActive = true;
    if (!m_onboardingPreloadTimer) {
        m_onboardingPreloadTimer = new QTimer(this);
        m_onboardingPreloadTimer->setSingleShot(true);
        connect(m_onboardingPreloadTimer, &QTimer::timeout, this, [this] {
            if (!m_onboardingPreloadActive) {
                return;
            }
            m_onboardingPreloadActive = false;
            m_music->finishPluginArchivePreload();
            if (m_onboardingFinishing) {
                completeOnboarding();
            }
        });
    }
    // 最多等待 12 秒，避免网络异常时将用户永久阻塞在引导完成页。
    m_onboardingPreloadTimer->start(12000);
    m_music->preloadPluginArchive();
    updateOnboardingPreload();
}

void NativeHud::updateOnboardingPreload() {
    if (!m_onboardingPreloadActive) {
        return;
    }
    const auto stage = m_music->pluginArchivePreloadStage();
    if (stage == MusicLibrary::PluginArchivePreload::Ready ||
        stage == MusicLibrary::PluginArchivePreload::Deferred) {
        m_onboardingPreloadActive = false;
        if (m_onboardingPreloadTimer) {
            m_onboardingPreloadTimer->stop();
        }
        m_music->finishPluginArchivePreload();
        if (m_onboardingFinishing) {
            completeOnboarding();
        }
        return;
    }
    if (m_onboardingFinishing) {
        m_host->invalidate();
    }
}
#endif

void NativeHud::onboardingAction(const QString &command) {
    if (!m_onboardingInstall.isEmpty()) {
        return;
    }
    if (command == "open") {
        if (modal == "settings") {
            closeModal();
        }
        endOnboardingLogin(true);
#ifdef RHINE_MUSICKIT
        m_onboardingPreloadActive = false;
        m_onboardingFinishing = false;
        if (m_onboardingPreloadTimer) {
            m_onboardingPreloadTimer->stop();
        }
#endif
        m_onboardingDeferred = {};
        m_onboardingPage = "welcome";
        return;
    }
    if (m_onboardingPage.isEmpty()) {
        return;
    }
    if (command == "login-cancel") {
        endOnboardingLogin(true);
        return;
    }
    if (command == "finish") {
#ifdef RHINE_MUSICKIT
        if (m_onboardingPreloadActive) {
            updateOnboardingPreload();
        }
        if (m_onboardingPreloadActive) {
            m_onboardingFinishing = true;
            m_host->invalidate();
            return;
        }
#endif
        completeOnboarding();
        return;
    }
    if (QStringList{"welcome", "platform", "appearance", "preset", "privacy"}.contains(command)) {
        endOnboardingLogin(true);
#ifdef RHINE_MUSICKIT
        if (m_onboardingFinishing) {
            return;
        }
#ifndef USE_MUSICKIT_LOCAL
        if (m_onboardingPage == "platform" && command == "appearance" &&
            (m_music->accountLoading || (m_host->authenticated() && m_music->vipLevel == "checking"))) {
            return;
        }
        if (command == "platform" && m_host->authenticated()) {
            m_music->refreshAccountFeatures();
        }
#endif
        if (m_onboardingPage == "platform" && command == "appearance") {
            beginOnboardingPreload();
        }
#endif
        m_onboardingPage = command;
        m_onboardingError.clear();
        if (command == "platform" && PlatformFeatures::ExternalPlugins &&
            m_host->pluginMarketplaceState()["plugins"].toArray().isEmpty()) {
            m_host->refreshPluginMarketplace();
        }
        return;
    }
    if (m_onboardingPage != "platform") {
        return;
    }
#ifdef RHINE_MUSICKIT
    if (command == "check-subscription" && m_host->authenticated() && m_music->vipLevel != "checking") {
        m_music->refreshAccountFeatures();
    } else if (command == "subscribe" && m_host->authenticated() && m_music->canOfferAppleSubscription()) {
        m_host->mediaControl("offer");
    } else if (command == "authorize" && !m_music->accountLoading && !m_host->authenticated()) {
#ifndef USE_MUSICKIT_MOCK
        if (PlatformFeatures::musicAuthorization() == 2) {
            m_host->mediaControl("settings");
            return;
        }
#endif
        m_music->startLogin();
    }
#elif defined(RHINE_APP_STORE) && defined(Q_OS_IOS)
    if (command == "authorize") {
        PlatformFeatures::requestMusicAuthorization(m_host);
    }
#elif !defined(RHINE_APP_STORE)
    m_onboardingError.clear();
    if (command == "refresh") {
        m_host->refreshPluginMarketplace();
    } else if (command.startsWith("select:")) {
        const auto id = command.mid(7);
        for (const auto &entry : onboardingState()["platforms"].toArray()) {
            const auto platform = entry.toObject();
            if (platform["id"] != id || platform["connected"].toBool()) {
                continue;
            }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
            if (id == WebMusic::Id) {
                if (!platform["busy"].toBool() && m_onboardingInstall.isEmpty()) {
                    action("music:login:" + id);
                }
                return;
            }
#endif
            if (platform["builtin"].toBool()) {
                action("provider:" + id);
                return;
            }
            if (platform["login"].toBool()) {
                if (m_host->hasCredential(id) && !(m_music->provider == id && m_music->accountExpired)) {
                    action("provider:" + id);
                } else {
                    action("music:login:" + id);
                }
            } else if (platform["installed"].toBool()) {
                m_onboardingError = QStringLiteral("此插件未启用或不支持登录，请在插件管理中查看。");
            } else if (!m_host->pluginInstallPending()) {
                m_onboardingInstall = id;
                m_onboardingError = m_host->installMarketplacePlugin(id);
                if (!m_onboardingError.isEmpty()) {
                    m_onboardingInstall.clear();
                }
            }
            return;
        }
    }
#endif
}
