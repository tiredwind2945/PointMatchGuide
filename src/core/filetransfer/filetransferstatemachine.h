#pragma once

#include "remotefileinfo.h"

namespace FileTransfer {

/// 文件传输状态机：管理合法的状态迁移与按钮使能。
/// 纯逻辑，不依赖 Qt Widgets。
class FileTransferStateMachine
{
public:
    FileTransferStateMachine();

    /// 当前状态
    State currentState() const;

    /// 重置到 Idle
    void reset();

    /// 请求迁移到指定状态；返回是否合法
    bool requestTransition(State target);

    /// 返回当前状态对应的按钮使能
    ButtonFlags currentButtonFlags() const;

private:
    bool canTransition(State from, State to) const;

    State m_state = State::Idle;
};

} // namespace FileTransfer
