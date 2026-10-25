#include <QtTest>
#include "../src/utils/SystemPower.h"

using namespace wifitools;

class TestSystemPower : public QObject {
    Q_OBJECT

private slots:
    void testActionNames() {
        QCOMPARE(SystemPower::actionName(SystemPower::ActionNone), QStringLiteral("无操作"));
        QCOMPARE(SystemPower::actionName(SystemPower::ActionSleep), QStringLiteral("睡眠"));
        QCOMPARE(SystemPower::actionName(SystemPower::ActionHibernate), QStringLiteral("休眠"));
        QCOMPARE(SystemPower::actionName(SystemPower::ActionShutdown), QStringLiteral("关机"));
    }

    void testDryRunExecution() {
        SystemPower power;
        power.setDryRun(true);
        QVERIFY(power.isDryRun());

        // None
        QVERIFY(power.executeAction(SystemPower::ActionNone));
        QCOMPARE(power.lastExecutedAction(), int(SystemPower::ActionNone));

        // Sleep
        QVERIFY(power.executeAction(SystemPower::ActionSleep));
        QCOMPARE(power.lastExecutedAction(), int(SystemPower::ActionSleep));

        // Hibernate
        QVERIFY(power.executeAction(SystemPower::ActionHibernate));
        QCOMPARE(power.lastExecutedAction(), int(SystemPower::ActionHibernate));

        // Shutdown
        QVERIFY(power.executeAction(SystemPower::ActionShutdown));
        QCOMPARE(power.lastExecutedAction(), int(SystemPower::ActionShutdown));
    }
};

QTEST_MAIN(TestSystemPower)
#include "test_system_power.moc"
