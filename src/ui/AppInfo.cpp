#include "AppInfo.h"

#include <QFile>

namespace wifitools {

AppInfo::AppInfo(QObject* parent)
    : QObject(parent)
{
    // 资源路径由 CMake 的 qt_add_resources(ALIAS "CHANGELOG.md") 固定，与源文件
    // 在仓库里的位置解耦
    QFile f(QStringLiteral(":/CHANGELOG.md"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // 打不开时给一句可读的说明，而不是空白对话框：资源没打进包是发布事故，
        // 用户看到的应该是一句提示
        m_changelog = tr("无法读取更新日志：%1").arg(f.errorString());
        return;
    }
    m_changelog = stripLeadingTitle(QString::fromUtf8(f.readAll()));
}

QString AppInfo::stripLeadingTitle(const QString& md)
{
    const qsizetype nl = md.indexOf(QLatin1Char('\n'));
    if (nl < 0 || !md.startsWith(QLatin1String("# ")))
        return md;
    return md.mid(nl + 1);
}

} // namespace wifitools
