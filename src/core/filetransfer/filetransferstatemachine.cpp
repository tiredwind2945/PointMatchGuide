#include "filetransferstatemachine.h"

namespace FileTransfer {

FileTransferStateMachine::FileTransferStateMachine()
    = default;

State FileTransferStateMachine::currentState() const
{
    return m_state;
}

void FileTransferStateMachine::reset()
{
    m_state = State::Idle;
}

bool FileTransferStateMachine::requestTransition(State target)
{
    if (!canTransition(m_state, target))
        return false;
    m_state = target;
    return true;
}

ButtonFlags FileTransferStateMachine::currentButtonFlags() const
{
    return buttonFlagsForState(m_state);
}

bool FileTransferStateMachine::canTransition(State from, State to) const
{
    // 任意状态可进入 Error
    if (to == State::Error)
        return true;

    // 从 Error 只能回到 Idle
    if (from == State::Error)
        return to == State::Idle;

    switch (from) {
    case State::Idle:
        return to == State::Connecting;
    case State::Connecting:
        return to == State::Connected || to == State::Idle;
    case State::Connected:
        return to == State::Listing || to == State::Downloading
            || to == State::Uploading || to == State::Idle;
    case State::Listing:
        return to == State::Connected || to == State::Cancelling || to == State::Idle;
    case State::Downloading:
        return to == State::Connected || to == State::Cancelling || to == State::Idle;
    case State::Uploading:
        return to == State::Connected || to == State::Cancelling || to == State::Idle;
    case State::Cancelling:
        return to == State::Connected || to == State::Idle;
    case State::Error:
        return to == State::Idle;
    }
    return false;
}

} // namespace FileTransfer
