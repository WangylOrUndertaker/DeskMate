#ifndef CONVERSATIONMESSAGEMODEL_H
#define CONVERSATIONMESSAGEMODEL_H

#include <QAbstractListModel>
#include <QVariantList>
#include <QVariantMap>
#include <QHash>

namespace DeskMate {

// T-999（D-116）：对话消息增量模型。
//
// 为什么需要独立模型而不是继续用 QVariantList + Repeater：
//   `messages` 属性每次变化都会返回全新数组，Repeater 收到后**整体销毁重建全部 delegate**；
//   长历史时每次发消息/每次流式收尾都全量重建，卡顿且滚动位置被瞬时高度归零拽回顶部。
//   本模型用 beginInsertRows/beginRemoveRows 做真正的增量：
//     · 新消息只 append 一行（末尾插入）——已有 delegate 全部保留；
//     · 分页加载更早历史只 prepend N 行（头部插入）——视口锚点由页面按高度差补偿；
//     · 清空/截断才 reset。
// 数据本身仍由 ConversationExtension 从 m_history 算好（QVariantMap 行），
// 模型只负责"哪几行可见 + 增量通知"。日期分隔标签由 C++ 按全量历史算好，
// 窗口怎么滑都一致。
class ConversationMessageModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        MsgRoleRole = Qt::UserRole + 1,   // "user" | "assistant"
        MsgContentRole,                    // 原文
        MsgFormatRole,                     // "markdown" | "plain"
        MsgImagesRole,                     // QStringList（本地路径）
        MsgTimeRole,                       // ISO 时间（旧历史可能为空）
        MsgTimeLabelRole,                  // "HH:mm"（展示用）
        MsgDateLabelRole,                  // 非空 = 本条该渲染日期分隔行（今天/昨天/日期）
        MsgDateTextRole,                   // 本条所属日期组文案（始终有值；窗口首行兜底显示分隔用）
        MsgReasoningRole,                  // 思考过程文本（折叠卡片）
        MsgToolsRole,                      // QVariantList of {name,args,result,ok}
        MsgFilesRole,                      // T-1000：拖入/粘贴的附件引用 [{path,name,kind,size,isDir}]
        MsgStepsRole,                      // T-1024：步骤时间线 [{kind,text/name,args,result,ok,ms}]
    };
    Q_ENUM(Roles)

    explicit ConversationMessageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // 全量重置（启动加载 / 清空 / 测试截断）。
    void resetRows(const QVariantList &rows);
    // 新消息追加到末尾（增量，不重建已有行）。
    void appendRow(const QVariantMap &row);
    // 更早一页插到头部（增量，不重建已有行）。
    void prependRows(const QVariantList &rows);
    // 历史上限截断 / 尾部窗口滑动时丢掉头部一行。
    void removeFirst();
    void clearAll();
    int count() const { return m_rows.size(); }
    const QVariantList &rows() const { return m_rows; }

private:
    static QVariant fieldOf(const QVariantMap &row, int role);
    QVariantList m_rows;
};

} // namespace DeskMate

#endif // CONVERSATIONMESSAGEMODEL_H
