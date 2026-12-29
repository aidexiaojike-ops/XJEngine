#include "Input/XJInput.h"

#include "Edit/XJGlfwWindow.h"

namespace XJ
{
    void XJInput::SetWindow(XJGlfwWindow* window)
    {
        if (mWindow == window)
            return;

        mWindow = window;
        mInputState = {};
    }

    void XJInput::Update(float deltaTime)
    {
        (void)deltaTime;
        if (!mWindow)
            return;

        // 失焦时也要清空窗口累计的滚轮，避免切回来后突然缩放。
        const glm::vec2 scroll = mWindow->XJConsumeScrollDelta();
        if (!mWindow->IsWindowFocused())
        {
            mInputState = {};
            return;
        }

        // 首次采集和恢复焦点时只建立基准，按住的键不产生新的按下事件。
        const bool hasPrevious = mInputState.WindowFocused;
        mInputState.WindowFocused = true;
        mInputState.ScrollDelta = scroll;

        // GLFW 不接受小于 KEY_SPACE 的键值。
        for (int key = KEY_SPACE; key <= KEY_LAST; ++key)
        {
            const bool held = mWindow->IsKeyDown(key);
            const bool previous = mInputState.mKeysHeld[key];
            mInputState.mKeysPressed[key] = hasPrevious && held && !previous;
            mInputState.mKeysReleased[key] = hasPrevious && !held && previous;
            mInputState.mKeysHeld[key] = held;
        }

        for (int button = 0; button <= MOUSE_BUTTON_LAST; ++button)
        {
            const bool held = mWindow->IsMouseDown(static_cast<MouseButton>(button));
            const bool previous = mInputState.mMouseButtonsHeld[button];
            mInputState.mMouseButtonsPressed[button] = hasPrevious && held && !previous;
            mInputState.mMouseButtonsReleased[button] = hasPrevious && !held && previous;
            mInputState.mMouseButtonsHeld[button] = held;
        }

        const glm::vec2 previousPosition = mInputState.MousePosition;
        mWindow->XJGetMousePos(mInputState.MousePosition);
        mInputState.MouseDelta = hasPrevious
            ? mInputState.MousePosition - previousPosition
            : glm::vec2(0.0f);
    }

    bool XJInputState::IsKeyDown(Key key) const
    {
        return key >= 0 && key <= KEY_LAST && mKeysHeld[key];
    }
    bool XJInputState::IsKeyPressed(Key key) const
    {
        return key >= 0 && key <= KEY_LAST && mKeysPressed[key];
    }
    bool XJInputState::IsKeyReleased(Key key) const
    {
        return key >= 0 && key <= KEY_LAST && mKeysReleased[key];
    }

    bool XJInputState::IsMouseButtonDown(MouseButton button) const
    {
        return button >= 0 && button <= MOUSE_BUTTON_LAST && mMouseButtonsHeld[button];
    }
    bool XJInputState::IsMouseButtonPressed(MouseButton button) const
    {
        return button >= 0 && button <= MOUSE_BUTTON_LAST && mMouseButtonsPressed[button];
    }
    bool XJInputState::IsMouseButtonReleased(MouseButton button) const
    {
        return button >= 0 && button <= MOUSE_BUTTON_LAST && mMouseButtonsReleased[button];
    }

    float XJInputState::GetAxis(XJInputAxis axis) const
    {
        switch(axis)
        {
            case XJInputAxis::Horizontal:
                return (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT) ? 1.0f : 0.0f) +
                       (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT) ? -1.0f : 0.0f);
            case XJInputAxis::Vertical:
                return (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP) ? 1.0f : 0.0f) +
                       (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN) ? -1.0f : 0.0f);
            default:
                return 0.0f;// 同时按相反方向时抵消为 0
        }
    }
}
