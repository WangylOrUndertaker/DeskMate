#include "ConversationMessageModel.h"

namespace DeskMate {

ConversationMessageModel::ConversationMessageModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ConversationMessageModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_rows.size();
}

QVariant ConversationMessageModel::fieldOf(const QVariantMap &row, int role)
{
    switch (role) {
    case MsgRoleRole:       return row.value(QStringLiteral("role"));
    case MsgContentRole:    return row.value(QStringLiteral("content"));
    case MsgFormatRole:     return row.value(QStringLiteral("format"));
    case MsgImagesRole:     return row.value(QStringLiteral("images"));
    case MsgTimeRole:       return row.value(QStringLiteral("time"));
    case MsgTimeLabelRole:  return row.value(QStringLiteral("timeLabel"));
    case MsgDateLabelRole:  return row.value(QStringLiteral("dateLabel"));
    case MsgDateTextRole:   return row.value(QStringLiteral("dateText"));
    case MsgReasoningRole:  return row.value(QStringLiteral("reasoning"));
    case MsgToolsRole:      return row.value(QStringLiteral("tools"));
    case MsgFilesRole:      return row.value(QStringLiteral("files"));
    case MsgStepsRole:      return row.value(QStringLiteral("steps"));
    default:                return QVariant();
    }
}

QVariant ConversationMessageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return QVariant();
    return fieldOf(m_rows.at(index.row()).toMap(), role);
}

QHash<int, QByteArray> ConversationMessageModel::roleNames() const
{
    QHash<int, QByteArray> r;
    r.insert(MsgRoleRole, "msgRole");
    r.insert(MsgContentRole, "msgContent");
    r.insert(MsgFormatRole, "msgFormat");
    r.insert(MsgImagesRole, "msgImages");
    r.insert(MsgTimeRole, "msgTime");
    r.insert(MsgTimeLabelRole, "msgTimeLabel");
    r.insert(MsgDateLabelRole, "msgDateLabel");
    r.insert(MsgDateTextRole, "msgDateText");
    r.insert(MsgReasoningRole, "msgReasoning");
    r.insert(MsgToolsRole, "msgTools");
    r.insert(MsgFilesRole, "msgFiles");
    r.insert(MsgStepsRole, "msgSteps");
    return r;
}

void ConversationMessageModel::resetRows(const QVariantList &rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void ConversationMessageModel::appendRow(const QVariantMap &row)
{
    const int n = m_rows.size();
    beginInsertRows(QModelIndex(), n, n);
    m_rows.append(row);
    endInsertRows();
}

void ConversationMessageModel::prependRows(const QVariantList &rows)
{
    if (rows.isEmpty())
        return;
    beginInsertRows(QModelIndex(), 0, rows.size() - 1);
    for (int i = rows.size() - 1; i >= 0; --i)
        m_rows.prepend(rows.at(i));
    endInsertRows();
}

void ConversationMessageModel::removeFirst()
{
    if (m_rows.isEmpty())
        return;
    beginRemoveRows(QModelIndex(), 0, 0);
    m_rows.removeFirst();
    endRemoveRows();
}

void ConversationMessageModel::clearAll()
{
    beginResetModel();
    m_rows.clear();
    endResetModel();
}


} // namespace DeskMate
