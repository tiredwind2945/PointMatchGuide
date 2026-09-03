#pragma once

#include <QtGlobal>

/// 模拟通信界面的高频原始帧缓存策略。
namespace SimuCommunicationEventPolicy {

constexpr int kMaxRawFrameRows = 500;

/// 追加一帧后的列表应淘汰条数；纯函数便于不依赖 Widgets 的回归测试。
inline int rawFrameRowsToDiscard(int rowCount)
{
    return qMax(0, rowCount - kMaxRawFrameRows);
}

} // namespace SimuCommunicationEventPolicy
