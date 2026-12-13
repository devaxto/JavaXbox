#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <GameInput.h>
#include <wrl/client.h>
#include <windows.ui.core.h>
#include <windows.foundation.h>

#include "launcher_mouse.h"
#include "mouse_support_api.h"

using Microsoft::WRL::ComPtr;
using namespace ABI::Windows::UI::Core;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::System;

extern ComPtr<ICoreWindow> g_authWindow;

namespace {
using PFN_GetCursorPos = BOOL (WINAPI*)(LPPOINT);
using PFN_GetAsyncKeyState = SHORT (WINAPI*)(int);

PFN_GetCursorPos ResolveGetCursorPos() {
    static PFN_GetCursorPos fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32) user32 = LoadLibraryW(L"user32.dll");
        if (user32) fn = reinterpret_cast<PFN_GetCursorPos>(GetProcAddress(user32, "GetCursorPos"));
    }
    return fn;
}

PFN_GetAsyncKeyState ResolveGetAsyncKeyState() {
    static PFN_GetAsyncKeyState fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (!user32) user32 = LoadLibraryW(L"user32.dll");
        if (user32) fn = reinterpret_cast<PFN_GetAsyncKeyState>(GetProcAddress(user32, "GetAsyncKeyState"));
    }
    return fn;
}
typedef int (*PollFrameFn)(MouseSupportFrame*);
typedef unsigned int (*LastActivityFn)(void);
typedef void (*SetHostStateFn)(const MouseSupportHostState*);
constexpr unsigned int kLauncherMouseTimeoutMs = 3000;
constexpr int kCursorModeNormal = 0x00034001;
constexpr float kProtocolWidth = 1920.0f;
constexpr float kProtocolHeight = 1080.0f;

ComPtr<IGameInput>& GameInputInstance() {
    static ComPtr<IGameInput> instance;
    static bool attempted = false;
    if (!attempted) {
        attempted = true;
        if (FAILED(GameInputCreate(instance.GetAddressOf())) || !instance) {
            instance.Reset();
        } else {
            instance->SetFocusPolicy(GameInputDefaultFocusPolicy);
        }
    }
    return instance;
}

void ClampCursor(float& x, float& y, float renderWidth, float renderHeight) {
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    if (x > renderWidth) x = renderWidth;
    if (y > renderHeight) y = renderHeight;
}

bool KeyDown(ICoreWindow* window, VirtualKey key) {
    if (!window) return false;
    CoreVirtualKeyStates states = CoreVirtualKeyStates_None;
    if (FAILED(window->GetAsyncKeyState(key, &states))) return false;
    return (states & CoreVirtualKeyStates_Down) != 0;
}
}

LauncherMouse::LauncherMouse() {
    HMODULE handle = LoadPackagedLibrary(L"mouse_support.dll", 0);
    if (handle) {
        module_ = handle;
        pollProc_ = reinterpret_cast<void*>(GetProcAddress(handle, "MouseSupport_PollFrame"));
        activityProc_ = reinterpret_cast<void*>(GetProcAddress(handle, "MouseSupport_LastActivityTickMs"));
        setHostProc_ = reinterpret_cast<void*>(GetProcAddress(handle, "MouseSupport_SetHostState"));
    }
    // Always available so CoreWindow / Win32 mouse can drive the launcher cursor.
    available_ = true;
}

LauncherMouse::~LauncherMouse() {
}

void LauncherMouse::PushHostState(float renderWidth, float renderHeight) {
    if (!setHostProc_) {
        return;
    }
    MouseSupportHostState state;
    state.windowWidth = static_cast<int>(renderWidth);
    state.windowHeight = static_cast<int>(renderHeight);
    state.menuWidth = static_cast<int>(renderWidth);
    state.menuHeight = static_cast<int>(renderHeight);
    state.cursorMode = kCursorModeNormal;
    state.menuCursorX = x_;
    state.menuCursorY = y_;
    reinterpret_cast<SetHostStateFn>(setHostProc_)(&state);
}

bool LauncherMouse::RelayConnected() const {
    if (!activityProc_) {
        return false;
    }
    LastActivityFn activity = reinterpret_cast<LastActivityFn>(activityProc_);
    const unsigned int last = activity();
    return last != 0 && (DWORD)(GetTickCount() - (DWORD)last) <= kLauncherMouseTimeoutMs;
}

bool LauncherMouse::PollNativeGameInput(float renderWidth, float renderHeight) {
    IGameInput* gameInput = GameInputInstance().Get();
    if (!gameInput) {
        return false;
    }

    ComPtr<IGameInputReading> reading;
    if (FAILED(gameInput->GetCurrentReading(GameInputKindMouse, nullptr, reading.GetAddressOf())) ||
        !reading) {
        return false;
    }

    GameInputMouseState state = {};
    if (!reading->GetMouseState(&state)) {
        return false;
    }

    if (!haveNativeState_) {
        lastNativePosX_ = state.positionX;
        lastNativePosY_ = state.positionY;
        lastNativeWheelY_ = state.wheelY;
        haveNativeState_ = true;
        return false;
    }

    const int64_t dx = state.positionX - lastNativePosX_;
    const int64_t dy = state.positionY - lastNativePosY_;
    const int64_t wheel = state.wheelY - lastNativeWheelY_;
    const bool leftDown = (state.buttons & GameInputMouseLeftButton) != 0;
    lastNativePosX_ = state.positionX;
    lastNativePosY_ = state.positionY;
    lastNativeWheelY_ = state.wheelY;

    bool activity = false;
    if (dx != 0 || dy != 0) {
        x_ += static_cast<float>(dx) * (renderWidth / kProtocolWidth);
        y_ += static_cast<float>(dy) * (renderHeight / kProtocolHeight);
        activity = true;
    }
    if (wheel != 0) {
        wheel_ += static_cast<float>(wheel);
        activity = true;
    }
    if (leftDown && !prevLeftDown_) {
        clickLatched_ = true;
        activity = true;
    }
    if (leftDown != prevLeftDown_) {
        activity = true;
    }
    prevLeftDown_ = leftDown;
    return activity;
}

bool LauncherMouse::PollCoreWindowMouse(float renderWidth, float renderHeight) {
    ICoreWindow* window = g_authWindow.Get();
    if (!window || renderWidth <= 1.0f || renderHeight <= 1.0f) {
        return false;
    }

    Point position = {};
    if (FAILED(window->get_PointerPosition(&position))) {
        return false;
    }

    Rect bounds = {};
    float scaleX = 1.0f;
    float scaleY = 1.0f;
    if (SUCCEEDED(window->get_Bounds(&bounds)) && bounds.Width > 0.0f && bounds.Height > 0.0f) {
        scaleX = renderWidth / bounds.Width;
        scaleY = renderHeight / bounds.Height;
    }

    const float nextX = position.X * scaleX;
    const float nextY = position.Y * scaleY;
    bool activity = false;
    if (!seeded_ || nextX != x_ || nextY != y_) {
        x_ = nextX;
        y_ = nextY;
        activity = true;
    }

    const bool leftDown =
        KeyDown(window, VirtualKey_LeftButton) ||
        (ResolveGetAsyncKeyState() && (ResolveGetAsyncKeyState()(VK_LBUTTON) & 0x8000) != 0);
    if (leftDown && !prevLeftDown_) {
        clickLatched_ = true;
        activity = true;
    }
    if (leftDown != prevLeftDown_) {
        activity = true;
    }
    prevLeftDown_ = leftDown;
    return activity;
}

bool LauncherMouse::PollWin32Cursor(float renderWidth, float renderHeight) {
    auto getCursorPos = ResolveGetCursorPos();
    auto getAsyncKeyState = ResolveGetAsyncKeyState();
    if (!getCursorPos) {
        return false;
    }

    POINT pt = {};
    if (!getCursorPos(&pt)) {
        return false;
    }

    const float nextX = static_cast<float>(pt.x);
    const float nextY = static_cast<float>(pt.y);
    bool activity = false;
    if (!seeded_ || nextX != x_ || nextY != y_) {
        x_ = nextX;
        y_ = nextY;
        activity = true;
    }

    const bool leftDown = getAsyncKeyState && (getAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (leftDown && !prevLeftDown_) {
        clickLatched_ = true;
        activity = true;
    }
    if (leftDown != prevLeftDown_) {
        activity = true;
    }
    prevLeftDown_ = leftDown;
    (void)renderWidth;
    (void)renderHeight;
    return activity;
}

void LauncherMouse::Update(float renderWidth, float renderHeight) {
    if (!available_ || renderWidth <= 1.0f || renderHeight <= 1.0f) {
        return;
    }

    if (!seeded_) {
        x_ = renderWidth * 0.5f;
        y_ = renderHeight * 0.5f;
        seeded_ = true;
    }

    const bool relayConnected = RelayConnected();
    bool sawActivity = false;

    if (relayConnected && pollProc_) {
        MouseSupportFrame frame;
        PollFrameFn poll = reinterpret_cast<PollFrameFn>(pollProc_);
        if (poll(&frame)) {
            sawActivity = true;
            if (frame.hasAbsolute) {
                if (frame.absoluteWindow) {
                    x_ = static_cast<float>(frame.absX);
                    y_ = static_cast<float>(frame.absY);
                } else {
                    x_ = static_cast<float>(frame.absX) * (renderWidth / kProtocolWidth);
                    y_ = static_cast<float>(frame.absY) * (renderHeight / kProtocolHeight);
                }
            } else {
                x_ += static_cast<float>(frame.dx) * (renderWidth / kProtocolWidth);
                y_ += static_cast<float>(frame.dy) * (renderHeight / kProtocolHeight);
            }

            wheel_ += static_cast<float>(frame.wheel);

            for (int i = 0; i < frame.buttonCount; ++i) {
                if (frame.buttons[i].button != 0) {
                    continue;
                }
                if (frame.buttons[i].action != 0) {
                    if (!prevLeftDown_) {
                        clickLatched_ = true;
                    }
                    prevLeftDown_ = true;
                } else {
                    prevLeftDown_ = false;
                }
            }
        }
        PushHostState(renderWidth, renderHeight);
        connected_ = true;
        nativeConnected_ = false;
        nativeLastActivityMs_ = 0;
    } else if (PollCoreWindowMouse(renderWidth, renderHeight) ||
               PollNativeGameInput(renderWidth, renderHeight) ||
               PollWin32Cursor(renderWidth, renderHeight)) {
        sawActivity = true;
        connected_ = true;
        nativeConnected_ = true;
        nativeLastActivityMs_ = GetTickCount();
    } else if (g_authWindow) {
        connected_ = true;
        nativeConnected_ = true;
        if (nativeLastActivityMs_ == 0) {
            nativeLastActivityMs_ = GetTickCount();
        }
    } else if (nativeConnected_ && nativeLastActivityMs_ != 0 &&
               (DWORD)(GetTickCount() - nativeLastActivityMs_) <= kLauncherMouseTimeoutMs) {
        connected_ = true;
    } else if (relayConnected) {
        connected_ = true;
    } else {
        connected_ = false;
        nativeConnected_ = false;
        haveNativeState_ = false;
        clickLatched_ = false;
        prevLeftDown_ = false;
        wheel_ = 0.0f;
    }

    ClampCursor(x_, y_, renderWidth, renderHeight);
    (void)sawActivity;
}

bool LauncherMouse::TakeClick() {
    if (clickLatched_) {
        clickLatched_ = false;
        return true;
    }
    return false;
}

float LauncherMouse::TakeWheel() {
    float value = wheel_;
    wheel_ = 0.0f;
    return value;
}
