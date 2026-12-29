#include "support/QtTestDiscovery.h"
#include "SleepTimerController.h"

#include <QCoreApplication>
#include <QSignalSpy>
#include <limits>

class SleepTimerTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(pause_at_deadline, "倒计时归零立即暂停且仅触发一次") {
        int pauses = 0;
        bool playerPauseAfterTrack = false;

        SleepTimerController timer;
        timer.setCallbacks([&] { ++pauses; }, [&](bool enabled) { playerPauseAfterTrack = enabled; });

        timer.setFinishCurrentTrack(false);
        timer.observePlayback(true, true, 1, 0, 90 * 1000);
        timer.startMinutes(15);
        QVERIFY(timer.active());
        QCOMPARE(timer.mode(), SleepTimerController::Mode::Countdown);
        QVERIFY(!playerPauseAfterTrack);
        QCOMPARE(timer.badgeText(), QStringLiteral("15:00"));

        timer.advanceMs(65 * 1000);
        QCOMPARE(timer.badgeText(), QStringLiteral("13:55"));

        // 归零触发一次暂停；再次推进不会重复触发暂停。
        timer.advanceMs(14 * 60 * 1000);
        QVERIFY(!timer.active());
        QCOMPARE(pauses, 1);
        QVERIFY(!playerPauseAfterTrack);
        QVERIFY(!timer.statusMessage().isEmpty());

        timer.advanceMs(60 * 1000);
        QCOMPARE(pauses, 1);
    }

    RHINE_TEST(wait_for_track_end, "播完当前歌曲再停止与防自动过渡抢跑边界") {
        int pauses = 0;
        bool playerPauseAfterTrack = false;

        SleepTimerController timer;
        timer.setCallbacks([&] { ++pauses; }, [&](bool enabled) { playerPauseAfterTrack = enabled; });

        timer.setFinishCurrentTrack(true);
        // 剩余歌曲时间恰好等于定时剩余时间（10s == 10s）：不提前抑制自动过渡。
        timer.observePlayback(true, true, 1, 0, 10 * 1000);
        timer.startMinutes(1);
        QVERIFY(!playerPauseAfterTrack);
        timer.advanceMs(50 * 1000);
        QVERIFY(!playerPauseAfterTrack);

        // 剩余歌曲时间比定时剩余时间多 1ms（10001ms > 10000ms）：应立即抑制自动过渡。
        timer.observePlayback(true, true, 1, 0, 10 * 1000 + 1);
        QVERIFY(playerPauseAfterTrack);

        // 剩余歌曲时间比定时剩余时间少 1ms（9999ms < 10000ms）：不抑制自动过渡。
        timer.observePlayback(true, true, 1, 0, 10 * 1000 - 1);
        QVERIFY(!playerPauseAfterTrack);

        // 恢复长曲目并推进到归零：进入 AfterTrack 等待曲终。
        timer.observePlayback(true, true, 3, 0, 120 * 1000);
        QVERIFY(playerPauseAfterTrack);
        timer.advanceMs(10 * 1000);
        QVERIFY(timer.active());
        QVERIFY(timer.waitingForTrackEnd());
        QVERIFY(timer.badgeText().isEmpty());
        QCOMPARE(pauses, 0);
        QVERIFY(playerPauseAfterTrack);

        // 播放服务侧完成曲终暂停并递增 sleepStopSerial 后归位，不重复暂停。
        timer.observePlayback(true, false, 4, 1, 0);
        QVERIFY(!timer.active());
        QVERIFY(!timer.waitingForTrackEnd());
        QCOMPARE(pauses, 0);
        QVERIFY(!playerPauseAfterTrack);

        // 兜底路径：仅 endSerial 递增时由控制器主动暂停。
        timer.observePlayback(true, true, 5, 1, 60 * 1000);
        timer.startMinutes(1);
        timer.advanceMs(60 * 1000);
        QVERIFY(timer.waitingForTrackEnd());
        QVERIFY(playerPauseAfterTrack);
        timer.observePlayback(true, true, 6, 1, 0);
        QVERIFY(!timer.active());
        QCOMPARE(pauses, 1);
        QVERIFY(!playerPauseAfterTrack);

        // 到点时已暂停则立即停止而非进入等待。
        timer.observePlayback(true, false, 6, 1, 50 * 1000);
        timer.startMinutes(1);
        timer.advanceMs(60 * 1000);
        QVERIFY(!timer.active());
        QCOMPARE(pauses, 2);
        QVERIFY(!playerPauseAfterTrack);
    }

    RHINE_TEST(clamp_and_boundary_ticks, "负数超限输入、最后一毫秒与超大推进边界") {
        int pauses = 0;
        SleepTimerController timer;
        timer.setCallbacks([&] { ++pauses; }, nullptr);
        timer.setFinishCurrentTrack(false);

        // 负数与 0 分钟裁剪到 MinMinutes（1 分钟）。
        timer.startMinutes(-30);
        QCOMPARE(timer.remainingSeconds(), SleepTimerController::MinMinutes * 60);
        QCOMPARE(timer.badgeText(), QStringLiteral("01:00"));

        timer.startMinutes(0);
        QCOMPARE(timer.remainingSeconds(), SleepTimerController::MinMinutes * 60);

        // 超过 MaxMinutes 裁剪到 999 分钟。
        timer.startMinutes(5000);
        QCOMPARE(timer.remainingSeconds(), SleepTimerController::MaxMinutes * 60);
        QCOMPARE(timer.badgeText(), QStringLiteral("999:00"));

        // 负数与 0 elapsed 不推进倒计时，也不发射多余信号。
        QSignalSpy changedSpy(&timer, &SleepTimerController::changed);
        timer.advanceMs(-5000);
        timer.advanceMs(0);
        QCOMPARE(changedSpy.count(), 0);
        QCOMPARE(timer.remainingSeconds(), SleepTimerController::MaxMinutes * 60);

        // 最后一毫秒边界：剩 1ms 时仍处于倒计时，再推进 1ms 立即触发一次暂停。
        timer.startMinutes(1);
        timer.advanceMs(59 * 1000 + 999);
        QVERIFY(timer.active());
        QCOMPARE(timer.remainingSeconds(), 1);
        QCOMPARE(pauses, 0);

        timer.advanceMs(1);
        QVERIFY(!timer.active());
        QCOMPARE(pauses, 1);

        // 超大时间推进直接归零且仅触发一次暂停，不出现负数下溢。
        timer.startMinutes(5);
        timer.advanceMs(std::numeric_limits<qint64>::max() / 2);
        QVERIFY(!timer.active());
        QCOMPARE(timer.remainingSeconds(), -1);
        QCOMPARE(pauses, 2);

        // 格式化边界：负数秒归零。
        QCOMPARE(SleepTimerController::formatCountdown(-10), QStringLiteral("00:00"));
        QCOMPARE(SleepTimerController::formatCountdown(0), QStringLiteral("00:00"));
    }

    RHINE_TEST(cancel_and_restart_state, "连续取消、重设清理旧状态与中途切换曲终选项") {
        int pauses = 0;
        bool playerPauseAfterTrack = false;
        int pauseAfterTrackCalls = 0;

        SleepTimerController timer;
        timer.setCallbacks([&] { ++pauses; }, [&](bool enabled) {
            playerPauseAfterTrack = enabled;
            ++pauseAfterTrackCalls;
        });

        timer.setFinishCurrentTrack(true);
        timer.observePlayback(true, true, 1, 0, 120 * 1000);
        timer.startMinutes(1);
        timer.advanceMs(60 * 1000);
        QVERIFY(timer.waitingForTrackEnd());
        QVERIFY(playerPauseAfterTrack);

        // 连续取消：首次清除状态并发出 changed，第二次幂等无多余信号。
        QSignalSpy changedSpy(&timer, &SleepTimerController::changed);
        timer.cancel();
        QVERIFY(!timer.active());
        QVERIFY(!playerPauseAfterTrack);
        QCOMPARE(changedSpy.count(), 1);

        timer.cancel();
        QVERIFY(!timer.active());
        QCOMPARE(changedSpy.count(), 1);

        // 重启定时器清理旧提示并重置倒计时；中途关闭/开启播完当前歌曲同步更新过渡保护。
        timer.startMinutes(1);
        timer.advanceMs(60 * 1000);
        QVERIFY(!timer.statusMessage().isEmpty());

        timer.startMinutes(1);
        QVERIFY(timer.statusMessage().isEmpty());
        QCOMPARE(timer.mode(), SleepTimerController::Mode::Countdown);
        timer.advanceMs(50 * 1000);
        QVERIFY(playerPauseAfterTrack);

        timer.setFinishCurrentTrack(false);
        QVERIFY(!playerPauseAfterTrack);

        // 重复设置同一布尔值不发射多余信号。
        changedSpy.clear();
        timer.setFinishCurrentTrack(false);
        QCOMPARE(changedSpy.count(), 0);

        timer.setFinishCurrentTrack(true);
        QVERIFY(playerPauseAfterTrack);
        QVERIFY(pauseAfterTrackCalls > 0);
        QCOMPARE(pauses, 0);
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(SleepTimerTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    SleepTimerTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "SleepTimerChecks.moc"
