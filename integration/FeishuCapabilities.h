#ifndef FEISHUCAPABILITIES_H
#define FEISHUCAPABILITIES_H

#include <QString>
#include <QStringList>
#include <QVector>

namespace DeskMate {

// 飞书能力表（REQ-232 §2.2）。
//
// 设计意图：用户要的是"通用查询"，但飞书有几百个接口，不可能全做。
// 做法是维护一张**数据表**而不是一堆 if：加能力 = 表里加一行，
// 加完自动出现在设置页的能力清单里，也自动可被对话入口匹配到。
//
// 每一项描述"这个能力叫什么、需要什么权限、参数怎么填"。
// 具体调用由后端实现（见 IFeishuBackend）——表和实现分离，
// 是因为不同后端（CLI / 直连 HTTP）用的命令与 URL 不同，但能力语义是同一套。
struct FeishuCapability
{
    QString id;            // 能力唯一标识，如 "attendance"
    QString displayName;   // 中文显示名，如 "考勤打卡"
    QString description;   // 一句话说明（设置页展示）
    QStringList scopes;    // 所需权限码；空 = 无需额外权限
    QStringList keywords;  // 对话意图匹配关键词（中文口语，如 "打卡"、"工时"）
    bool requiresRange = false;   // 是否需要日期区间（缺省时按最近 7 天）
    bool readOnly = true;         // 本期全部只读；留字段是为了以后写操作不误入
};

// 能力表定义（静态常量）。加新能力只改这里。
const QVector<FeishuCapability> &feishuCapabilities();

// 按 id 查能力；不存在返回空（调用方须判空）
const FeishuCapability *findFeishuCapability(const QString &id);

// 本地意图识别：从一句中文里判断用户想问哪个能力。
// 返回能力 id；无法判断返回空字符串。
// 说明：这是"免费通道不支持 function calling"时的兜底路径（REQ-232 验收 7），
// 也是本地可测的稳定路径，不依赖模型。
QString matchFeishuIntent(const QString &text);

// 判断这句话是不是在**询问飞书连接状态**（T-243）。
//
// 为什么单独一个函数、而不是塞进能力表：
// 能力表描述的是"能查到什么数据"，每一项都要 scopes、要一次 API 调用。
// "你连上飞书了吗"没有数据可查，答案是本地状态——它不该出现在设置页的能力清单里，
// 也不该占一条权限。塞进表里会让"能力清单"这个概念变糊。
//
// 为什么必须有：
// 用户实测问"连接好了吗""飞书能连上吗"，本地意图匹配返回空 → bridge 不触发 →
// 这句话就当普通聊天发给了模型。模型不知道DeskMate有飞书能力，于是自己编了一句
// "我本身不支持接入飞书，你可以打开飞书 App 去打卡"。**那句话是模型编的，
// 不是程序给的**，但它看起来像官方答复，用户就信了。
// 这类"问状态"的话必须由程序如实回答，不能交给模型去猜。
bool isFeishuStatusQuery(const QString &text);

} // namespace DeskMate

#endif // FEISHUCAPABILITIES_H
