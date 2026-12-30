#include "../support/QtTestDiscovery.h"
#include "HttpRetryAfter.h"
#include "PlaybackSourcePolicy.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrl>
#include <limits>

namespace {

// 轻量离线的 QNetworkReply 桩，仅用于注入 Retry-After 响应头。
class FakeNetworkReply : public QNetworkReply {
  public:
    explicit FakeNetworkReply(const QByteArray &retryAfter = {}) {
        if (!retryAfter.isNull()) {
            setRawHeader("Retry-After", retryAfter);
        }
    }
    void abort() override {}
    qint64 readData(char *, qint64) override {
        return -1;
    }
};

} // namespace

class SourcePolicyTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(parse_retry_after, "解析 HTTP 429 Retry-After 秒数、GMT 日期与越界值") {
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply()), 0);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("")), 0);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("   ")), 0);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("30")), 30000);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply(" 12 ")), 12000);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("-10")), 0);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("0")), 0);

        // 超大秒数必须安全裁剪到 int 毫秒上限，不能溢出为负数。
        const int huge = httpRetryAfterMs(FakeNetworkReply("999999999999"));
        QVERIFY(huge > 0);
        QCOMPARE(huge, int((qint64(std::numeric_limits<int>::max()) / 1000) * 1000));

        // 未来 GMT 日期应返回正等待毫秒；过去日期与非法字符串返回 0。
        const auto future = QDateTime::currentDateTimeUtc().addSecs(120);
        const auto futureHeader =
            QLocale::c().toString(future, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'")).toLatin1();
        const int futureMs = httpRetryAfterMs(FakeNetworkReply(futureHeader));
        QVERIFY2(futureMs > 60000 && futureMs <= 125000, qPrintable(QString::number(futureMs)));

        const auto past = QDateTime::currentDateTimeUtc().addSecs(-120);
        const auto pastHeader =
            QLocale::c().toString(past, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss 'GMT'")).toLatin1();
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply(pastHeader)), 0);
        QCOMPARE(httpRetryAfterMs(FakeNetworkReply("not-a-date-or-number")), 0);
    }

    RHINE_TEST(enforce_media_endpoints, "校验媒体域名白名单、旧版域名隔离、协议限制与试听判定") {
        const QJsonObject media{
            {"hosts", QJsonArray{"cdn.example.com", "*.media.example.org"}},
            {"alternativeHosts", QJsonArray{"alt.example.net"}},
            {"allowHttp", false},
        };

        // 主域名与通配符域名 HTTPS 允许；HTTP 默认拒绝；非白名单域名拒绝。
        QVERIFY(PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("https://cdn.example.com/a.mp3"), media));
        QVERIFY(PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("https://a.media.example.org/b.flac"), media));
        QVERIFY(!PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("http://cdn.example.com/a.mp3"), media));
        QVERIFY(!PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("https://evil.example.com/a.mp3"), media));
        QVERIFY(!PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("file:///etc/passwd"), media));

        // 旧清单中的额外域名不再获得播放权限。
        QVERIFY(!PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("https://alt.example.net/x.mp3"), media));

        // 显式允许 http-or-https 时放行 HTTP，但仍拒绝其他协议。
        auto httpMedia = media;
        httpMedia["schemePolicy"] = QStringLiteral("http-or-https");
        QVERIFY(PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("http://cdn.example.com/a.mp3"), httpMedia));
        QVERIFY(!PlaybackSourcePolicy::allowsMediaEndpoint(QUrl("ftp://cdn.example.com/a.mp3"), httpMedia));

        // 试听判定覆盖各类 JSON 字段形态。
        QVERIFY(!PlaybackSourcePolicy::isTrialPlayback(QJsonObject{}));
        QVERIFY(!PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"freeTrialInfo", "null"}}));
        QVERIFY(!PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"freeTrialInfo", 0}}));
        QVERIFY(PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"trial", true}}));
        QVERIFY(PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"preview", true}}));
        QVERIFY(PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"freeTrialInfo", QJsonObject{{"start", 0}}}}));
        QVERIFY(PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"freeTrialInfo", "30s"}}));
        QVERIFY(PlaybackSourcePolicy::isTrialPlayback(QJsonObject{{"freeTrialInfo", 1}}));

        // 排练室分析权限判定：缺省字段不拦截，显式 false 拦截。
        QVERIFY(!PlaybackSourcePolicy::analysisBlocked(QJsonObject{}));
        QVERIFY(!PlaybackSourcePolicy::analysisBlocked(QJsonObject{{"rehearsalAnalysis", true}}));
        QVERIFY(PlaybackSourcePolicy::analysisBlocked(QJsonObject{{"rehearsalAnalysis", false}}));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(SourcePolicyTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    SourcePolicyTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "SourcePolicyChecks.moc"
