// lwjgl2_uwp.cpp - LWJGL 2.9.4 JNI shim for Soar Client on Bandit UWP.
// Matches WindowsDisplay / PeerInfo / ContextImplementation signatures.
// Display: CoreWindow HWND + Mesa WGL via wglb. Mouse: GameInput -> WindowsMouse JNI.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <jni.h>
#include <roapi.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.applicationmodel.core.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.graphics.display.h>
#include <windows.ui.core.h>
#include <windows.ui.input.h>
#include <GameInput.h>
#include <atomic>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "../glfw_shim/wgl_backend.h"
#include "mouse_support_api.h"
#include "../oneclient_uwp/bandit_pad.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
using namespace ABI::Windows::ApplicationModel::Core;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;
using namespace ABI::Windows::Graphics::Display;
using namespace ABI::Windows::UI::Core;
using namespace ABI::Windows::UI::Input;
using namespace ABI::Windows::System;

MIDL_INTERFACE("45D64A29-A63B-4948-AE11-979AC0A4C806")
ICoreWindowInterop : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE get_WindowHandle(HWND* hwnd) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MessageHandled(unsigned char value) = 0;
};

namespace {

constexpr wchar_t kEGLNativeWindowTypeProperty[] = L"EGLNativeWindowTypeProperty";
constexpr wchar_t kEGLRenderSurfaceSizeProperty[] = L"EGLRenderSurfaceSizeProperty";
constexpr DWORD kMouseCompanionTimeoutMs = 3000;
constexpr int kCursorModeDisabled = 0x00034003;
constexpr size_t kPeerInfoBytes = 4200;
constexpr size_t kContextBytes = 8;
constexpr ULONGLONG kDisplayScaleCacheMs = 2000;

std::mutex g_mu;
HWND g_hwnd = nullptr;
HDC g_hdc = nullptr;
HGLRC g_hglrc = nullptr;
HMODULE g_selfModule = nullptr;
int g_width = 1920;
int g_height = 1080;
bool g_closeRequested = false;
bool g_created = false;
bool g_contextReady = false;
bool g_oneClientView = false;
double g_drawableScale = 1.0;
LARGE_INTEGER g_qpcFreq = {};
LARGE_INTEGER g_qpcStart = {};

std::atomic<bool> g_mouseGrabbed{false};
bool g_prevMouseGrabbed = false;
bool g_prevPadEscape = false;
bool g_coreCursorVisible = true;
int g_mouseX = 640;
int g_mouseY = 360;
int g_accumDx = 0;
int g_accumDy = 0;
int g_accumWheel = 0;
unsigned char g_buttons[5] = {};
unsigned char g_prevButtons[5] = {};

ComPtr<IGameInput> g_gameInput;
bool g_gameInputTried = false;
bool g_haveGameInputMouse = false;
GameInputMouseState g_lastGameInputMouse = {};
bool g_haveGameInputGamepad = false;
ComPtr<ICoreDispatcher> g_dispatcher;
ComPtr<ICoreWindow> g_coreWindow;
std::atomic<unsigned long long> g_presentedFrames{0};
bool g_nestedProcessEvents = false;
double g_viewScale = 1.0;

struct PendingKeyEvent {
    bool isChar = false;
    int virtKey = 0;
    int scanCode = 0;
    bool extended = false;
    unsigned char state = 0;
    bool repeat = false;
    int character = 0;
};
std::mutex g_keyMu;
std::deque<PendingKeyEvent> g_keyQueue;
unsigned char g_vkDown[256] = {};
unsigned char g_padOwnedKey[256] = {};
bool g_keyboardHooksInstalled = false;
EventRegistrationToken g_keyDownToken = {};
EventRegistrationToken g_keyUpToken = {};
EventRegistrationToken g_charToken = {};
EventRegistrationToken g_pointerMovedToken = {};
EventRegistrationToken g_pressToken{}, g_releaseToken{}, g_wheelToken{}, g_captureLostToken{};
struct NativePointer {
    Point position{};
    bool moved = false;
    unsigned buttons = 0, pressed = 0;
    int wheel = 0;
};
NativePointer g_pointer;
std::mutex g_pointerLock;
std::atomic<bool> g_warpPending{false};
Point g_warpTarget{};
BanditPad g_pad{};
unsigned char g_companionButtons[5] = {};

using CoreWindowKeyHandler =
    ABI::Windows::Foundation::__FITypedEventHandler_2_Windows__CUI__CCore__CCoreWindow_Windows__CUI__CCore__CKeyEventArgs_t;
using CoreWindowCharHandler =
    ABI::Windows::Foundation::__FITypedEventHandler_2_Windows__CUI__CCore__CCoreWindow_Windows__CUI__CCore__CCharacterReceivedEventArgs_t;
using CoreWindowPointerHandler =
    ABI::Windows::Foundation::__FITypedEventHandler_2_Windows__CUI__CCore__CCoreWindow_Windows__CUI__CCore__CPointerEventArgs_t;
ComPtr<CoreWindowKeyHandler> g_keyDownHandler;
ComPtr<CoreWindowKeyHandler> g_keyUpHandler;
ComPtr<CoreWindowCharHandler> g_charHandler;
ComPtr<CoreWindowPointerHandler> g_pointerMovedHandler;

typedef HDC (WINAPI* PFN_MesaGetDC)(HWND);
typedef BOOL (WINAPI* PFN_MesaSetPixelFormat)(HDC, int, const PIXELFORMATDESCRIPTOR*);
typedef SHORT (WINAPI* PFN_GetAsyncKeyState)(int);
typedef UINT (WINAPI* PFN_MapVirtualKeyW)(UINT, UINT);

PFN_MesaGetDC g_mesaGetDC = nullptr;
PFN_MesaSetPixelFormat g_mesaSetPF = nullptr;
PFN_GetAsyncKeyState g_getAsyncKeyState = nullptr;
PFN_MapVirtualKeyW g_mapVirtualKeyW = nullptr;
bool g_user32Tried = false;

void ShimLog(const char* msg) {
    OutputDebugStringA("[lwjgl2_uwp] ");
    OutputDebugStringA(msg);
    OutputDebugStringA("\n");
}

void ShimLogF(const char* fmt, ...) {
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    ShimLog(buf);
}

jobject MakeDisplayMode(JNIEnv* env, jint width, jint height, jint bpp, jint freq);

void ThrowLWJGL(JNIEnv* env, const char* msg) {
    if (!env) return;
    if (env->ExceptionCheck()) return;
    jclass cls = env->FindClass("org/lwjgl/LWJGLException");
    if (!cls) {
        env->ExceptionClear();
        return;
    }
    env->ThrowNew(cls, msg ? msg : "LWJGLException");
}

HMODULE LoadPackagedOrFile(const wchar_t* name) {
    HMODULE mod = LoadPackagedLibrary(name, 0);
    if (mod) return mod;
    return LoadLibraryExW(name, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}

bool EnsureMesaEntryPoints() {
    if (g_mesaGetDC) return true;
    if (!wglb::Load(LoadPackagedOrFile, ShimLog)) {
        ShimLog("wgl Load failed");
        return false;
    }
    HMODULE gallium = LoadPackagedOrFile(L"libgallium_wgl.dll");
    if (!gallium) {
        ShimLog("libgallium_wgl.dll missing after Load");
        return false;
    }
    g_mesaGetDC = reinterpret_cast<PFN_MesaGetDC>(::GetProcAddress(gallium, "GetDC"));
    g_mesaSetPF = reinterpret_cast<PFN_MesaSetPixelFormat>(::GetProcAddress(gallium, "SetPixelFormat"));
    if (!g_mesaGetDC) {
        ShimLog("mesa GetDC missing");
        return false;
    }
    return true;
}

double QueryRawPixelsPerViewPixel() {
    static double cached = 1.0;
    static ULONGLONG lastQuery = 0;
    const ULONGLONG now = GetTickCount64();
    if (lastQuery != 0 && (now - lastQuery) < kDisplayScaleCacheMs) {
        return cached;
    }
    lastQuery = now;
    cached = 1.0;

    wchar_t envScale[32] = {};
    const DWORD envLen = GetEnvironmentVariableW(
        L"MC_RAW_PIXELS_PER_VIEW_PIXEL",
        envScale,
        static_cast<DWORD>(sizeof(envScale) / sizeof(envScale[0])));
    if (envLen > 0 && envLen < static_cast<DWORD>(sizeof(envScale) / sizeof(envScale[0]))) {
        wchar_t* end = nullptr;
        const double value = wcstod(envScale, &end);
        if (value >= 0.5 && value <= 8.0) {
            cached = value;
            return cached;
        }
    }

    ComPtr<IDisplayInformationStatics> displayStatics;
    HRESULT hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_Graphics_Display_DisplayInformation).Get(),
        &displayStatics);
    if (FAILED(hr) || !displayStatics) {
        return cached;
    }

    ComPtr<IDisplayInformation> displayInfo;
    hr = displayStatics->GetForCurrentView(displayInfo.GetAddressOf());
    if (FAILED(hr) || !displayInfo) {
        return cached;
    }

    ComPtr<IDisplayInformation2> displayInfo2;
    if (SUCCEEDED(displayInfo.As(&displayInfo2)) && displayInfo2) {
        DOUBLE raw = 1.0;
        if (SUCCEEDED(displayInfo2->get_RawPixelsPerViewPixel(&raw)) && raw > 0.0) {
            cached = raw;
            return cached;
        }
    }

    FLOAT logicalDpi = 96.0f;
    if (SUCCEEDED(displayInfo->get_LogicalDpi(&logicalDpi)) && logicalDpi > 0.0f) {
        cached = logicalDpi / 96.0;
    }
    return cached;
}

// Keep full 1080p. Only clamp above that (4K Series X) — 1.8/Mesa cannot do native 4K
// like Sodium 1.20. Override with MC_SOAR_MAX_WIDTH/HEIGHT; set either to 0 for uncapped.
void CapSoarClientResolution(int& w, int& h) {
    int maxW = 1920;
    int maxH = 1080;
    wchar_t buf[32] = {};
    DWORD n = GetEnvironmentVariableW(L"MC_SOAR_MAX_WIDTH", buf, 32);
    if (n > 0 && n < 32) {
        const int v = _wtoi(buf);
        if (v == 0) return;
        if (v >= 640 && v <= 3840) maxW = v;
    }
    n = GetEnvironmentVariableW(L"MC_SOAR_MAX_HEIGHT", buf, 32);
    if (n > 0 && n < 32) {
        const int v = _wtoi(buf);
        if (v == 0) return;
        if (v >= 360 && v <= 2160) maxH = v;
    }
    if (w <= maxW && h <= maxH) return;
    const double sx = static_cast<double>(maxW) / static_cast<double>(w);
    const double sy = static_cast<double>(maxH) / static_cast<double>(h);
    const double s = sx < sy ? sx : sy;
    w = static_cast<int>(w * s + 0.5);
    h = static_cast<int>(h * s + 0.5);
    if (w < 640) w = 640;
    if (h < 360) h = 360;
    w &= ~1;
    h &= ~1;
}

void SyncSurfaceFromWindow(ICoreWindow* window) {
    if (!window) return;
    Rect bounds = {};
    if (FAILED(window->get_Bounds(&bounds)) || bounds.Width <= 0.0f || bounds.Height <= 0.0f) {
        return;
    }
    // Mesa may use a 1280x720 drawable even when the Xbox UI scale reports 150%.
    const double scale = g_oneClientView ? g_drawableScale : QueryRawPixelsPerViewPixel();
    g_viewScale = scale > 0.0 ? scale : 1.0;
    int bw = static_cast<int>(bounds.Width * g_viewScale + 0.5);
    int bh = static_cast<int>(bounds.Height * g_viewScale + 0.5);
    if (bw <= 0 || bh <= 0) return;
    const int nativeW = bw;
    const int nativeH = bh;
    if (!g_oneClientView) CapSoarClientResolution(bw, bh);
    if (bw != g_width || bh != g_height) {
        ShimLogF("CoreWindow surface %dx%d (native %dx%d bounds %.1fx%.1f scale=%.3f was %dx%d)",
            bw, bh, nativeW, nativeH, bounds.Width, bounds.Height, g_viewScale, g_width, g_height);
        g_width = bw;
        g_height = bh;
    }
}

void PublishRenderSurfaceSize(ICoreWindow* window) {
    if (!window || g_width <= 0 || g_height <= 0) return;

    ComPtr<ICoreApplication> coreApp;
    HRESULT hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_ApplicationModel_Core_CoreApplication).Get(),
        &coreApp);
    if (FAILED(hr) || !coreApp) return;

    ComPtr<IPropertySet> props;
    if (FAILED(coreApp->get_Properties(props.GetAddressOf())) || !props) return;

    ComPtr<IMap<HSTRING, IInspectable*>> propMap;
    if (FAILED(props.As(&propMap)) || !propMap) return;

    ComPtr<IPropertyValueStatics> valueStatics;
    hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_Foundation_PropertyValue).Get(),
        &valueStatics);
    if (FAILED(hr) || !valueStatics) return;

    Size size = {};
    size.Width = static_cast<FLOAT>(g_width);
    size.Height = static_cast<FLOAT>(g_height);
    ComPtr<IInspectable> sizeInspectable;
    if (FAILED(valueStatics->CreateSize(size, sizeInspectable.GetAddressOf())) || !sizeInspectable) {
        return;
    }

    boolean replaced = false;
    propMap->Insert(HStringReference(kEGLRenderSurfaceSizeProperty).Get(), sizeInspectable.Get(), &replaced);
}

jclass FindMinecraftClass(JNIEnv* env) {
    if (!env) return nullptr;

    // Prefer the thread context loader (LaunchWrapper) — FindClass from LWJGL natives
    // often cannot see net.minecraft.* on the app classloader alone.
    jclass threadCls = env->FindClass("java/lang/Thread");
    if (threadCls) {
        jmethodID current = env->GetStaticMethodID(threadCls, "currentThread", "()Ljava/lang/Thread;");
        jmethodID getCtx = env->GetMethodID(threadCls, "getContextClassLoader", "()Ljava/lang/ClassLoader;");
        if (current && getCtx) {
            jobject thread = env->CallStaticObjectMethod(threadCls, current);
            if (thread && !env->ExceptionCheck()) {
                jobject cl = env->CallObjectMethod(thread, getCtx);
                if (cl && !env->ExceptionCheck()) {
                    jclass clCls = env->FindClass("java/lang/ClassLoader");
                    jmethodID loadClass = clCls
                        ? env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
                        : nullptr;
                    if (loadClass) {
                        jstring name = env->NewStringUTF("net.minecraft.client.Minecraft");
                        jobject clsObj = env->CallObjectMethod(cl, loadClass, name);
                        if (name) env->DeleteLocalRef(name);
                        if (clsObj && !env->ExceptionCheck()) {
                            return static_cast<jclass>(clsObj);
                        }
                        env->ExceptionClear();
                    } else {
                        env->ExceptionClear();
                    }
                } else {
                    env->ExceptionClear();
                }
            } else {
                env->ExceptionClear();
            }
        } else {
            env->ExceptionClear();
        }
    } else {
        env->ExceptionClear();
    }

    jclass direct = env->FindClass("net/minecraft/client/Minecraft");
    if (!direct) env->ExceptionClear();
    return direct;
}

void ForceMinecraftClientSize(JNIEnv* env) {
    if (!env || g_width <= 0 || g_height <= 0) return;

    // Include Calamus Gen 2 names for OneClient alongside the Soar mappings.
    // Soar splash / ScaledResolution / NanoVG all read Minecraft.displayWidth/Height,
    // NOT Display.getWidth(). Runtime may be MCP, SRG, or Notch names.
    jclass mcCls = FindMinecraftClass(env);
    if (!mcCls) {
        static bool loggedMissingCls = false;
        if (!loggedMissingCls) {
            ShimLog("ForceMinecraftClientSize: Minecraft class not found");
            loggedMissingCls = true;
        }
        return;
    }

    jmethodID getMc = nullptr;
    const char* getMcNames[] = { "m_20213497", "getMinecraft", "func_71410_x", "A", nullptr };
    for (int i = 0; getMcNames[i]; ++i) {
        getMc = env->GetStaticMethodID(mcCls, getMcNames[i], "()Lnet/minecraft/client/Minecraft;");
        if (getMc) break;
        env->ExceptionClear();
    }
    if (!getMc) return;

    jobject mc = env->CallStaticObjectMethod(mcCls, getMc);
    if (!mc || env->ExceptionCheck()) {
        env->ExceptionClear();
        return;
    }

    auto findIntField = [&](const char* const* names) -> jfieldID {
        for (int i = 0; names[i]; ++i) {
            jfieldID fid = env->GetFieldID(mcCls, names[i], "I");
            if (fid) return fid;
            env->ExceptionClear();
        }
        return nullptr;
    };
    auto setIntFieldId = [&](jfieldID fid, jint value) {
        if (!fid) return false;
        env->SetIntField(mc, fid, value);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            return false;
        }
        return true;
    };

    // 1.8.9: MCP displayWidth/Height, SRG field_71443_c/field_71440_d, Notch often d/e.
    const char* widthNames[] = { "f_31800787", "displayWidth", "field_71443_c", "d", nullptr };
    const char* heightNames[] = { "f_74192110", "displayHeight", "field_71440_d", "e", nullptr };
    const char* tempWNames[] = { "f_34177036", "tempDisplayWidth", "field_71436_X", nullptr };
    const char* tempHNames[] = { "f_35066023", "tempDisplayHeight", "field_71435_Y", nullptr };
    jfieldID widthField = findIntField(widthNames);
    jfieldID heightField = findIntField(heightNames);
    jfieldID tempWField = findIntField(tempWNames);
    jfieldID tempHField = findIntField(tempHNames);

    static int lastMcW = 0;
    static int lastMcH = 0;
    const bool sizeChanged = (lastMcW != g_width || lastMcH != g_height);

    const bool wOk = setIntFieldId(widthField, g_width);
    const bool hOk = setIntFieldId(heightField, g_height);
    setIntFieldId(tempWField, g_width);
    setIntFieldId(tempHField, g_height);

    if (!wOk || !hOk) {
        static bool loggedMissing = false;
        if (!loggedMissing) {
            ShimLog("ForceMinecraftClientSize: displayWidth/Height fields not found (mapping mismatch)");
            loggedMissing = true;
        }
        return;
    }

    // resize() rebuilds the main FBO — only when the surface size actually changes.
    if (sizeChanged) {
        jfieldID fbField = nullptr;
        const char* fbNames[] = { "framebufferMc", "field_147124_at", "framebuffer", nullptr };
        if (g_oneClientView) {
            fbField = env->GetFieldID(mcCls, "f_14235564", "Lnet/minecraft/unmapped/C_06196994;");
            if (!fbField) env->ExceptionClear();
        }
        for (int i = 0; !fbField && fbNames[i]; ++i) {
            fbField = env->GetFieldID(mcCls, fbNames[i], "Lnet/minecraft/client/shader/Framebuffer;");
            if (fbField) break;
            env->ExceptionClear();
            // Notch/SRG inner name may differ — try without signature retry via FindClass path.
            fbField = env->GetFieldID(mcCls, fbNames[i], "Lave;"); // 1.8.9 notch Framebuffer=ave
            if (fbField) break;
            env->ExceptionClear();
            fbField = env->GetFieldID(mcCls, fbNames[i], "Lnet/minecraft/client/shader/Framebuffer;");
            if (fbField) break;
            env->ExceptionClear();
        }

        jobject fb = nullptr;
        if (fbField) {
            fb = env->GetObjectField(mc, fbField);
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                fb = nullptr;
            }
        }

        if (fb) {
            jmethodID resize = nullptr;
            const char* resizeNames[] = { "m_60801884", "resize", "func_71370_a", "a", nullptr };
            for (int i = 0; resizeNames[i]; ++i) {
                resize = env->GetMethodID(mcCls, resizeNames[i], "(II)V");
                if (resize) break;
                env->ExceptionClear();
            }
            if (resize) {
                env->CallVoidMethod(mc, resize, g_width, g_height);
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
        }
    }

    if (sizeChanged) {
        ShimLogF("ForceMinecraftClientSize -> %dx%d", g_width, g_height);
        lastMcW = g_width;
        lastMcH = g_height;
    }
}

void ForceJavaDisplaySize(JNIEnv* env) {
    if (!env || g_width <= 0 || g_height <= 0) return;

    jclass displayCls = env->FindClass("org/lwjgl/opengl/Display");
    if (!displayCls) {
        env->ExceptionClear();
        return;
    }

    jobject mode = MakeDisplayMode(env, g_width, g_height, 32, 60);
    if (!mode) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }

    auto setObject = [&](const char* name, const char* sig, jobject value) {
        jfieldID fid = env->GetStaticFieldID(displayCls, name, sig);
        if (!fid) {
            env->ExceptionClear();
            return;
        }
        env->SetStaticObjectField(displayCls, fid, value);
        if (env->ExceptionCheck()) env->ExceptionClear();
    };
    auto setInt = [&](const char* name, jint value) {
        jfieldID fid = env->GetStaticFieldID(displayCls, name, "I");
        if (!fid) {
            env->ExceptionClear();
            return;
        }
        env->SetStaticIntField(displayCls, fid, value);
        if (env->ExceptionCheck()) env->ExceptionClear();
    };
    auto setBool = [&](const char* name, jboolean value) {
        jfieldID fid = env->GetStaticFieldID(displayCls, name, "Z");
        if (!fid) {
            env->ExceptionClear();
            return;
        }
        env->SetStaticBooleanField(displayCls, fid, value);
        if (env->ExceptionCheck()) env->ExceptionClear();
    };

    // Keep Display windowed-capable path alive so Minecraft.wasResized can sync later.
    setObject("current_mode", "Lorg/lwjgl/opengl/DisplayMode;", mode);
    setInt("width", g_width);
    setInt("height", g_height);

    static int lastForcedW = 0;
    static int lastForcedH = 0;
    if (lastForcedW != g_width || lastForcedH != g_height) {
        // initial_mode is final; set once when size first resolves.
        setObject("initial_mode", "Lorg/lwjgl/opengl/DisplayMode;", mode);
        setBool("window_resized", JNI_TRUE);
        ShimLogF("ForceJavaDisplaySize -> %dx%d", g_width, g_height);
        lastForcedW = g_width;
        lastForcedH = g_height;
    }

    ForceMinecraftClientSize(env);
}

void ForceClientSurfaceSize(JNIEnv* env) {
    ForceJavaDisplaySize(env);
}

bool InstallInputHooks(ICoreWindow* window);

HWND ResolveCoreWindowHwnd() {
    // Hot path: nUpdate hits this every frame. Cache CoreWindow/HWND and only
    // re-sync surface size ~4 Hz so COM lookups are not on the render critical path.
    static HWND s_cachedHwnd = nullptr;
    static ULONGLONG s_lastFullResolveMs = 0;
    static ULONGLONG s_lastSurfaceSyncMs = 0;
    static bool s_loggedHwnd = false;
    const ULONGLONG now = GetTickCount64();

    if (s_cachedHwnd && g_coreWindow && g_dispatcher && (now - s_lastFullResolveMs) < 2000) {
        if ((now - s_lastSurfaceSyncMs) >= 250) {
            const int prevW = g_width;
            const int prevH = g_height;
            SyncSurfaceFromWindow(g_coreWindow.Get());
            if (g_width != prevW || g_height != prevH) {
                PublishRenderSurfaceSize(g_coreWindow.Get());
            }
            s_lastSurfaceSyncMs = now;
        }
        return s_cachedHwnd;
    }

    ComPtr<ICoreWindow> window;

    // Preferred: CoreApplication property published by Bandit SetWindow / launch.
    ComPtr<ICoreApplication> coreApp;
    HRESULT hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_ApplicationModel_Core_CoreApplication).Get(),
        &coreApp);
    if (SUCCEEDED(hr) && coreApp) {
        ComPtr<IPropertySet> props;
        if (SUCCEEDED(coreApp->get_Properties(props.GetAddressOf())) && props) {
            ComPtr<IMap<HSTRING, IInspectable*>> propMap;
            if (SUCCEEDED(props.As(&propMap)) && propMap) {
                boolean hasKey = false;
                propMap->HasKey(HStringReference(kEGLNativeWindowTypeProperty).Get(), &hasKey);
                if (hasKey) {
                    ComPtr<IInspectable> value;
                    if (SUCCEEDED(propMap->Lookup(
                            HStringReference(kEGLNativeWindowTypeProperty).Get(),
                            value.GetAddressOf())) &&
                        value) {
                        value.As(&window);
                    }
                }
            }
        }
    }

    // Fallback: UI thread CoreWindow (may be null on the Minecraft client thread).
    if (!window) {
        ComPtr<ICoreWindowStatic> coreWindowStatic;
        hr = GetActivationFactory(
            HStringReference(RuntimeClass_Windows_UI_Core_CoreWindow).Get(),
            &coreWindowStatic);
        if (SUCCEEDED(hr) && coreWindowStatic) {
            coreWindowStatic->GetForCurrentThread(window.GetAddressOf());
        }
    }

    if (!window) {
        ShimLog("ResolveCoreWindowHwnd: no ICoreWindow (property + GetForCurrentThread)");
        return nullptr;
    }

    g_coreWindow = window;
    if (!g_dispatcher) {
        window->get_Dispatcher(g_dispatcher.GetAddressOf());
    }

    // Mesa presents a raw-pixel surface; Java DisplayMode must match or Soar draws
    // into a small bottom-left viewport on a larger swapchain.
    SyncSurfaceFromWindow(window.Get());
    PublishRenderSurfaceSize(window.Get());
    InstallInputHooks(window.Get());
    s_lastSurfaceSyncMs = now;
    s_lastFullResolveMs = now;

    // Real Win32 HWND via interop (often E_NOINTERFACE / E_NOTIMPL on Xbox UWP).
    HWND hwnd = nullptr;
    ComPtr<ICoreWindowInterop> interop;
    if (SUCCEEDED(window.As(&interop)) && interop) {
        interop->get_WindowHandle(&hwnd);
    }

    // Mesa UWP GetDC expects the CoreWindow ABI pointer cast as HWND — same as glfw_uwp.
    if (!hwnd) {
        hwnd = reinterpret_cast<HWND>(window.Get());
        if (!s_loggedHwnd) {
            s_loggedHwnd = true;
            ShimLogF("ResolveCoreWindowHwnd: using CoreWindow* as HWND %p", (void*)hwnd);
        }
    } else if (!s_loggedHwnd) {
        s_loggedHwnd = true;
        ShimLogF("ResolveCoreWindowHwnd: interop HWND %p", (void*)hwnd);
    }
    s_cachedHwnd = hwnd;
    return hwnd;
}

bool EnsureWindowAndContext() {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_contextReady && g_hwnd && wglb::Active()) return true;

    if (!g_hwnd) {
        g_hwnd = ResolveCoreWindowHwnd();
    }
    if (!g_hwnd) {
        ShimLog("CoreWindow HWND missing; Bandit must publish EGLNativeWindowTypeProperty");
        return false;
    }

    if (g_width <= 0) g_width = 1920;
    if (g_height <= 0) g_height = 1080;

    if (!EnsureMesaEntryPoints()) return false;

    if (!wglb::Active()) {
        if (!wglb::CreateContext(g_hwnd)) {
            ShimLog("wgl CreateContext failed");
            return false;
        }
    }

    g_hdc = wglb::s_dc;
    g_hglrc = wglb::s_ctx;
    g_contextReady = true;
    g_created = true;
    ShimLog("Display context ready");
    return true;
}

jlong JniTimeNanos() {
    if (g_qpcFreq.QuadPart == 0) {
        QueryPerformanceFrequency(&g_qpcFreq);
        QueryPerformanceCounter(&g_qpcStart);
    }
    LARGE_INTEGER now = {};
    QueryPerformanceCounter(&now);
    const double seconds = double(now.QuadPart - g_qpcStart.QuadPart) / double(g_qpcFreq.QuadPart);
    return static_cast<jlong>(seconds * 1000000000.0);
}

void* DirectPtr(JNIEnv* env, jobject buffer) {
    if (!env || !buffer) return nullptr;
    return env->GetDirectBufferAddress(buffer);
}

jlong ReadLongAt(JNIEnv* env, jobject buffer, size_t offset) {
    auto* base = static_cast<unsigned char*>(DirectPtr(env, buffer));
    if (!base) return 0;
    jlong value = 0;
    std::memcpy(&value, base + offset, sizeof(jlong));
    return value;
}

void WriteLongAt(JNIEnv* env, jobject buffer, size_t offset, jlong value) {
    auto* base = static_cast<unsigned char*>(DirectPtr(env, buffer));
    if (!base) return;
    std::memcpy(base + offset, &value, sizeof(jlong));
}

void WriteIntBuffer4(JNIEnv* env, jobject rectBuffer, jint a, jint b, jint c, jint d) {
    if (!env || !rectBuffer) return;
    auto* ints = static_cast<jint*>(DirectPtr(env, rectBuffer));
    if (!ints) {
        // Fallback for heap IntBuffer via put(index, value)
        jclass bufferClass = env->GetObjectClass(rectBuffer);
        jmethodID put = env->GetMethodID(bufferClass, "put", "(II)Ljava/nio/IntBuffer;");
        jmethodID position = env->GetMethodID(bufferClass, "position", "()I");
        if (!put || !position) {
            env->ExceptionClear();
            return;
        }
        const jint pos = env->CallIntMethod(rectBuffer, position);
        env->CallObjectMethod(rectBuffer, put, pos + 0, a);
        env->CallObjectMethod(rectBuffer, put, pos + 1, b);
        env->CallObjectMethod(rectBuffer, put, pos + 2, c);
        env->CallObjectMethod(rectBuffer, put, pos + 3, d);
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    ints[0] = a;
    ints[1] = b;
    ints[2] = c;
    ints[3] = d;
}

jobject NewOwnedDirectBuffer(JNIEnv* env, size_t bytes) {
    void* mem = _aligned_malloc(bytes, 16);
    if (!mem) {
        ThrowLWJGL(env, "Out of memory allocating native buffer");
        return nullptr;
    }
    std::memset(mem, 0, bytes);
    jobject buf = env->NewDirectByteBuffer(mem, static_cast<jlong>(bytes));
    if (!buf) {
        _aligned_free(mem);
        ThrowLWJGL(env, "NewDirectByteBuffer failed");
        return nullptr;
    }
    return buf;
}

jobject MakeDisplayMode(JNIEnv* env, jint width, jint height, jint bpp, jint freq) {
    jclass cls = env->FindClass("org/lwjgl/opengl/DisplayMode");
    if (!cls) {
        env->ExceptionClear();
        ThrowLWJGL(env, "DisplayMode class missing");
        return nullptr;
    }
    jmethodID ctor = env->GetMethodID(cls, "<init>", "(IIII)V");
    if (!ctor) {
        env->ExceptionClear();
        ThrowLWJGL(env, "DisplayMode.<init>(IIII) missing");
        return nullptr;
    }
    return env->NewObject(cls, ctor, width, height, bpp, freq);
}

bool EnsureGameInput() {
    if (g_gameInput) return true;
    if (g_gameInputTried) return false;
    g_gameInputTried = true;
    if (FAILED(GameInputCreate(g_gameInput.GetAddressOf())) || !g_gameInput) {
        g_gameInput.Reset();
        ShimLog("GameInputCreate failed");
        return false;
    }
    g_gameInput->SetFocusPolicy(GameInputDefaultFocusPolicy);
    ShimLog("GameInput ready");
    return true;
}

bool MouseCompanionActive() {
    const unsigned int last = MouseSupport_LastActivityTickMs();
    if (last == 0) return false;
    return (DWORD)(GetTickCount() - (DWORD)last) <= kMouseCompanionTimeoutMs;
}

void PushMouseHostState() {
    MouseSupportHostState state = {};
    state.windowWidth = g_width > 0 ? g_width : 1280;
    state.windowHeight = g_height > 0 ? g_height : 720;
    state.menuWidth = state.windowWidth;
    state.menuHeight = state.windowHeight;
    state.cursorMode = g_mouseGrabbed ? kCursorModeDisabled : 0x00034001;
    state.menuCursorX = static_cast<double>(g_mouseX);
    state.menuCursorY = static_cast<double>(g_mouseY);
    MouseSupport_SetHostState(&state);
}

// Match glfw_uwp: nullptr pointer cursor = hidden (modern MC gameplay).
// MUST run on the CoreWindow dispatcher thread — off-thread put_PointerCursor
// intermittently crashes when opening GUIs (grab transitions).
void ApplyPointerCursorNow(bool visible) {
    if (!g_coreWindow) return;

    if (!visible) {
        HRESULT hr = g_coreWindow->put_PointerCursor(nullptr);
        if (SUCCEEDED(hr)) {
            g_coreCursorVisible = false;
            return;
        }
        static unsigned failLog;
        if (failLog < 6) {
            ++failLog;
            ShimLogF("put_PointerCursor(null) failed hr=0x%08X", static_cast<unsigned>(hr));
        }
        return;
    }

    ComPtr<ICoreCursorFactory> factory;
    HRESULT hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_UI_Core_CoreCursor).Get(),
        factory.GetAddressOf());
    if (FAILED(hr) || !factory) return;

    ComPtr<ICoreCursor> cursor;
    hr = factory->CreateCursor(CoreCursorType_Arrow, 0, cursor.GetAddressOf());
    if (FAILED(hr) || !cursor) return;

    hr = g_coreWindow->put_PointerCursor(cursor.Get());
    if (FAILED(hr)) return;
    g_coreCursorVisible = true;
}

bool EnsureCoreWindowPointerCursor(bool visible) {
    if (!g_coreWindow) return false;
    if (!g_dispatcher) {
        g_coreWindow->get_Dispatcher(g_dispatcher.GetAddressOf());
    }

    boolean hasAccess = false;
    if (g_dispatcher &&
        SUCCEEDED(g_dispatcher->get_HasThreadAccess(&hasAccess)) &&
        hasAccess) {
        ApplyPointerCursorNow(visible);
        return !visible ? !g_coreCursorVisible : g_coreCursorVisible;
    }

    // Minecraft client thread: marshal to UI dispatcher. Never call CoreWindow
    // cursor APIs directly here — that was crashing on GUI open/close.
    if (!g_dispatcher) return false;

    const boolean show = visible ? TRUE : FALSE;
    ComPtr<IAsyncAction> async;
    HRESULT hr = g_dispatcher->RunAsync(
        CoreDispatcherPriority_Normal,
        Callback<IDispatchedHandler>([show]() -> HRESULT {
            ApplyPointerCursorNow(show != FALSE);
            return S_OK;
        }).Get(),
        async.GetAddressOf());
    if (FAILED(hr)) {
        static unsigned failLog;
        if (failLog < 6) {
            ++failLog;
            ShimLogF("PointerCursor RunAsync failed hr=0x%08X", static_cast<unsigned>(hr));
        }
        return false;
    }
    // Optimistic flag; UI thread applies the real cursor shortly.
    g_coreCursorVisible = visible;
    return true;
}

void MoveNativePointer() {
    if (!g_coreWindow || !g_dispatcher || g_mouseGrabbed || MouseCompanionActive()) return;
    const double scale = g_viewScale > 0 ? g_viewScale : 1;
    {
        std::lock_guard<std::mutex> lock(g_pointerLock);
        g_warpTarget.X = static_cast<float>(g_mouseX / scale);
        g_warpTarget.Y = static_cast<float>(g_mouseY / scale);
    }
    // Keep at most one dispatcher request in flight, even at high frame rates.
    if (g_warpPending.exchange(true)) return;
    auto move = []() -> HRESULT {
        Point target;
        {
            std::lock_guard<std::mutex> lock(g_pointerLock);
            target = g_warpTarget;
            g_warpPending = false;
        }
        if (g_mouseGrabbed || !g_coreWindow || MouseCompanionActive()) return S_OK;
        ComPtr<ICoreWindow2> window;
        HRESULT hr = g_coreWindow.As(&window);
        if (SUCCEEDED(hr) && window) hr = window->put_PointerPosition(target);
        static bool logged = false;
        if (!logged) {
            ShimLogF("OneClient native cursor position hr=0x%08X", static_cast<unsigned>(hr));
            logged = true;
        }
        return S_OK;
    };
    boolean access = false;
    if (SUCCEEDED(g_dispatcher->get_HasThreadAccess(&access)) && access) {
        move();
    } else {
        ComPtr<IAsyncAction> task;
        if (FAILED(g_dispatcher->RunAsync(CoreDispatcherPriority_Normal,
            Callback<IDispatchedHandler>(move).Get(), task.GetAddressOf()))) g_warpPending = false;
    }
}

void ApplyGrabCursorMode() {
    if (g_oneClientView) {
        std::lock_guard<std::mutex> lock(g_pointerLock);
        g_pointer = {};
    }
    const bool show = !g_mouseGrabbed;
    EnsureCoreWindowPointerCursor(show);
    if (g_oneClientView && show) MoveNativePointer();
    MouseSupport_UpdateOverlay(
        static_cast<double>(g_mouseX),
        static_cast<double>(g_mouseY),
        show ? 1 : 0);
    PushMouseHostState();
    if (g_mouseGrabbed) {
        // Pin virtual cursor at center so look deltas stay relative-only.
        if (g_width > 0) g_mouseX = g_width / 2;
        if (g_height > 0) g_mouseY = g_height / 2;
        g_accumDx = 0;
        g_accumDy = 0;
    }
}

void ClampMenuCursor() {
    if (g_mouseGrabbed) return;
    if (g_width > 0) {
        if (g_mouseX < 0) g_mouseX = 0;
        if (g_mouseX >= g_width) g_mouseX = g_width - 1;
    }
    if (g_height > 0) {
        if (g_mouseY < 0) g_mouseY = 0;
        if (g_mouseY >= g_height) g_mouseY = g_height - 1;
    }
}

// g_mouseX/Y are top-left raw pixels (Windows / GameInput / host overlay).
// LWJGL Mouse.getY origin is bottom-left — WindowsDisplay.transformY does height-1-y.
int ToLwjglMouseY(int screenY) {
    const int h = g_height > 0 ? g_height : 1080;
    if (screenY < 0) screenY = 0;
    if (screenY >= h) screenY = h - 1;
    return (h - 1) - screenY;
}

int DipToRaw(float dip) {
    const double scale = g_viewScale > 0.0 ? g_viewScale : 1.0;
    return static_cast<int>(dip * scale + (dip >= 0.0f ? 0.5 : -0.5));
}

jlong MouseEventMillis() {
    return static_cast<jlong>(GetTickCount64());
}

void QueueKeyEvent(const PendingKeyEvent& ev) {
    std::lock_guard<std::mutex> lock(g_keyMu);
    if (g_keyQueue.size() > 256) g_keyQueue.pop_front();
    g_keyQueue.push_back(ev);
}

void QueueVirtualKey(int virtKey, int scanCode, bool extended, bool down, bool repeat) {
    if (virtKey <= 0 || virtKey >= 256) return;
    // Skip pure gamepad virtual keys — we map those to mouse / WASD ourselves.
    if (virtKey >= 0xC3 && virtKey <= 0xDA) return;
    PendingKeyEvent ev;
    ev.virtKey = virtKey;
    ev.scanCode = scanCode;
    ev.extended = extended;
    ev.state = down ? 1 : 0;
    ev.repeat = repeat;
    QueueKeyEvent(ev);
    g_vkDown[virtKey] = down ? 1 : 0;
    // Physical / explicit events own the key — gamepad must not auto-release them.
    if (!down) g_padOwnedKey[virtKey] = 0;
}

void SetVirtualKeyLevel(int virtKey, int scanCode, bool extended, bool down) {
    if (virtKey <= 0 || virtKey >= 256) return;
    if ((g_vkDown[virtKey] != 0) == down) return;
    QueueVirtualKey(virtKey, scanCode, extended, down, false);
}

// Gamepad-driven keys only. Never force-up a key the player is holding on the keyboard.
void SetPadVirtualKey(int virtKey, int scanCode, bool extended, bool wantDown) {
    if (virtKey <= 0 || virtKey >= 256) return;
    if (wantDown) {
        if (g_vkDown[virtKey]) {
            // Already down (keyboard or prior pad). Only claim ownership if we set it.
            return;
        }
        g_padOwnedKey[virtKey] = 1;
        SetVirtualKeyLevel(virtKey, scanCode, extended, true);
        return;
    }
    if (g_padOwnedKey[virtKey]) {
        g_padOwnedKey[virtKey] = 0;
        SetVirtualKeyLevel(virtKey, scanCode, extended, false);
    }
}

void ReleasePadOwnedKeys() {
    for (int vk = 1; vk < 256; ++vk) {
        if (!g_padOwnedKey[vk]) continue;
        g_padOwnedKey[vk] = 0;
        SetVirtualKeyLevel(vk, 0, false, false);
    }
}

void ReleaseGameplayKeys() {
    // Only release keys the gamepad latched — never clobber the real keyboard.
    SetPadVirtualKey('W', 0x11, false, false);
    SetPadVirtualKey('S', 0x1F, false, false);
    SetPadVirtualKey('A', 0x1E, false, false);
    SetPadVirtualKey('D', 0x20, false, false);
    SetPadVirtualKey(0x20 /*VK_SPACE*/, 0x39, false, false);
    SetPadVirtualKey(0x0D /*VK_RETURN*/, 0x1C, true, false);
    SetPadVirtualKey('E', 0x12, false, false);
    SetPadVirtualKey(0x10 /*VK_SHIFT*/, 0x2A, false, false);
}

void ReleaseEscapeKey() {
    if (g_padOwnedKey[0x1B]) {
        g_padOwnedKey[0x1B] = 0;
    }
    SetVirtualKeyLevel(0x1B /*VK_ESCAPE*/, 0x01, false, false);
}

// LWJGL WindowsDisplay.isActive() == isFocused, but UWP never delivers WM_ACTIVATE
// through setWindowProc (stub). Without this, Minecraft.setIngameFocus() is a no-op
// and "Back to Game" closes the GUI without restoring mouse grab / inGameHasFocus.
void EnsureDisplayFocused(JNIEnv* env) {
    if (!env) return;
    jclass displayClass = env->FindClass("org/lwjgl/opengl/Display");
    if (!displayClass) {
        env->ExceptionClear();
        return;
    }
    jmethodID getImpl = env->GetStaticMethodID(
        displayClass, "getImplementation", "()Lorg/lwjgl/opengl/DisplayImplementation;");
    if (!getImpl) {
        env->ExceptionClear();
        return;
    }
    jobject impl = env->CallStaticObjectMethod(displayClass, getImpl);
    if (!impl || env->ExceptionCheck()) {
        env->ExceptionClear();
        return;
    }
    jclass implClass = env->GetObjectClass(impl);
    jfieldID focusedField = env->GetFieldID(implClass, "isFocused", "Z");
    if (!focusedField) {
        env->ExceptionClear();
        return;
    }
    if (env->GetBooleanField(impl, focusedField) == JNI_FALSE) {
        env->SetBooleanField(impl, focusedField, JNI_TRUE);
        static bool logged;
        if (!logged) {
            logged = true;
            ShimLog("Forced WindowsDisplay.isFocused=true (UWP has no WM_ACTIVATE)");
        }
    }
    jfieldID minimizedField = env->GetFieldID(implClass, "isMinimized", "Z");
    if (minimizedField) {
        if (env->GetBooleanField(impl, minimizedField) == JNI_TRUE) {
            env->SetBooleanField(impl, minimizedField, JNI_FALSE);
        }
    } else {
        env->ExceptionClear();
    }
}

void QueueChar(int codepoint, bool repeat) {
    if (codepoint <= 0) return;
    PendingKeyEvent ev;
    ev.isChar = true;
    ev.character = codepoint;
    ev.repeat = repeat;
    QueueKeyEvent(ev);
}

void ApplyAbsolute(int x, int y);

static bool ServerKeyboardCaptures(int vk = 0) {
    if (!g_oneClientView) return false;
    using Capture = int (*)(int);
    static Capture capture = nullptr;
    if (!capture) {
        HMODULE glfw = GetModuleHandleW(L"glfw.dll");
        if (glfw) capture = reinterpret_cast<Capture>(GetProcAddress(glfw, "banditKeyboardCaptureKey"));
    }
    return capture && capture(vk);
}

bool InstallInputHooks(ICoreWindow* window) {
    if (!window) return false;
    if (g_keyboardHooksInstalled && g_coreWindow.Get() == window) return true;

    g_coreWindow = window;

    if (!g_keyDownHandler) {
        g_keyDownHandler = Callback<CoreWindowKeyHandler>(
            [](ICoreWindow*, IKeyEventArgs* args) -> HRESULT {
                if (!args) return S_OK;
                VirtualKey vk = VirtualKey_None;
                CorePhysicalKeyStatus status = {};
                args->get_VirtualKey(&vk);
                args->get_KeyStatus(&status);
                const int virt = static_cast<int>(vk);
                if (ServerKeyboardCaptures(virt)) return S_OK;
                if (virt > 0 && virt < 256) g_padOwnedKey[virt] = 0; // keyboard wins
                QueueVirtualKey(
                    virt,
                    static_cast<int>(status.ScanCode),
                    status.IsExtendedKey != 0,
                    true,
                    status.WasKeyDown != 0);
                return S_OK;
            });
        g_keyUpHandler = Callback<CoreWindowKeyHandler>(
            [](ICoreWindow*, IKeyEventArgs* args) -> HRESULT {
                if (!args) return S_OK;
                VirtualKey vk = VirtualKey_None;
                CorePhysicalKeyStatus status = {};
                args->get_VirtualKey(&vk);
                args->get_KeyStatus(&status);
                const int virt = static_cast<int>(vk);
                if (virt > 0 && virt < 256) g_padOwnedKey[virt] = 0;
                QueueVirtualKey(
                    virt,
                    static_cast<int>(status.ScanCode),
                    status.IsExtendedKey != 0,
                    false,
                    false);
                return S_OK;
            });
        g_charHandler = Callback<CoreWindowCharHandler>(
            [](ICoreWindow*, ICharacterReceivedEventArgs* args) -> HRESULT {
                if (!args) return S_OK;
                UINT32 code = 0;
                if (ServerKeyboardCaptures()) return S_OK;
                args->get_KeyCode(&code);
                QueueChar(static_cast<int>(code), false);
                return S_OK;
            });
        g_pointerMovedHandler = Callback<CoreWindowPointerHandler>(
            [](ICoreWindow*, IPointerEventArgs* args) -> HRESULT {
                if (!args || g_mouseGrabbed) return S_OK;
                ComPtr<IPointerPoint> point;
                if (FAILED(args->get_CurrentPoint(point.GetAddressOf())) || !point) return S_OK;
                Point pos = {};
                if (FAILED(point->get_Position(&pos))) return S_OK;
                if (!g_oneClientView) {
                    ApplyAbsolute(DipToRaw(pos.X), DipToRaw(pos.Y));
                    return S_OK;
                }
                if (MouseCompanionActive()) return S_OK;
                ComPtr<IPointerPointProperties> props;
                point->get_Properties(props.GetAddressOf());
                std::lock_guard<std::mutex> lock(g_pointerLock);
                g_pointer.position = pos;
                g_pointer.moved = true;
                if (props) {
                    unsigned bits = 0;
                    boolean down = false;
                    if (SUCCEEDED(props->get_IsLeftButtonPressed(&down)) && down) bits |= 1;
                    if (SUCCEEDED(props->get_IsRightButtonPressed(&down)) && down) bits |= 2;
                    if (SUCCEEDED(props->get_IsMiddleButtonPressed(&down)) && down) bits |= 4;
                    if (SUCCEEDED(props->get_IsXButton1Pressed(&down)) && down) bits |= 8;
                    if (SUCCEEDED(props->get_IsXButton2Pressed(&down)) && down) bits |= 16;
                    g_pointer.pressed |= bits & ~g_pointer.buttons;
                    g_pointer.buttons = bits;
                    INT32 delta = 0;
                    boolean horizontal = false;
                    props->get_IsHorizontalMouseWheel(&horizontal);
                    if (!horizontal && SUCCEEDED(props->get_MouseWheelDelta(&delta))) g_pointer.wheel += delta;
                }
                return S_OK;
            });
    }

    if (g_keyboardHooksInstalled) return true;

    HRESULT hr = window->add_KeyDown(g_keyDownHandler.Get(), &g_keyDownToken);
    if (FAILED(hr)) {
        ShimLogF("add_KeyDown failed hr=0x%08X", static_cast<unsigned>(hr));
        return false;
    }
    hr = window->add_KeyUp(g_keyUpHandler.Get(), &g_keyUpToken);
    if (FAILED(hr)) {
        ShimLogF("add_KeyUp failed hr=0x%08X", static_cast<unsigned>(hr));
        window->remove_KeyDown(g_keyDownToken);
        return false;
    }
    hr = window->add_CharacterReceived(g_charHandler.Get(), &g_charToken);
    if (FAILED(hr)) {
        ShimLogF("add_CharacterReceived failed hr=0x%08X", static_cast<unsigned>(hr));
    }
    hr = window->add_PointerMoved(g_pointerMovedHandler.Get(), &g_pointerMovedToken);
    if (FAILED(hr)) {
        ShimLogF("add_PointerMoved failed hr=0x%08X", static_cast<unsigned>(hr));
    }

    if (g_oneClientView) {
        window->add_PointerPressed(g_pointerMovedHandler.Get(), &g_pressToken);
        window->add_PointerReleased(g_pointerMovedHandler.Get(), &g_releaseToken);
        window->add_PointerWheelChanged(g_pointerMovedHandler.Get(), &g_wheelToken);
        window->add_PointerCaptureLost(Callback<CoreWindowPointerHandler>(
            [](ICoreWindow*, IPointerEventArgs*) -> HRESULT {
                std::lock_guard<std::mutex> lock(g_pointerLock);
                g_pointer = {};
                return S_OK;
            }).Get(), &g_captureLostToken);
    }
    g_keyboardHooksInstalled = true;
    ShimLog("CoreWindow keyboard + pointer hooks installed");
    return true;
}

void ApplyRelativeMotion(int dx, int dy) {
    if (dx == 0 && dy == 0) return;
    g_accumDx += dx;
    g_accumDy += dy;
    // In grab/gameplay keep only relative deltas. Updating absolute x/y while grabbed
    // drifts past the window and ToLwjglMouseY clamps → crooked continuous look.
    if (!g_mouseGrabbed) {
        g_mouseX += dx;
        g_mouseY += dy;
        ClampMenuCursor();
    }
}

void ApplyAbsolute(int x, int y) {
    if (g_mouseGrabbed) {
        // Absolute OS/companion positions must not drive look while grabbed.
        return;
    }
    g_mouseX = x;
    g_mouseY = y;
    ClampMenuCursor();
}

void SetButton(int index, bool down) {
    if (index < 0 || index >= 5) return;
    g_buttons[index] = down ? 1 : 0;
}

float GamepadAxisDeadzone(float value, float deadzone) {
    if (value > -deadzone && value < deadzone) return 0.0f;
    return value;
}

void PollGameInputMouse(bool absoluteMoved, bool nativeWheel) {
    if (!EnsureGameInput()) return;

    ComPtr<IGameInputReading> reading;
    if (FAILED(g_gameInput->GetCurrentReading(GameInputKindMouse, nullptr, reading.GetAddressOf())) ||
        !reading) {
        return;
    }

    GameInputMouseState state = {};
    if (!reading->GetMouseState(&state)) return;

    if (!g_haveGameInputMouse) {
        g_lastGameInputMouse = state;
        g_haveGameInputMouse = true;
        return;
    }

    const int64_t dx = state.positionX - g_lastGameInputMouse.positionX;
    const int64_t dy = state.positionY - g_lastGameInputMouse.positionY;
    const int64_t wheel = state.wheelY - g_lastGameInputMouse.wheelY;
    g_lastGameInputMouse = state;

    if (!absoluteMoved && (dx || dy)) {
        ApplyRelativeMotion(static_cast<int>(dx), static_cast<int>(dy));
    }
    if (wheel && !nativeWheel) {
        g_accumWheel += static_cast<int>(wheel);
    }

    SetButton(0, (state.buttons & GameInputMouseLeftButton) != 0);
    SetButton(1, (state.buttons & GameInputMouseRightButton) != 0);
    SetButton(2, (state.buttons & GameInputMouseMiddleButton) != 0);
    SetButton(3, (state.buttons & GameInputMouseButton4) != 0);
    SetButton(4, (state.buttons & GameInputMouseButton5) != 0);
}

void PollCompanionMouse() {
    MouseSupportFrame frame = {};
    if (!MouseSupport_PollFrame(&frame)) return;

    if (frame.hasAbsolute) {
        if (frame.absoluteWindow) {
            ApplyAbsolute(static_cast<int>(frame.absX), static_cast<int>(frame.absY));
        } else {
            const int x = g_width > 0
                ? static_cast<int>(frame.absX * (static_cast<double>(g_width) / 1920.0))
                : static_cast<int>(frame.absX);
            const int y = g_height > 0
                ? static_cast<int>(frame.absY * (static_cast<double>(g_height) / 1080.0))
                : static_cast<int>(frame.absY);
            ApplyAbsolute(x, y);
        }
    } else if (frame.dx != 0.0 || frame.dy != 0.0) {
        ApplyRelativeMotion(static_cast<int>(frame.dx), static_cast<int>(frame.dy));
    }

    if (frame.wheel != 0.0) {
        g_accumWheel += static_cast<int>(frame.wheel);
    }

    for (int i = 0; i < frame.buttonCount; ++i) {
        const int button = frame.buttons[i].button;
        if (button >= 0 && button < 5) {
            SetButton(button, frame.buttons[i].action != 0);
        }
    }
}

void PollOneClientPad(unsigned char padButtons[5]) {
    ComPtr<IGameInputReading> reading;
    GameInputGamepadState state = {};
    const bool connected = !ServerKeyboardCaptures() && EnsureGameInput() &&
        SUCCEEDED(g_gameInput->GetCurrentReading(GameInputKindGamepad, nullptr, reading.GetAddressOf())) &&
        reading && reading->GetGamepadState(&state);
    if (!connected && !g_pad.connected) return;
    unsigned bits = 0;
    static const struct { unsigned mask, button; } bindings[] = {
        {GameInputGamepadA, BP_A}, {GameInputGamepadB, BP_B}, {GameInputGamepadX, BP_X}, {GameInputGamepadY, BP_Y},
        {GameInputGamepadLeftShoulder, BP_LB}, {GameInputGamepadRightShoulder, BP_RB},
        {GameInputGamepadLeftThumbstick, BP_LS}, {GameInputGamepadRightThumbstick, BP_RS},
        {GameInputGamepadMenu, BP_MENU}, {GameInputGamepadView, BP_VIEW},
        {GameInputGamepadDPadUp, BP_UP}, {GameInputGamepadDPadDown, BP_DOWN},
        {GameInputGamepadDPadLeft, BP_LEFT}, {GameInputGamepadDPadRight, BP_RIGHT}
    };
    for (const auto& entry : bindings) if (static_cast<unsigned>(state.buttons) & entry.mask) bits |= entry.button;
    const auto frame = BanditReadPad(&g_pad, JniTimeNanos() * 1e-9, connected, g_mouseGrabbed.load(),
        g_height, bits, state.leftThumbstickX, -state.leftThumbstickY, state.rightThumbstickX,
        -state.rightThumbstickY, state.leftTrigger, state.rightTrigger);
    if (frame.dx || frame.dy) {
        ApplyRelativeMotion(frame.dx, frame.dy);
        if (!g_mouseGrabbed) MoveNativePointer();
    }
    static const struct { unsigned action; int vk, scan; } keys[] = {
        {BP_FORWARD,'W',0x11}, {BP_BACK,'S',0x1f}, {BP_STRAFE_L,'A',0x1e}, {BP_STRAFE_R,'D',0x20},
        {BP_JUMP,0x20,0x39}, {BP_SPRINT,0x11,0x1d}, {BP_SNEAK,0x10,0x2a},
        {BP_INV,'E',0x12}, {BP_DROP,'Q',0x10}, {BP_PAUSE,0x1b,0x01}, {BP_CHAT,'T',0x14}
    };
    for (const auto& key : keys) SetPadVirtualKey(key.vk, key.scan, false, (frame.actions & key.action) != 0);
    padButtons[0] = (frame.actions & BP_PRIMARY) != 0;
    padButtons[1] = (frame.actions & BP_SECONDARY) != 0;
    g_accumWheel += frame.scroll * 120;
}

// Map Xbox GameInput gamepad to LWJGL mouse so Soar's GuiScreen can be used
// without a USB mouse (stick = cursor, A/RT = click).
// Writes only pad button bits into padButtons[5]; motion applied immediately.
void PollGameInputGamepadAsMouse(unsigned char padButtons[5]) {
    if (padButtons) {
        std::memset(padButtons, 0, 5);
    }
    if (!EnsureGameInput()) return;

    ComPtr<IGameInputReading> reading;
    if (FAILED(g_gameInput->GetCurrentReading(GameInputKindGamepad, nullptr, reading.GetAddressOf())) ||
        !reading) {
        return;
    }

    GameInputGamepadState state = {};
    if (!reading->GetGamepadState(&state)) return;

    if (!g_haveGameInputGamepad) {
        g_haveGameInputGamepad = true;
        ShimLogF("GameInput gamepad ready buttons=0x%X lx=%.2f ly=%.2f",
            static_cast<unsigned>(state.buttons), state.leftThumbstickX, state.leftThumbstickY);
    }

    const float lx = GamepadAxisDeadzone(state.leftThumbstickX, 0.22f);
    const float ly = GamepadAxisDeadzone(state.leftThumbstickY, 0.22f);
    const float rx = GamepadAxisDeadzone(state.rightThumbstickX, 0.18f);
    const float ry = GamepadAxisDeadzone(state.rightThumbstickY, 0.18f);

    if (g_mouseGrabbed) {
        const int mdx = static_cast<int>(rx * 28.0f);
        const int mdy = static_cast<int>(-ry * 28.0f);
        if (mdx || mdy) ApplyRelativeMotion(mdx, mdy);
    } else {
        float dx = lx;
        float dy = -ly; // GameInput Y-up -> screen Y-down
        if (state.buttons & GameInputGamepadDPadLeft) dx -= 1.0f;
        if (state.buttons & GameInputGamepadDPadRight) dx += 1.0f;
        if (state.buttons & GameInputGamepadDPadUp) dy -= 1.0f;
        if (state.buttons & GameInputGamepadDPadDown) dy += 1.0f;
        constexpr float kMenuCursorSpeed = 22.0f;
        if (dx != 0.0f || dy != 0.0f) {
            ApplyRelativeMotion(
                static_cast<int>(dx * kMenuCursorSpeed),
                static_cast<int>(dy * kMenuCursorSpeed));
        }
    }

    if (!padButtons) return;
    const bool a = (state.buttons & GameInputGamepadA) != 0;
    const bool b = (state.buttons & GameInputGamepadB) != 0;
    const bool menu = (state.buttons & GameInputGamepadMenu) != 0;
    const bool view = (state.buttons & GameInputGamepadView) != 0;
    const bool lt = state.leftTrigger > 0.35f;
    const bool rt = state.rightTrigger > 0.35f;

    // Menu (ungrabbed): A/RT = left click only. B must NOT be RMB — it is Escape/back,
    // otherwise "Back to Game" / GuiButton clicks fight with right-click + stuck keys.
    if (a || rt) padButtons[0] = 1;
    if (g_mouseGrabbed) {
        if (b || lt) padButtons[1] = 1;
    } else if (lt) {
        padButtons[1] = 1;
    }

    const bool escapeHeld = b || menu || view;
    const bool escapeEdge = escapeHeld && !g_prevPadEscape;
    g_prevPadEscape = escapeHeld;

    if (!g_mouseGrabbed) {
        // Escape rising-edge only. Do NOT ReleaseGameplayKeys every frame — that
        // was killing the physical keyboard (WASD/Enter/E) while any GUI was open.
        if (escapeEdge) {
            QueueVirtualKey(0x1B /*VK_ESCAPE*/, 0x01, false, true, false);
            QueueVirtualKey(0x1B /*VK_ESCAPE*/, 0x01, false, false, false);
        }
    } else {
        const float moveX = GamepadAxisDeadzone(state.leftThumbstickX, 0.28f);
        const float moveY = GamepadAxisDeadzone(state.leftThumbstickY, 0.28f);
        SetPadVirtualKey('W', 0x11, false, moveY > 0.0f || (state.buttons & GameInputGamepadDPadUp));
        SetPadVirtualKey('S', 0x1F, false, moveY < 0.0f || (state.buttons & GameInputGamepadDPadDown));
        SetPadVirtualKey('A', 0x1E, false, moveX < 0.0f || (state.buttons & GameInputGamepadDPadLeft));
        SetPadVirtualKey('D', 0x20, false, moveX > 0.0f || (state.buttons & GameInputGamepadDPadRight));
        SetPadVirtualKey(0x20 /*VK_SPACE*/, 0x39, false, a);
        SetPadVirtualKey(0x0D /*VK_RETURN*/, 0x1C, true, a);
        if (escapeEdge) {
            QueueVirtualKey(0x1B /*VK_ESCAPE*/, 0x01, false, true, false);
            QueueVirtualKey(0x1B /*VK_ESCAPE*/, 0x01, false, false, false);
        }
        SetPadVirtualKey('E', 0x12, false, (state.buttons & GameInputGamepadY) != 0);
        SetPadVirtualKey(0x10 /*VK_SHIFT*/, 0x2A, false,
            (state.buttons & GameInputGamepadLeftThumbstick) != 0);
    }
}

void PollMouseInput() {
    PushMouseHostState();

    unsigned char pointerButtons[5] = {};
    if (MouseCompanionActive()) {
        // A held controller button must never latch in the companion state.
        std::memcpy(g_buttons, g_companionButtons, sizeof(g_buttons));
        PollCompanionMouse();
        std::memcpy(g_companionButtons, g_buttons, sizeof(g_buttons));
        std::memcpy(pointerButtons, g_buttons, sizeof(pointerButtons));
    } else {
        std::memset(g_companionButtons, 0, sizeof(g_companionButtons));
        NativePointer native;
        if (g_oneClientView && !g_mouseGrabbed) {
            std::lock_guard<std::mutex> lock(g_pointerLock);
            native = g_pointer;
            g_pointer.moved = false;
            g_pointer.pressed = 0;
            g_pointer.wheel = 0;
        }
        // Do not add GameInput deltas on top of a CoreWindow absolute move.
        if (native.moved) ApplyAbsolute(DipToRaw(native.position.X), DipToRaw(native.position.Y));
        g_accumWheel += native.wheel;
        std::memset(g_buttons, 0, sizeof(g_buttons));
        PollGameInputMouse(native.moved, native.wheel != 0);
        for (int i = 0; i < 5; ++i)
            pointerButtons[i] = g_buttons[i] || ((native.buttons | native.pressed) & (1u << i));
    }

    unsigned char padButtons[5] = {};
    if (g_oneClientView) PollOneClientPad(padButtons);
    else PollGameInputGamepadAsMouse(padButtons);

    for (int i = 0; i < 5; ++i) {
        g_buttons[i] = (pointerButtons[i] | padButtons[i]) ? 1 : 0;
    }
}

jobject GetWindowsMouse(JNIEnv* env) {
    if (!env) return nullptr;
    jclass mouseClass = env->FindClass("org/lwjgl/input/Mouse");
    if (!mouseClass) {
        env->ExceptionClear();
        return nullptr;
    }
    jmethodID getImpl = env->GetStaticMethodID(
        mouseClass, "getImplementation", "()Lorg/lwjgl/opengl/InputImplementation;");
    if (!getImpl) {
        env->ExceptionClear();
        return nullptr;
    }
    jobject impl = env->CallStaticObjectMethod(mouseClass, getImpl);
    if (!impl || env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }

    jclass displayClass = env->GetObjectClass(impl);
    jfieldID mouseField = env->GetFieldID(displayClass, "mouse", "Lorg/lwjgl/opengl/WindowsMouse;");
    if (!mouseField) {
        env->ExceptionClear();
        return nullptr;
    }
    jobject mouse = env->GetObjectField(impl, mouseField);
    if (!mouse || env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    return mouse;
}

jobject GetWindowsKeyboard(JNIEnv* env) {
    if (!env) return nullptr;
    jclass mouseClass = env->FindClass("org/lwjgl/input/Mouse");
    if (!mouseClass) {
        env->ExceptionClear();
        return nullptr;
    }
    jmethodID getImpl = env->GetStaticMethodID(
        mouseClass, "getImplementation", "()Lorg/lwjgl/opengl/InputImplementation;");
    if (!getImpl) {
        env->ExceptionClear();
        return nullptr;
    }
    jobject impl = env->CallStaticObjectMethod(mouseClass, getImpl);
    if (!impl || env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    jclass displayClass = env->GetObjectClass(impl);
    jfieldID kbField = env->GetFieldID(displayClass, "keyboard", "Lorg/lwjgl/opengl/WindowsKeyboard;");
    if (!kbField) {
        env->ExceptionClear();
        return nullptr;
    }
    jobject keyboard = env->GetObjectField(impl, kbField);
    if (!keyboard || env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    return keyboard;
}

void InjectIntoWindowsKeyboard(JNIEnv* env) {
    std::deque<PendingKeyEvent> local;
    {
        std::lock_guard<std::mutex> lock(g_keyMu);
        local.swap(g_keyQueue);
    }
    if (local.empty()) return;

    jobject keyboard = GetWindowsKeyboard(env);
    if (!keyboard) {
        static bool logged;
        if (!logged) {
            logged = true;
            ShimLog("InjectIntoWindowsKeyboard: WindowsKeyboard unavailable");
        }
        return;
    }

    jclass kbClass = env->GetObjectClass(keyboard);
    jmethodID handleKey = env->GetMethodID(kbClass, "handleKey", "(IIZBJZ)V");
    jmethodID handleChar = env->GetMethodID(kbClass, "handleChar", "(IJZ)V");
    if (!handleKey) {
        env->ExceptionClear();
        return;
    }

    const jlong millis = MouseEventMillis();
    for (const PendingKeyEvent& ev : local) {
        if (ev.isChar) {
            if (handleChar) {
                env->CallVoidMethod(keyboard, handleChar, (jint)ev.character, millis, (jboolean)(ev.repeat ? JNI_TRUE : JNI_FALSE));
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            continue;
        }
        env->CallVoidMethod(
            keyboard, handleKey,
            (jint)ev.virtKey,
            (jint)ev.scanCode,
            (jboolean)(ev.extended ? JNI_TRUE : JNI_FALSE),
            (jbyte)ev.state,
            millis,
            (jboolean)(ev.repeat ? JNI_TRUE : JNI_FALSE));
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
}

void InjectIntoWindowsMouse(JNIEnv* env, jobject mouse) {
    if (!mouse) {
        static bool logged;
        if (!logged) {
            logged = true;
            ShimLog("InjectIntoWindowsMouse: WindowsMouse unavailable");
        }
        return;
    }

    jclass mouseClass = env->GetObjectClass(mouse);
    // WindowsMouse.handle* take milliseconds; they multiply by 1e6 internally.
    const jlong millis = MouseEventMillis();

    jmethodID moved = env->GetMethodID(mouseClass, "handleMouseMoved", "(IIJ)V");
    jmethodID setPosition = env->GetMethodID(mouseClass, "setPosition", "(II)V");
    if (!setPosition) env->ExceptionClear();

    if (g_mouseGrabbed) {
        const int cx = g_width > 0 ? g_width / 2 : 640;
        const int cy = g_height > 0 ? g_height / 2 : 360;
        const int cyLwjgl = ToLwjglMouseY(cy);
        g_mouseX = cx;
        g_mouseY = cy;
        if (moved && (g_accumDx != 0 || g_accumDy != 0)) {
            // Screen Y-down -> LWJGL Y-up: invert dy for relative look.
            env->CallVoidMethod(
                mouse, moved,
                (jint)(cx + g_accumDx),
                (jint)(cyLwjgl - g_accumDy),
                millis);
            if (env->ExceptionCheck()) env->ExceptionClear();
            if (setPosition) {
                env->CallVoidMethod(mouse, setPosition, (jint)cx, (jint)cyLwjgl);
                if (env->ExceptionCheck()) env->ExceptionClear();
            }
            g_accumDx = 0;
            g_accumDy = 0;
        } else if (setPosition) {
            env->CallVoidMethod(mouse, setPosition, (jint)cx, (jint)cyLwjgl);
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
    } else if (moved) {
        const jint lwjglY = ToLwjglMouseY(g_mouseY);
        env->CallVoidMethod(mouse, moved, (jint)g_mouseX, lwjglY, millis);
        if (env->ExceptionCheck()) env->ExceptionClear();
        g_accumDx = 0;
        g_accumDy = 0;
    } else {
        env->ExceptionClear();
    }

    jmethodID button = env->GetMethodID(mouseClass, "handleMouseButton", "(BBJ)V");
    if (button) {
        for (int i = 0; i < 5; ++i) {
            if (g_buttons[i] != g_prevButtons[i]) {
                env->CallVoidMethod(
                    mouse, button, (jbyte)i, (jbyte)(g_buttons[i] ? 1 : 0), millis);
                if (env->ExceptionCheck()) env->ExceptionClear();
                g_prevButtons[i] = g_buttons[i];
                ShimLogF("mouse button %d -> %d at %d,%d grabbed=%d",
                    i, g_buttons[i] ? 1 : 0, g_mouseX, g_mouseY, g_mouseGrabbed ? 1 : 0);
            }
        }
    } else {
        env->ExceptionClear();
    }

    if (g_accumWheel != 0) {
        jmethodID scrolled = env->GetMethodID(mouseClass, "handleMouseScrolled", "(IJ)V");
        if (scrolled) {
            env->CallVoidMethod(mouse, scrolled, (jint)g_accumWheel, millis);
            if (env->ExceptionCheck()) env->ExceptionClear();
        } else {
            env->ExceptionClear();
        }
        g_accumWheel = 0;
    }

    static unsigned injectLog;
    if ((++injectLog % 300) == 1) {
        ShimLogF("mouse inject x=%d y=%d grabbed=%d buttons=%u%u",
            g_mouseX, g_mouseY, g_mouseGrabbed ? 1 : 0,
            g_buttons[0], g_buttons[1]);
    }
}

void ResolveGetAsyncKeyState() {
    if (g_user32Tried) return;
    g_user32Tried = true;
    HMODULE u32 = LoadPackagedOrFile(L"user32.dll");
    if (!u32) return;
    g_getAsyncKeyState = reinterpret_cast<PFN_GetAsyncKeyState>(::GetProcAddress(u32, "GetAsyncKeyState"));
    g_mapVirtualKeyW = reinterpret_cast<PFN_MapVirtualKeyW>(::GetProcAddress(u32, "MapVirtualKeyW"));
}

}  // namespace

extern "C" {

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
    }
    return TRUE;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    (void)vm;
    wchar_t view[2] = {};
    g_oneClientView = GetEnvironmentVariableW(L"MC_ONECLIENT_VIEW", view, 2) == 1 && view[0] == L'1';
    if (g_oneClientView) {
        g_width = 1280;
        g_height = 720;
    }
    // This shim is only used by LWJGL2 / Soar (pre-1.13). Always request a
    // compatibility GL context — core profiles black-screen fixed-function 1.8.x.
    SetEnvironmentVariableW(L"MC_LEGACY_OPENGL_CONTEXT", L"1");
    // Prefer the default WGL context (no 3.2 attribs) for Mesa D3D12 + MC 1.8.
    SetEnvironmentVariableW(L"MC_OPENGL_BASE_CONTEXT", L"1");
    ShimLog("JNI_OnLoad LWJGL 2.9.4 shim (legacy + base GL context forced)");
    return JNI_VERSION_1_8;
}

// --- DefaultSysImplementation ---

JNIEXPORT jint JNICALL Java_org_lwjgl_DefaultSysImplementation_getJNIVersion(JNIEnv*, jobject) {
    return 24;
}

JNIEXPORT jint JNICALL Java_org_lwjgl_DefaultSysImplementation_getPointerSize(JNIEnv*, jclass) {
    return static_cast<jint>(sizeof(void*));
}

JNIEXPORT void JNICALL Java_org_lwjgl_DefaultSysImplementation_setDebug(JNIEnv*, jobject, jboolean) {}

// --- WindowsSysImplementation ---

JNIEXPORT jlong JNICALL Java_org_lwjgl_WindowsSysImplementation_nGetTime(JNIEnv*, jclass) {
    // Stock LWJGL returns timeGetTime() milliseconds; getTimerResolution() is 1000.
    // Sync.sync converts with Sys.getTime()*1e9/resolution — nanoseconds here freeze
    // the menu (sleep loop sees nextFrame far in the future).
    return static_cast<jlong>(GetTickCount64());
}

JNIEXPORT void JNICALL Java_org_lwjgl_WindowsSysImplementation_nAlert(
    JNIEnv*, jclass, jlong, jlong, jlong) {}

JNIEXPORT void JNICALL Java_org_lwjgl_WindowsSysImplementation_initCommonControls(JNIEnv*, jclass) {}

JNIEXPORT jstring JNICALL Java_org_lwjgl_WindowsSysImplementation_nGetClipboard(JNIEnv* env, jclass) {
    return env->NewStringUTF("");
}

// --- WindowsDisplay (2.9.4 signatures) ---

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nCreateWindow(
    JNIEnv* env, jclass, jint /*x*/, jint /*y*/, jint width, jint height,
    jboolean /*undecorated*/, jboolean /*child*/, jlong /*parent*/) {
    HWND hwnd = ResolveCoreWindowHwnd();
    if (!hwnd) {
        ThrowLWJGL(env, "Failed to resolve CoreWindow for Mesa (property/GetForCurrentThread)");
        return 0;
    }
    // Prefer the live CoreWindow over the requested display mode.
    if (g_width <= 0 && width > 0) g_width = width;
    if (g_height <= 0 && height > 0) g_height = height;
    if (g_width <= 0) g_width = 1920;
    if (g_height <= 0) g_height = 1080;
    g_mouseX = g_width / 2;
    g_mouseY = g_height / 2;

    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_hwnd = hwnd;
        g_created = true;
    }
    ShimLogF("nCreateWindow %dx%d hwnd=%p (java asked %dx%d)", g_width, g_height, (void*)hwnd, width, height);
    EnsureMesaEntryPoints();
    // Must run before createDisplay returns so Minecraft.framebufferMc / splash use CoreWindow size.
    ForceClientSurfaceSize(env);
    return reinterpret_cast<jlong>(hwnd);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getDC(JNIEnv* env, jclass, jlong hwnd_ptr) {
    HWND hwnd = reinterpret_cast<HWND>(static_cast<intptr_t>(hwnd_ptr));
    if (!hwnd) hwnd = g_hwnd;
    if (!hwnd) {
        ThrowLWJGL(env, "getDC: null hwnd");
        return 0;
    }
    if (!EnsureMesaEntryPoints()) {
        ThrowLWJGL(env, "getDC: mesa GetDC unavailable");
        return 0;
    }
    HDC hdc = g_mesaGetDC(hwnd);
    if (!hdc) {
        ThrowLWJGL(env, "getDC: mesa GetDC returned null");
        return 0;
    }
    g_hwnd = hwnd;
    g_hdc = hdc;
    ShimLogF("getDC hwnd=%p => hdc=%p", (void*)hwnd, (void*)hdc);
    return reinterpret_cast<jlong>(hdc);
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nReleaseDC(
    JNIEnv*, jclass, jlong /*hwnd*/, jlong /*hdc*/) {}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nDestroyWindow(JNIEnv*, jclass, jlong) {
    std::lock_guard<std::mutex> lock(g_mu);
    wglb::Destroy();
    g_contextReady = false;
    g_drawableScale = 1.0;
    g_created = false;
    g_hwnd = nullptr;
    g_hdc = nullptr;
    g_hglrc = nullptr;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_showWindow(JNIEnv*, jclass, jlong, jint) {}
JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_setForegroundWindow(JNIEnv*, jclass, jlong) {}
JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_setFocus(JNIEnv*, jclass, jlong) {}

void PumpCoreDispatcher() {
    if (!g_dispatcher) {
        ResolveCoreWindowHwnd();
    }
    if (!g_dispatcher || g_nestedProcessEvents) return;
    boolean hasAccess = false;
    const HRESULT accessHr = g_dispatcher->get_HasThreadAccess(&hasAccess);
    if (FAILED(accessHr) || !hasAccess) return;
    g_nestedProcessEvents = true;
    // One event per frame: ProcessAllIfPresent can re-enter Bandit UI and stall the MC thread.
    const HRESULT hr = g_dispatcher->ProcessEvents(CoreProcessEventsOption_ProcessOneIfPresent);
    g_nestedProcessEvents = false;
    if (FAILED(hr)) {
        ShimLogF("ProcessEvents failed hr=0x%08X", static_cast<unsigned>(hr));
    }
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nUpdate(JNIEnv* env, jclass) {
    // Keep Display + Minecraft size aligned with the live (possibly capped) surface.
    ResolveCoreWindowHwnd();
    static int lastForcedW = 0;
    static int lastForcedH = 0;
    // Only on real size changes — forcing every frame rebuilds FBO work on Mesa.
    if (g_width != lastForcedW || g_height != lastForcedH) {
        ForceClientSurfaceSize(env);
        lastForcedW = g_width;
        lastForcedH = g_height;
    }
    // Critical for pause "Back to Game": Minecraft.setIngameFocus() requires Display.isActive().
    EnsureDisplayFocused(env);
    // Grab state must be current BEFORE gamepad mapping, or pause-menu frames still
    // treat input as in-game and latch WASD/Enter over "Back to Game".
    // Reuse the local reference and grab state for injection within this JNI frame.
    jobject mouse = GetWindowsMouse(env);
    if (mouse) {
        jclass mouseClass = env->GetObjectClass(mouse);
        jmethodID isGrabbed = env->GetMethodID(mouseClass, "isGrabbed", "()Z");
        if (isGrabbed) {
            g_mouseGrabbed = env->CallBooleanMethod(mouse, isGrabbed) == JNI_TRUE;
            if (env->ExceptionCheck()) env->ExceptionClear();
        } else {
            env->ExceptionClear();
        }
    }
    if (g_mouseGrabbed != g_prevMouseGrabbed) {
        // Drop only pad-latched keys on ungrab so pause/GUI does not keep WASD/Enter.
        ReleasePadOwnedKeys();
        ReleaseEscapeKey();
        g_prevMouseGrabbed = g_mouseGrabbed;
        g_prevPadEscape = false;
        ApplyGrabCursorMode();
        ShimLogF("mouse grab -> %d (cursor %s)", g_mouseGrabbed ? 1 : 0,
            g_mouseGrabbed ? "hidden" : "visible");
    } else if (g_mouseGrabbed && g_coreCursorVisible) {
        EnsureCoreWindowPointerCursor(false);
    }
    // UWP composition needs the dispatcher pumped; GLFW does this in glfwPollEvents.
    PumpCoreDispatcher();
    PollMouseInput();
    if (g_oneClientView) InjectIntoWindowsKeyboard(env); // Shift precedes quick-move clicks.
    InjectIntoWindowsMouse(env, mouse);
    if (!g_oneClientView) InjectIntoWindowsKeyboard(env);
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nReshape(
    JNIEnv*, jclass, jlong /*hwnd*/, jint /*x*/, jint /*y*/, jint width, jint height,
    jboolean /*undecorated*/, jboolean /*child*/) {
    // Prefer CoreWindow bounds when available; only fall back to requested size.
    HWND live = ResolveCoreWindowHwnd();
    if (!live) {
        if (width > 0) g_width = width;
        if (height > 0) g_height = height;
    }
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSetTitle(JNIEnv*, jclass, jlong, jlong) {}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getSystemMetrics(JNIEnv*, jclass, jint index) {
    const jint w = g_width > 0 ? g_width : 1920;
    const jint h = g_height > 0 ? g_height : 1080;
    switch (index) {
    case 0: return w;   // SM_CXSCREEN
    case 1: return h;   // SM_CYSCREEN
    case 16: return w;  // SM_CXFULLSCREEN
    case 17: return h;  // SM_CYFULLSCREEN
    case 13: return 32; // SM_CXCURSOR
    case 14: return 32; // SM_CYCURSOR
    case 43: return 5;  // SM_CMOUSEBUTTONS
    case 75: return 1;  // SM_MOUSEWHEELPRESENT
    case 78: return w;  // SM_CXVIRTUALSCREEN
    case 79: return h;  // SM_CYVIRTUALSCREEN
    default: return 0;
    }
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getForegroundWindow(JNIEnv*, jclass) {
    return reinterpret_cast<jlong>(g_hwnd);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getDesktopWindow(JNIEnv*, jclass) {
    return reinterpret_cast<jlong>(g_hwnd);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getDllInstance(JNIEnv*, jclass) {
    return g_selfModule ? reinterpret_cast<jlong>(g_selfModule) : 1;
}

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getCurrentDisplayMode(JNIEnv* env, jclass) {
    ResolveCoreWindowHwnd();
    const jint w = g_width > 0 ? g_width : 1920;
    const jint h = g_height > 0 ? g_height : 1080;
    return MakeDisplayMode(env, w, h, 32, 60);
}

JNIEXPORT jobjectArray JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getAvailableDisplayModes(
    JNIEnv* env, jobject) {
    ResolveCoreWindowHwnd();
    jclass modeCls = env->FindClass("org/lwjgl/opengl/DisplayMode");
    if (!modeCls) {
        env->ExceptionClear();
        ThrowLWJGL(env, "DisplayMode missing");
        return nullptr;
    }
    jobject mode = MakeDisplayMode(env, g_width > 0 ? g_width : 1920, g_height > 0 ? g_height : 1080, 32, 60);
    if (!mode) return nullptr;
    jobjectArray arr = env->NewObjectArray(1, modeCls, mode);
    return arr;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSetCursorPosition(
    JNIEnv*, jclass, jint /*x*/, jint /*y*/) {
    // Ignore OS cursor warps (centerCursor). GameInput/gamepad own g_mouse*.
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getClientRect(
    JNIEnv* env, jclass, jlong /*hwnd*/, jobject rectBuffer) {
    ResolveCoreWindowHwnd();
    const jint w = g_width > 0 ? g_width : 1920;
    const jint h = g_height > 0 ? g_height : 1080;
    // Windows RECT: left, top, right, bottom
    WriteIntBuffer4(env, rectBuffer, 0, 0, w, h);
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_clientToScreen(
    JNIEnv*, jclass, jlong, jobject /*point*/) {}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSetCapture(JNIEnv*, jclass, jlong hwnd) {
    return hwnd;
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nReleaseCapture(JNIEnv*, jclass) {
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsDisplay_setWindowPos(
    JNIEnv*, jclass, jlong, jlong, jint, jint, jint, jint, jlong) {
    return JNI_TRUE;
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_sendMessage(
    JNIEnv*, jclass, jlong, jlong, jlong, jlong) {
    return 0;
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_setWindowLongPtr(
    JNIEnv*, jclass, jlong, jint, jlong) {
    return 0;
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getWindowLongPtr(
    JNIEnv*, jclass, jlong, jint) {
    return 0;
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_defWindowProc(
    JNIEnv*, jclass, jlong, jint, jlong, jlong) {
    return 0;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_clipCursor(JNIEnv*, jclass, jobject) {}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSwitchDisplayMode(JNIEnv*, jobject, jobject) {}
JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nResetDisplayMode(JNIEnv*, jobject) {}

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsDisplay_convertToNativeRamp(
    JNIEnv* env, jclass, jobject) {
    return NewOwnedDirectBuffer(env, 256 * 3 * sizeof(uint16_t));
}

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getCurrentGammaRamp(JNIEnv* env, jclass) {
    return NewOwnedDirectBuffer(env, 256 * 3 * sizeof(uint16_t));
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSetGammaRamp(JNIEnv*, jclass, jobject) {}

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nCreateCursor(
    JNIEnv* env, jclass, jint, jint, jint, jint, jint, jobject, jint, jobject, jint) {
    return NewOwnedDirectBuffer(env, sizeof(void*));
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_doDestroyCursor(JNIEnv*, jclass, jobject) {}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nSetNativeCursor(
    JNIEnv*, jclass, jlong, jobject) {}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsDisplay_getWindowRect(
    JNIEnv* env, jclass, jlong, jobject rectBuffer) {
    ResolveCoreWindowHwnd();
    const jint w = g_width > 0 ? g_width : 1920;
    const jint h = g_height > 0 ? g_height : 1080;
    WriteIntBuffer4(env, rectBuffer, 0, 0, w, h);
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nTrackMouseEvent(
    JNIEnv*, jclass, jlong) {
    return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsDisplay_adjustWindowRectEx(
    JNIEnv*, jclass, jobject, jint, jboolean, jint) {
    return JNI_TRUE;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_setWindowProc(JNIEnv*, jclass, jobject) {}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsDisplay_createIcon(
    JNIEnv*, jclass, jint, jint, jobject) {
    return 0;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplay_destroyIcon(JNIEnv*, jclass, jlong) {}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsDisplay_nGetPbufferCapabilities(
    JNIEnv*, jobject, jobject) {
    return 0;
}

// --- WindowsDisplayPeerInfo ---

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsDisplayPeerInfo_nInitDC(
    JNIEnv* env, jclass, jobject peer, jlong hwnd, jlong hdc) {
    // WindowsPeerInfo: union{HWND} @0, HDC drawable_hdc @8
    WriteLongAt(env, peer, 0, hwnd);
    WriteLongAt(env, peer, 8, hdc);
    g_hwnd = reinterpret_cast<HWND>(static_cast<intptr_t>(hwnd));
    g_hdc = reinterpret_cast<HDC>(static_cast<intptr_t>(hdc));
}

// --- WindowsPeerInfo ---

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsPeerInfo_createHandle(JNIEnv* env, jclass) {
    // Lives for process lifetime; PeerInfo owns the Java ByteBuffer reference.
    return NewOwnedDirectBuffer(env, kPeerInfoBytes);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsPeerInfo_nGetHdc(JNIEnv* env, jclass, jobject peer) {
    return ReadLongAt(env, peer, 8);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsPeerInfo_nGetHwnd(JNIEnv* env, jclass, jobject peer) {
    return ReadLongAt(env, peer, 0);
}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsPeerInfo_nChoosePixelFormat(
    JNIEnv*, jclass, jlong /*hdc*/, jint /*x*/, jint /*y*/, jobject /*pixel_format*/,
    jobject /*caps*/, jboolean /*use_hdc_bpp*/, jboolean /*window*/, jboolean /*pbuffer*/,
    jboolean /*double_buffer*/) {
    return 1;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsPeerInfo_setPixelFormat(
    JNIEnv* env, jclass, jlong hdc_ptr, jint pixel_format) {
    HDC hdc = reinterpret_cast<HDC>(static_cast<intptr_t>(hdc_ptr));
    if (!hdc) return;
    if (!EnsureMesaEntryPoints()) return;
    if (!g_mesaSetPF) return;
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int pf = pixel_format > 0 ? pixel_format : 1;
    if (!g_mesaSetPF(hdc, pf, &pfd)) {
        ShimLogF("setPixelFormat failed err=%lu", GetLastError());
        // Non-fatal: CreateContext will set format again.
        (void)env;
    }
}

// --- WindowsContextImplementation ---

JNIEXPORT jobject JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nCreate(
    JNIEnv* env, jclass, jobject peer, jobject /*attribs*/, jobject /*shared*/) {
    HWND hwnd = reinterpret_cast<HWND>(static_cast<intptr_t>(ReadLongAt(env, peer, 0)));
    if (!hwnd) hwnd = g_hwnd;
    if (!hwnd) {
        ThrowLWJGL(env, "nCreate: null hwnd in peer");
        return nullptr;
    }
    g_hwnd = hwnd;

    const bool newContext = !wglb::Active();
    if (newContext) {
        if (!EnsureWindowAndContext()) {
            ThrowLWJGL(env, "Could not create WGL context");
            return nullptr;
        }
    } else {
        g_hdc = wglb::s_dc;
        g_hglrc = wglb::s_ctx;
        g_contextReady = true;
    }

    if (!g_hglrc) {
        ThrowLWJGL(env, "Could not create context");
        return nullptr;
    }

    // A freshly bound OpenGL context starts with a viewport matching its drawable.
    // Read it before the game sets any viewport for its own framebuffer.
    if (newContext && g_oneClientView && g_coreWindow) {
        using GetInteger = void (APIENTRY*)(unsigned int, int*);
        auto getInteger = reinterpret_cast<GetInteger>(wglb::GetProc("glGetIntegerv"));
        int viewport[4] = {};
        if (getInteger) getInteger(0x0BA2 /* GL_VIEWPORT */, viewport);
        Rect bounds = {};
        if (viewport[2] >= 320 && viewport[3] >= 240 &&
            SUCCEEDED(g_coreWindow->get_Bounds(&bounds)) && bounds.Width > 0 && bounds.Height > 0) {
            const double scale = viewport[2] / static_cast<double>(bounds.Width);
            const double heightError = bounds.Height * scale - viewport[3];
            if (scale >= 0.5 && scale <= 8.0 && heightError > -1 && heightError < 1) {
                g_drawableScale = scale;
                SyncSurfaceFromWindow(g_coreWindow.Get());
                PublishRenderSurfaceSize(g_coreWindow.Get());
                g_mouseX = g_width / 2;
                g_mouseY = g_height / 2;
                ForceClientSurfaceSize(env);
            }
        }
    }

    // Keep peer hdc in sync with active drawable.
    if (g_hdc) {
        WriteLongAt(env, peer, 8, reinterpret_cast<jlong>(g_hdc));
    }

    jobject handle = NewOwnedDirectBuffer(env, kContextBytes);
    if (!handle) return nullptr;
    WriteLongAt(env, handle, 0, reinterpret_cast<jlong>(g_hglrc));
    ShimLogF("nCreate HGLRC=%p", (void*)g_hglrc);
    return handle;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nMakeCurrent(
    JNIEnv* env, jclass, jobject /*peer*/, jobject /*ctx*/) {
    if (!wglb::Active() && !EnsureWindowAndContext()) {
        ThrowLWJGL(env, "Could not make context current");
        return;
    }
    if (!wglb::MakeCurrent(true)) {
        ThrowLWJGL(env, "Could not make context current");
    }
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nSwapBuffers(
    JNIEnv*, jclass, jobject /*peer*/) {
    static std::atomic<unsigned> s_swaps{0};
    // Dispatcher is pumped in nUpdate (once per Display.update). Pumping again here
    // can re-enter Bandit UI work on the render thread and cost whole frames.
    const bool ok = wglb::Swap();
    if (ok) {
        g_presentedFrames.fetch_add(1, std::memory_order_relaxed);
    }
    const unsigned n = ++s_swaps;
    if (!ok || n <= 3 || (n % 300) == 0) {
        ShimLogF("nSwapBuffers #%u %s dc=%p frames=%llu",
            n, ok ? "ok" : "FAIL", (void*)wglb::s_dc,
            static_cast<unsigned long long>(g_presentedFrames.load()));
    }
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nReleaseCurrentContext(
    JNIEnv*, jclass) {
    wglb::MakeCurrent(false);
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nIsCurrent(
    JNIEnv*, jclass, jobject /*ctx*/) {
    return (wglb::Active() && g_contextReady) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nSetSwapInterval(
    JNIEnv*, jclass, jint value) {
    // Xbox Soar: keep swap interval 0 so MC "Unlimited" is not re-capped by vsync.
    wchar_t forceNoVsync[8] = {};
    const DWORD n = GetEnvironmentVariableW(L"MC_SOAR_FORCE_NO_VSYNC", forceNoVsync, 8);
    if (n > 0 && forceNoVsync[0] != L'0' && value != 0) {
        static bool logged;
        if (!logged) {
            logged = true;
            ShimLog("nSetSwapInterval: forcing 0 (MC_SOAR_FORCE_NO_VSYNC)");
        }
        value = 0;
    }
    return wglb::SetSwapInterval(value) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_nDestroy(
    JNIEnv*, jclass, jobject /*ctx*/) {
    // Keep shared mesa context for Display lifetime; Destroy via nDestroyWindow.
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_getHGLRC(
    JNIEnv* env, jclass, jobject ctx) {
    return ReadLongAt(env, ctx, 0);
}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_WindowsContextImplementation_getHDC(
    JNIEnv* env, jclass, jobject peer) {
    jlong hdc = ReadLongAt(env, peer, 8);
    if (hdc) return hdc;
    return reinterpret_cast<jlong>(g_hdc);
}

// --- GLContext ---

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_GLContext_nLoadOpenGLLibrary(JNIEnv* env, jclass) {
    if (!wglb::Load(LoadPackagedOrFile, ShimLog)) {
        ThrowLWJGL(env, "Failed to load OpenGL library");
    }
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_GLContext_nUnloadOpenGLLibrary(JNIEnv*, jclass) {}

JNIEXPORT jlong JNICALL Java_org_lwjgl_opengl_GLContext_ngetFunctionAddress(JNIEnv*, jclass, jlong name_ptr) {
    const char* name = reinterpret_cast<const char*>(static_cast<intptr_t>(name_ptr));
    if (!name) return 0;
    void* p = wglb::GetProc(name);
    return reinterpret_cast<jlong>(p);
}

JNIEXPORT void JNICALL Java_org_lwjgl_opengl_GLContext_resetNativeStubs(JNIEnv*, jclass, jclass) {}

// --- WindowsKeyboard ---

JNIEXPORT jboolean JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_isWindowsNT(JNIEnv*, jclass) {
    return JNI_TRUE;
}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_MapVirtualKey(JNIEnv*, jclass, jint vk, jint mapType) {
    ResolveGetAsyncKeyState();
    if (g_mapVirtualKeyW) {
        return static_cast<jint>(g_mapVirtualKeyW(static_cast<UINT>(vk), static_cast<UINT>(mapType)));
    }
    // Fallback: identity scan for common letter keys (ASCII VK == useful enough for Soar).
    if (mapType == 0 && vk >= 'A' && vk <= 'Z') return vk;
    return 0;
}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_ToUnicode(
    JNIEnv*, jclass, jint, jint, jobject, jobject, jint, jint) {
    return 0;
}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_ToAscii(
    JNIEnv*, jclass, jint, jint, jobject, jobject, jint) {
    return 0;
}

JNIEXPORT jint JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_GetKeyboardState(JNIEnv*, jclass, jobject) {
    return 0;
}

JNIEXPORT jshort JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_GetKeyState(JNIEnv*, jclass, jint vk) {
    if (vk >= 0 && vk < 256 && g_vkDown[vk]) return static_cast<jshort>(0x8001);
    return 0;
}

JNIEXPORT jshort JNICALL Java_org_lwjgl_opengl_WindowsKeyboard_GetAsyncKeyState(JNIEnv*, jclass, jint vk) {
    if (vk >= 0 && vk < 256 && g_vkDown[vk]) return static_cast<jshort>(0x8001);
    ResolveGetAsyncKeyState();
    if (!g_getAsyncKeyState) return 0;
    return g_getAsyncKeyState(vk);
}

// Harmless legacy extras (unused by 2.9.4 Display path, kept for safety)

JNIEXPORT void JNICALL Java_org_lwjgl_input_Keyboard_nCreate(JNIEnv*, jclass) {}
JNIEXPORT void JNICALL Java_org_lwjgl_input_Keyboard_nDestroy(JNIEnv*, jclass) {}
JNIEXPORT void JNICALL Java_org_lwjgl_input_Keyboard_nPoll(JNIEnv*, jclass, jobject) {}

JNIEXPORT void JNICALL Java_org_lwjgl_input_Mouse_nCreate(JNIEnv*, jclass) {
    g_haveGameInputMouse = false;
    std::memset(g_buttons, 0, sizeof(g_buttons));
    std::memset(g_prevButtons, 0, sizeof(g_prevButtons));
    g_accumDx = g_accumDy = g_accumWheel = 0;
    EnsureGameInput();
}

JNIEXPORT void JNICALL Java_org_lwjgl_input_Mouse_nDestroy(JNIEnv*, jclass) {
    g_mouseGrabbed = false;
}

JNIEXPORT void JNICALL Java_org_lwjgl_input_Mouse_nPoll(JNIEnv* env, jclass, jobject coordBuffer) {
    PollMouseInput();
    if (!coordBuffer) return;
    jclass bufferClass = env->GetObjectClass(coordBuffer);
    jmethodID put = env->GetMethodID(bufferClass, "put", "(II)Ljava/nio/IntBuffer;");
    jmethodID position = env->GetMethodID(bufferClass, "position", "()I");
    if (!put || !position) {
        env->ExceptionClear();
        return;
    }
    const jint pos = env->CallIntMethod(coordBuffer, position);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return;
    }
    if (g_mouseGrabbed) {
        env->CallObjectMethod(coordBuffer, put, pos + 0, (jint)g_accumDx);
        env->CallObjectMethod(coordBuffer, put, pos + 1, (jint)g_accumDy);
    } else {
        env->CallObjectMethod(coordBuffer, put, pos + 0, (jint)g_mouseX);
        env->CallObjectMethod(coordBuffer, put, pos + 1, (jint)ToLwjglMouseY(g_mouseY));
    }
    env->CallObjectMethod(coordBuffer, put, pos + 2, (jint)g_accumWheel);
    if (env->ExceptionCheck()) env->ExceptionClear();
    g_accumDx = 0;
    g_accumDy = 0;
    g_accumWheel = 0;
}

JNIEXPORT void JNICALL Java_org_lwjgl_input_Mouse_nGrabMouse(JNIEnv*, jclass, jboolean grab) {
    const bool nowGrabbed = grab == JNI_TRUE;
    g_mouseGrabbed = nowGrabbed;
    g_accumDx = 0;
    g_accumDy = 0;
    ReleasePadOwnedKeys();
    ReleaseEscapeKey();
    g_prevMouseGrabbed = nowGrabbed;
    g_prevPadEscape = false;
    ApplyGrabCursorMode();
    ShimLogF("nGrabMouse(%d)", nowGrabbed ? 1 : 0);
}

// Used by Bandit launch telemetry / first-frame detection (same symbol as glfw shim).
__declspec(dllexport) unsigned long long BanditShimPresentedFrames(void) {
    return g_presentedFrames.load(std::memory_order_relaxed);
}

}  // extern "C"
