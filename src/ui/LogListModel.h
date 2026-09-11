#pragma once
#include <QAbstractListModel>
#include <QString>
#include <QVector>
#include <QtQml/qqmlregistration.h>

namespace wifitools {

/// 日志级别
enum class LogLevel {
    Info = 0,   // 信息（textPrimary）
    Success,    // 成功（绿色）
    Warning,    // 警告（黄色）
    Error,      // 错误（红色）
};

/// 日志列表项
struct LogItem {
    QString time;       // 时间戳 HH:mm:ss
    QString text;       // 日志内容
    int     level = 0;  // LogLevel
};

/// 日志列表模型（分级着色）
///
/// 内存有界：日志超过 maxRows 后按批量（最多再保留 64 行）滚动丢弃最旧条目，避免长跑后无限累积拖慢 UI。
class LogListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int maxRows READ maxRows WRITE setMaxRows NOTIFY maxRowsChanged)
public:
    enum Roles {
        TimeRole = Qt::UserRole + 1,
        TextRole,
        LevelRole,
    };

    explicit LogListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 追加日志（自动加时间戳）；超出 maxRows 后批量截断最旧条目
    Q_INVOKABLE void append(const QString& text, int level = 0);
    /// 清空日志
    Q_INVOKABLE void clear();

    /// 当前保留日志的纯文本（每行 "HH:mm:ss  内容"），供复制用
    Q_INVOKABLE QString allText() const;
    /// 将当前保留日志复制到系统剪贴板
    Q_INVOKABLE void copyAll();

    /// 日志保留下限（默认 5000），模型实际有界 [maxRows, maxRows+64]；改小会立即截断
    int maxRows() const { return m_maxRows; }
    void setMaxRows(int rows);

signals:
    void maxRowsChanged();

private:
    void trimFromFront(int count);

    QVector<LogItem> m_items;
    int m_maxRows = 5000;
};

} // namespace wifitools