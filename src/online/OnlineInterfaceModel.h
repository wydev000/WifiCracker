#pragma once

// 在线网卡下拉/勾选模型（对标 NeTools on_interfaces 的网卡列表）。
//
// - label 口径 `description || name || "-"`（与 NeTools 网卡行一致；行内日志
//   `选中网卡：` 与 `使用网卡：` 同口径）。
// - setInterfaces 保留上次勾选网卡名（对齐 checked_names 保留）；首次填充
//   （无历史勾选）默认只勾首个——§6.1 QML 默认只勾首网卡，模型直接落实。

#include "NetshOutput.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QVector>
#include <QtQml/qqmlregistration.h>

#include <string>
#include <vector>

namespace wifitools {

class OnlineInterfaceModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool allChecked READ allChecked NOTIFY checkedChanged)
public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        DescriptionRole,
        LabelRole,
        StateRole,
        CheckedRole,
        CodeRole,
    };

    explicit OnlineInterfaceModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    /// 刷新网卡列表：按名保留上次勾选；首次填充（无历史）默认勾首个。
    Q_INVOKABLE void setInterfaces(const std::vector<OnlineInterface>& ifs);
    /// QML 喂入通道：[{name, description, state}]，同 setInterfaces 语义
    /// （扫描桥 interfacesReady 的行直接喂入）。
    Q_INVOKABLE void setInterfaceMaps(const QVariantList& ifs);
    /// 已勾选的网卡名
    Q_INVOKABLE QStringList checkedNames() const;
    /// 已勾选的网卡对象列表：[{name, description}]
    Q_INVOKABLE QVariantList checkedInterfaces() const;
    /// 勾选/去勾一行
    Q_INVOKABLE void setChecked(int row, bool checked);
    /// 全选 / 全不选
    Q_INVOKABLE void checkAll(bool checked);
    /// 按网卡名称批量设置勾选状态（启动恢复 / 预设应用，支持 QStringList 与 JS 数组/QVariantList）
    Q_INVOKABLE void setCheckedNames(const QVariant& names);
    void setCheckedNames(const QStringList& names);
    bool allChecked() const;

    /// label 口径集中一处：description || name || "-"
    static QString labelOf(const QString& name, const QString& description);
    static QString codeOf(int index);

    Q_INVOKABLE QString codeForName(const QString& name) const;
    Q_INVOKABLE QString codeForRow(int row) const;
    Q_INVOKABLE QStringList interfaceNames() const;

signals:
    void checkedChanged();

private:
    struct Row {
        QString name;
        QString description;
        QString state;
        bool checked = false;
    };
    QVector<Row> m_rows;
    bool m_hadChecked = false; // 是否有过历史勾选（决定首次默认勾首个）
};

} // namespace wifitools
