#pragma once
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 应用级只读信息（目前只有更新日志正文）
///
/// 单独立一个类而不是塞进 AppConfig：AppConfig 是**用户可写**的运行时配置
/// （app_config.json），而这里是**编译期常量**（随程序打包的文档），两者混在一起
/// 会让人误以为改配置能改出更新日志。
class AppInfo : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    /// 更新日志正文（Markdown，已去掉文档自身的一级标题）
    Q_PROPERTY(QString changelogMarkdown READ changelogMarkdown CONSTANT)

public:
    explicit AppInfo(QObject* parent = nullptr);

    QString changelogMarkdown() const { return m_changelog; }

    /// 去掉 Markdown 的一级标题行（仅当首行以 "# " 开头时）。
    ///
    /// 资源文件的第一行是「# 更新日志 v0.3.0」——独立阅读该 .md 时需要它，而对话框
    /// 头部已经显示同样的信息，两者都渲染就会重复一遍。放在 C++ 侧而不是 QML 的
    /// 正则替换：这里有明确的"是什么格式"判据，读错格式的行为是"原样返回"。
    static QString stripLeadingTitle(const QString& md);

private:
    QString m_changelog;
};

} // namespace wifitools
