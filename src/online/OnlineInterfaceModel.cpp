#include "OnlineInterfaceModel.h"

#include <QVariantMap>

namespace wifitools {

OnlineInterfaceModel::OnlineInterfaceModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int OnlineInterfaceModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return m_rows.size();
}

QVariant OnlineInterfaceModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row& r = m_rows[index.row()];
    switch (role) {
    case NameRole:        return r.name;
    case DescriptionRole: return r.description;
    case LabelRole:       return labelOf(r.name, r.description);
    case StateRole:       return r.state;
    case CheckedRole:     return r.checked;
    case CodeRole:        return codeOf(index.row());
    default:              return {};
    }
}

QHash<int, QByteArray> OnlineInterfaceModel::roleNames() const
{
    return {
        {NameRole,        "name"},
        {DescriptionRole, "description"},
        {LabelRole,       "label"},
        {StateRole,       "state"},
        {CheckedRole,     "checked"},
        {CodeRole,        "code"},
    };
}

bool OnlineInterfaceModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != CheckedRole || !index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return false;
    const bool checked = value.toBool();
    if (m_rows[index.row()].checked == checked)
        return true;
    m_rows[index.row()].checked = checked;
    m_hadChecked = true;
    emit dataChanged(index, index, {CheckedRole});
    emit checkedChanged();
    return true;
}

Qt::ItemFlags OnlineInterfaceModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f = QAbstractListModel::flags(index);
    if (index.isValid())
        f |= Qt::ItemIsUserCheckable;
    return f;
}

void OnlineInterfaceModel::setInterfaces(const std::vector<OnlineInterface>& ifs)
{
    QSet<QString> keep;
    if (m_hadChecked) {
        for (const Row& r : m_rows) {
            if (r.checked)
                keep.insert(r.name);
        }
    }
    beginResetModel();
    m_rows.clear();
    for (size_t i = 0; i < ifs.size(); ++i) {
        Row r;
        r.name = QString::fromStdString(ifs[i].name);
        r.description = QString::fromStdString(ifs[i].description);
        r.state = QString::fromStdString(ifs[i].state);
        if (m_hadChecked)
            r.checked = keep.contains(r.name);
        else
            r.checked = (i == 0); // 首次默认只勾首个（§6.1）
        m_rows.push_back(r);
    }
    endResetModel();
    emit checkedChanged();
}

QStringList OnlineInterfaceModel::checkedNames() const
{
    QStringList out;
    for (const Row& r : m_rows) {
        if (r.checked)
            out << r.name;
    }
    return out;
}

QVariantList OnlineInterfaceModel::checkedInterfaces() const
{
    QVariantList out;
    for (const Row& r : m_rows) {
        if (r.checked) {
            QVariantMap m;
            m.insert(QStringLiteral("name"), r.name);
            m.insert(QStringLiteral("description"), r.description);
            out.append(m);
        }
    }
    return out;
}

void OnlineInterfaceModel::setInterfaceMaps(const QVariantList& ifs)
{
    std::vector<OnlineInterface> vec;
    vec.reserve(static_cast<size_t>(ifs.size()));
    for (const QVariant& v : ifs) {
        const QVariantMap m = v.toMap();
        OnlineInterface fi;
        fi.name = m.value(QStringLiteral("name")).toString().toStdString();
        fi.description = m.value(QStringLiteral("description")).toString().toStdString();
        fi.state = m.value(QStringLiteral("state")).toString().toStdString();
        vec.push_back(std::move(fi));
    }
    setInterfaces(vec);
}

void OnlineInterfaceModel::setChecked(int row, bool checked)
{
    if (row < 0 || row >= m_rows.size())
        return;
    setData(index(row, 0), checked, CheckedRole);
}

void OnlineInterfaceModel::checkAll(bool checked)
{
    bool changed = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].checked != checked) {
            m_rows[i].checked = checked;
            changed = true;
        }
    }
    if (changed) {
        m_hadChecked = true;
        emit dataChanged(index(0, 0), index(m_rows.size() - 1, 0), {CheckedRole});
        emit checkedChanged();
    }
}

void OnlineInterfaceModel::setCheckedNames(const QVariant& namesVar)
{
    QStringList names;
    if (namesVar.canConvert<QStringList>()) {
        names = namesVar.toStringList();
    } else if (namesVar.canConvert<QVariantList>()) {
        const auto list = namesVar.toList();
        for (const auto& v : list)
            names.append(v.toString());
    }
    setCheckedNames(names);
}

void OnlineInterfaceModel::setCheckedNames(const QStringList& names)
{
    if (m_rows.isEmpty())
        return;
    m_hadChecked = true;
    const QSet<QString> nameSet(names.begin(), names.end());
    bool changed = false;
    for (int i = 0; i < m_rows.size(); ++i) {
        const bool shouldCheck = nameSet.contains(m_rows[i].name);
        if (m_rows[i].checked != shouldCheck) {
            m_rows[i].checked = shouldCheck;
            changed = true;
        }
    }
    if (changed) {
        emit dataChanged(index(0, 0), index(m_rows.size() - 1, 0), {CheckedRole});
        emit checkedChanged();
    }
}

bool OnlineInterfaceModel::allChecked() const
{
    if (m_rows.empty())
        return false;
    for (const auto& r : m_rows) {
        if (!r.checked)
            return false;
    }
    return true;
}

QString OnlineInterfaceModel::codeOf(int index)
{
    if (index >= 0 && index < 26)
        return QStringLiteral("[%1]").arg(QChar(static_cast<ushort>('A' + index)));
    if (index >= 26)
        return QStringLiteral("[%1]").arg(index + 1);
    return QStringLiteral("[-]");
}

QString OnlineInterfaceModel::codeForName(const QString& name) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].name == name)
            return codeOf(i);
    }
    return QString();
}

QString OnlineInterfaceModel::codeForRow(int row) const
{
    if (row >= 0 && row < m_rows.size())
        return codeOf(row);
    return QString();
}

QStringList OnlineInterfaceModel::interfaceNames() const
{
    QStringList out;
    out.reserve(m_rows.size());
    for (const auto& r : m_rows)
        out << r.name;
    return out;
}

QString OnlineInterfaceModel::labelOf(const QString& name, const QString& description)
{
    if (!description.isEmpty())
        return description;
    if (!name.isEmpty())
        return name;
    return QStringLiteral("-");
}

} // namespace wifitools
