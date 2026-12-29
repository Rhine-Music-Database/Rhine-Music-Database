#include "Host.h"
#include "MusicApi.h"
#include "SentryPlaybackFailure.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

namespace {
Host::JsonReply pendingReply;

MusicReply responseFromHost(const QJsonObject &response, const QString &error = {}) {
    MusicApi api(reinterpret_cast<Host *>(quintptr(1)));
    api.provider = QStringLiteral("playback-diagnostics");
    MusicReply result;
    bool received = false;
    api.call(QStringLiteral("playback"), {},
             [&](MusicReply reply) {
                 result = std::move(reply);
                 received = true;
             });
    if (received || !pendingReply) {
        return {};
    }
    pendingReply(response, error);
    pendingReply = {};
    return result;
}
}

// MusicApi only needs these two host calls to link; this regression never performs I/O.
void Host::requestJson(QString, QJsonObject, JsonReply callback) {
    pendingReply = std::move(callback);
}

void Host::acceptCookies(QString, int, QString, QString) {
}

namespace {
bool check(bool result, const char *message) {
    if (!result) {
        std::fprintf(stderr, "%s\n", message);
    }
    return result;
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    const QJsonObject workerBody{
        {"failureReason", "unknown"},
        {"failureLayer", "bridge"},
        {"errorKey", "network.interrupted"},
        {"retryable", true},
        {"retryAfterMs", 1200},
        {"upstreamHttpStatus", 429},
        {"code", 503},
        {"message", "https://user:secret@private.invalid/?token=raw-secret-diagnostics"},
        {"rawMessage", "raw-secret-diagnostics"},
        {"headers", QJsonObject{{"Authorization", "Bearer raw-secret-diagnostics"}}},
        {"lastFailure", QJsonObject{{"failureReason", "network.timeout"},
                                    {"failureLayer", "host"},
                                    {"message", "nested-secret-diagnostics"}}},
    };
    const auto safe = MusicApi::safeFailure(workerBody);
    const auto encoded = QJsonDocument(safe).toJson(QJsonDocument::Compact);
    bool ok = check(safe["failureReason"].toString() == "unknown" &&
                        safe["failureLayer"].toString() == "bridge" &&
                        safe["errorKey"].toString() == "network.interrupted" &&
                        safe["retryable"].toBool() && safe["retryAfterMs"].toInt() == 1200 &&
                        safe["upstreamHttpStatus"].toInt() == 429,
                    "MusicApi keeps the explicit unknown, layer, legacy recovery key and retry metadata");
    const auto nested = safe["lastFailure"].toObject();
    ok &= check(nested["failureReason"].toString() == "network.timeout" &&
                    nested["failureLayer"].toString() == "host",
                "MusicApi preserves bounded layer diagnostics from the previous attempt");
    ok &= check(!encoded.contains("secret") && !encoded.contains("private.invalid") &&
                    !safe.contains("message") && !safe.contains("rawMessage") && !safe.contains("headers"),
                "MusicApi drops exception messages, addresses and credentials from diagnostic context");

    const auto forged = MusicApi::safeFailure(QJsonObject{
        {"failureReason", "https://private.invalid/?token=forged-secret"},
        {"failureLayer", "host/forged-secret"},
        {"retryable", "true"},
    });
    ok &= check(!forged.contains("failureReason") && !forged.contains("failureLayer") &&
                    !forged.contains("retryable") &&
                    !QJsonDocument(forged).toJson(QJsonDocument::Compact).contains("forged"),
                "MusicApi rejects malformed diagnostic identifiers instead of forwarding them");

    const auto legacy = MusicApi::safeFailure(QJsonObject{{"errorKey", "rate.limited"}});
    ok &= check(legacy["errorKey"].toString() == "rate.limited" && !legacy.contains("failureLayer"),
                "Existing error-key-only diagnostics remain compatible without a fabricated layer");

    ok &= check(RhineSentry::providerFailureCode(QJsonObject{
                    {"failureReason", "network.timeout"},
                    {"errorKey", "network.interrupted"},
                    {"upstreamErrorKey", "network.connection-reset"}}) == "network.timeout",
                "Provider telemetry keeps a precise failure reason ahead of generic error keys");
    ok &= check(RhineSentry::providerFailureCode(QJsonObject{{"failureReason", "provider_request_failed"},
                                                            {"errorKey", "network.dns-failure"}}) ==
                    "network.dns-failure",
                "Provider telemetry falls back to a known error key instead of an old placeholder");
    ok &= check(RhineSentry::providerFailureCode(QJsonObject{{"failureReason", "bridge.error"},
                                                            {"upstreamErrorKey", "rate.limited"}}) ==
                    "rate.limited",
                "Provider telemetry skips reserved placeholders without inventing a failure category");

    RhineSentry::PlaybackFailure classified;
    classified.stage = RhineSentry::PlaybackFailureStage::ProviderRequest;
    classified.code = RhineSentry::providerFailureCode(safe);
    classified.recoverable = safe["retryable"].toBool();
    classified.details = safe;
    const auto context = RhineSentry::playbackFailureContext(classified);
    ok &= check(classified.code == "provider_unknown" && classified.recoverable &&
                    !QJsonDocument(context).toJson(QJsonDocument::Compact).contains("secret") &&
                    context["failureReason"].toString() == "unknown" &&
                    context["failureLayer"].toString() == "bridge" &&
                    context["code"].toString() == "provider_unknown" &&
                    context["recoverable"].toBool(),
                "Provider telemetry replaces a legacy placeholder with the explicit unknown category");
    ok &= check(RhineSentry::providerFailureCode(QJsonObject{{"failureReason", "not a reason"},
                                                            {"errorKey", "bridge.error"},
                                                            {"upstreamErrorKey", "Bearer private-token!"}}) ==
                    "provider_unknown",
                "Provider telemetry never promotes malformed identifiers or an old placeholder");

    const auto transport = responseFromHost({}, QStringLiteral("音乐请求超时"));
    ok &= check(!transport.ok() && transport.failure.value("failureLayer").toString() == "bridge" &&
                    transport.failure.value("failureReason").toString() == "unknown",
                "An untagged host error keeps an explicit unknown at the bridge boundary");
    const auto hostTimeout = responseFromHost(
        QJsonObject{{"failureLayer", "bridge"}, {"failureReason", "bridge.timeout"}},
        QStringLiteral("音乐请求超时"));
    ok &= check(!hostTimeout.ok() && hostTimeout.failure.value("failureLayer").toString() == "bridge" &&
                    hostTimeout.failure.value("failureReason").toString() == "bridge.timeout",
                "A structured host timeout reaches the player without being flattened to unknown");
    const auto knownReason = responseFromHost(
        QJsonObject{{"failureReason", "network.timeout"}}, QStringLiteral("请求失败"));
    ok &= check(!knownReason.ok() && knownReason.failure.value("failureLayer").toString() == "bridge" &&
                    knownReason.failure.value("failureReason").toString() == "network.timeout",
                "Filling a missing boundary layer does not overwrite a known failure reason");
    const auto noReason = responseFromHost(
        QJsonObject{{"body", QJsonObject{{"code", 503}, {"message", "raw-secret-diagnostics"}}}});
    ok &= check(!noReason.ok() && noReason.failure.value("failureLayer").toString() == "upstream" &&
                    noReason.failure.value("failureReason").toString() == "unknown" &&
                    !QJsonDocument(noReason.failure).toJson(QJsonDocument::Compact).contains("secret"),
                "An upstream failure without a usable reason still reports explicit unknown and its layer");
    const auto malformedReason = responseFromHost(QJsonObject{
        {"body", QJsonObject{{"code", 429}, {"message", "raw-secret-diagnostics"},
                             {"failureLayer", "upstream"}, {"failureReason", "invalid reason!"}}}});
    ok &= check(!malformedReason.ok() &&
                    malformedReason.failure.value("failureLayer").toString() == "upstream" &&
                    malformedReason.failure.value("failureReason").toString() == "unknown" &&
                    !QJsonDocument(malformedReason.failure).toJson(QJsonDocument::Compact).contains("secret"),
                "A malformed upstream reason is replaced with explicit unknown without echoing raw text");

    if (ok) {
        std::printf("Failure diagnostic allowlist regression: PASS\n");
    }
    return ok ? 0 : 1;
}
