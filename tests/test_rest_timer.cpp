#include <QtTest>
#include "../src/pipeline/RestTimerController.h"

using namespace wifitools;

class TestRestTimer : public QObject {
    Q_OBJECT

private slots:
    void testDefaultProperties() {
        RestTimerController timer;
        QCOMPARE(timer.isEnabled(), false);
        QCOMPARE(timer.workMinutes(), 30);
        QCOMPARE(timer.restMinutes(), 5);
        QCOMPARE(timer.isRunning(), false);
        QCOMPARE(timer.isPaused(), false);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseIdle));
        QCOMPARE(timer.remainingSeconds(), 0);
        QCOMPARE(timer.isResting(), false);
        QCOMPARE(timer.statusText(), QStringLiteral("未开启"));
    }

    void testEnableAndReadyState() {
        RestTimerController timer;
        timer.setEnabled(true);
        QCOMPARE(timer.isEnabled(), true);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseIdle));
        QCOMPARE(timer.statusText(), QStringLiteral("就绪"));
    }

    void testStartRunningTransitionsToWorking() {
        RestTimerController timer;
        timer.setWorkMinutes(10);
        timer.setRestMinutes(2);
        timer.setEnabled(true);

        timer.setRunning(true);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseWorking));
        QCOMPARE(timer.remainingSeconds(), 10 * 60);
        QCOMPARE(timer.isResting(), false);
        QVERIFY(timer.statusText().contains(QStringLiteral("运行中")));
    }

    void testManualPauseSuspendsCountdown() {
        RestTimerController timer;
        timer.setWorkMinutes(5);
        timer.setEnabled(true);
        timer.setRunning(true);

        int initialSeconds = timer.remainingSeconds();
        timer.setPaused(true);
        QCOMPARE(timer.isPaused(), true);
        QVERIFY(timer.statusText().contains(QStringLiteral("已暂停")));

        // 在暂停状态下 tick，秒数不减少
        timer.tick();
        QCOMPARE(timer.remainingSeconds(), initialSeconds);

        // 恢复
        timer.setPaused(false);
        timer.tick();
        QCOMPARE(timer.remainingSeconds(), initialSeconds - 1);
    }

    void testTransitionFromWorkingToRestingAndBack() {
        RestTimerController timer;
        timer.setWorkMinutes(1); // 60 秒
        timer.setRestMinutes(1); // 60 秒
        timer.setEnabled(true);
        timer.setRunning(true);

        bool pauseRequested = false;
        bool resumeRequested = false;

        connect(&timer, &RestTimerController::requestPause, [&](bool paused) {
            if (paused) pauseRequested = true;
            else resumeRequested = true;
        });

        // 快进 59 秒
        for (int i = 0; i < 59; ++i) {
            timer.tick();
        }
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseWorking));
        QCOMPARE(timer.remainingSeconds(), 1);
        QCOMPARE(pauseRequested, false);

        // 第 60 秒，进入休息阶段
        timer.tick();
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseResting));
        QCOMPARE(timer.isResting(), true);
        QCOMPARE(timer.remainingSeconds(), 60);
        QCOMPARE(pauseRequested, true);
        QVERIFY(timer.statusText().contains(QStringLiteral("休息中")));

        // 休息阶段倒数 59 秒
        for (int i = 0; i < 59; ++i) {
            timer.tick();
        }
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseResting));
        QCOMPARE(timer.remainingSeconds(), 1);
        QCOMPARE(resumeRequested, false);

        // 休息第 60 秒结束，回到工作阶段
        timer.tick();
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseWorking));
        QCOMPARE(timer.isResting(), false);
        QCOMPARE(timer.remainingSeconds(), 60);
        QCOMPARE(resumeRequested, true);
    }

    void testDisableDuringRestingResumesPipeline() {
        RestTimerController timer;
        timer.setWorkMinutes(1);
        timer.setRestMinutes(1);
        timer.setEnabled(true);
        timer.setRunning(true);

        // 耗尽工作时间进入休息
        for (int i = 0; i < 60; ++i) {
            timer.tick();
        }
        QCOMPARE(timer.isResting(), true);

        bool resumeRequested = false;
        connect(&timer, &RestTimerController::requestPause, [&](bool paused) {
            if (!paused) resumeRequested = true;
        });

        // 用户在休息途中关闭定时休息
        timer.setEnabled(false);
        QCOMPARE(resumeRequested, true);
        QCOMPARE(timer.isResting(), false);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseIdle));
        QCOMPARE(timer.statusText(), QStringLiteral("未开启"));
    }

    void testStopRunningResetsToIdle() {
        RestTimerController timer;
        timer.setWorkMinutes(10);
        timer.setEnabled(true);
        timer.setRunning(true);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseWorking));

        timer.setRunning(false);
        QCOMPARE(timer.phase(), int(RestTimerController::PhaseIdle));
        QCOMPARE(timer.remainingSeconds(), 0);
        QCOMPARE(timer.statusText(), QStringLiteral("就绪"));
    }

    void testFormatDuration() {
        QCOMPARE(RestTimerController::formatDuration(0), QStringLiteral("00:00"));
        QCOMPARE(RestTimerController::formatDuration(65), QStringLiteral("01:05"));
        QCOMPARE(RestTimerController::formatDuration(3665), QStringLiteral("01:01:05"));
    }
};

QTEST_MAIN(TestRestTimer)
#include "test_rest_timer.moc"
