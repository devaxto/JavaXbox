/* Bandit Launcher CoreWindow video driver for the SDL3-UWP source build. */
#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_OFFSCREEN

#include "../SDL_sysvideo.h"
#include "../../events/SDL_dropevents_c.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"
#include "../../events/SDL_windowevents_c.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "bandit_pad.h"

static SDL_Window *sdl_window;
static GLFWwindow *glfw_window;
static double cursor_x, cursor_y;
static bool relative_mouse;
static bool closed;
static int swap_interval;
static BanditPad controller;
static unsigned pad_actions;
static bool physical_buttons[3];

static SDL_Scancode BanditScancode(int key)
{
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) return SDL_SCANCODE_A + key - GLFW_KEY_A;
    if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) return SDL_SCANCODE_1 + key - GLFW_KEY_1;
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12) return SDL_SCANCODE_F1 + key - GLFW_KEY_F1;
    if (key >= GLFW_KEY_KP_1 && key <= GLFW_KEY_KP_9) return SDL_SCANCODE_KP_1 + key - GLFW_KEY_KP_1;
    switch (key) {
    case GLFW_KEY_0: return SDL_SCANCODE_0;
    case GLFW_KEY_SPACE: return SDL_SCANCODE_SPACE;
    case GLFW_KEY_APOSTROPHE: return SDL_SCANCODE_APOSTROPHE;
    case GLFW_KEY_COMMA: return SDL_SCANCODE_COMMA;
    case GLFW_KEY_MINUS: return SDL_SCANCODE_MINUS;
    case GLFW_KEY_PERIOD: return SDL_SCANCODE_PERIOD;
    case GLFW_KEY_SLASH: return SDL_SCANCODE_SLASH;
    case GLFW_KEY_SEMICOLON: return SDL_SCANCODE_SEMICOLON;
    case GLFW_KEY_EQUAL: return SDL_SCANCODE_EQUALS;
    case GLFW_KEY_LEFT_BRACKET: return SDL_SCANCODE_LEFTBRACKET;
    case GLFW_KEY_BACKSLASH: return SDL_SCANCODE_BACKSLASH;
    case GLFW_KEY_RIGHT_BRACKET: return SDL_SCANCODE_RIGHTBRACKET;
    case GLFW_KEY_GRAVE_ACCENT: return SDL_SCANCODE_GRAVE;
    case GLFW_KEY_ESCAPE: return SDL_SCANCODE_ESCAPE;
    case GLFW_KEY_ENTER: return SDL_SCANCODE_RETURN;
    case GLFW_KEY_TAB: return SDL_SCANCODE_TAB;
    case GLFW_KEY_BACKSPACE: return SDL_SCANCODE_BACKSPACE;
    case GLFW_KEY_INSERT: return SDL_SCANCODE_INSERT;
    case GLFW_KEY_DELETE: return SDL_SCANCODE_DELETE;
    case GLFW_KEY_RIGHT: return SDL_SCANCODE_RIGHT;
    case GLFW_KEY_LEFT: return SDL_SCANCODE_LEFT;
    case GLFW_KEY_DOWN: return SDL_SCANCODE_DOWN;
    case GLFW_KEY_UP: return SDL_SCANCODE_UP;
    case GLFW_KEY_PAGE_UP: return SDL_SCANCODE_PAGEUP;
    case GLFW_KEY_PAGE_DOWN: return SDL_SCANCODE_PAGEDOWN;
    case GLFW_KEY_HOME: return SDL_SCANCODE_HOME;
    case GLFW_KEY_END: return SDL_SCANCODE_END;
    case GLFW_KEY_CAPS_LOCK: return SDL_SCANCODE_CAPSLOCK;
    case GLFW_KEY_SCROLL_LOCK: return SDL_SCANCODE_SCROLLLOCK;
    case GLFW_KEY_NUM_LOCK: return SDL_SCANCODE_NUMLOCKCLEAR;
    case GLFW_KEY_PRINT_SCREEN: return SDL_SCANCODE_PRINTSCREEN;
    case GLFW_KEY_PAUSE: return SDL_SCANCODE_PAUSE;
    case GLFW_KEY_KP_0: return SDL_SCANCODE_KP_0;
    case GLFW_KEY_KP_DECIMAL: return SDL_SCANCODE_KP_PERIOD;
    case GLFW_KEY_KP_DIVIDE: return SDL_SCANCODE_KP_DIVIDE;
    case GLFW_KEY_KP_MULTIPLY: return SDL_SCANCODE_KP_MULTIPLY;
    case GLFW_KEY_KP_SUBTRACT: return SDL_SCANCODE_KP_MINUS;
    case GLFW_KEY_KP_ADD: return SDL_SCANCODE_KP_PLUS;
    case GLFW_KEY_KP_ENTER: return SDL_SCANCODE_KP_ENTER;
    case GLFW_KEY_LEFT_SHIFT: return SDL_SCANCODE_LSHIFT;
    case GLFW_KEY_LEFT_CONTROL: return SDL_SCANCODE_LCTRL;
    case GLFW_KEY_LEFT_ALT: return SDL_SCANCODE_LALT;
    case GLFW_KEY_LEFT_SUPER: return SDL_SCANCODE_LGUI;
    case GLFW_KEY_RIGHT_SHIFT: return SDL_SCANCODE_RSHIFT;
    case GLFW_KEY_RIGHT_CONTROL: return SDL_SCANCODE_RCTRL;
    case GLFW_KEY_RIGHT_ALT: return SDL_SCANCODE_RALT;
    case GLFW_KEY_RIGHT_SUPER: return SDL_SCANCODE_RGUI;
    case GLFW_KEY_MENU: return SDL_SCANCODE_APPLICATION;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}

static void OnKey(GLFWwindow *window, int key, int scancode, int action, int mods)
{
    SDL_Scancode mapped = BanditScancode(key);
    if (mapped != SDL_SCANCODE_UNKNOWN) {
        SDL_SendKeyboardKey(0, SDL_DEFAULT_KEYBOARD_ID, scancode, mapped, action != GLFW_RELEASE);
    }
}

static void OnChar(GLFWwindow *window, unsigned int codepoint)
{
    char utf8[5];
    *SDL_UCS4ToUTF8(codepoint, utf8) = '\0';
    SDL_SendKeyboardText(utf8);
}

static void OnCursor(GLFWwindow *window, double x, double y)
{
    SDL_SendMouseMotion(0, sdl_window, SDL_DEFAULT_MOUSE_ID, relative_mouse,
                        (float)(relative_mouse ? x - cursor_x : x),
                        (float)(relative_mouse ? y - cursor_y : y));
    cursor_x = x;
    cursor_y = y;
}

static void OnButton(GLFWwindow *window, int button, int action, int mods)
{
    static const Uint8 buttons[] = { SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2 };
    if (button >= 0 && button < SDL_arraysize(buttons)) {
        if (button < 3) physical_buttons[button] = action != GLFW_RELEASE;
        if ((button == GLFW_MOUSE_BUTTON_LEFT && (pad_actions & BP_PRIMARY)) ||
            (button == GLFW_MOUSE_BUTTON_RIGHT && (pad_actions & BP_SECONDARY))) return;
        SDL_SendMouseButton(0, sdl_window, SDL_DEFAULT_MOUSE_ID, buttons[button], action != GLFW_RELEASE);
    }
}

static void OnScroll(GLFWwindow *window, double x, double y)
{
    SDL_SendMouseWheel(0, sdl_window, SDL_DEFAULT_MOUSE_ID, (float)x, (float)y, SDL_MOUSEWHEEL_NORMAL);
}

static void OnFocus(GLFWwindow *window, int focused)
{
    SDL_SetKeyboardFocus(focused ? sdl_window : NULL);
    SDL_SetMouseFocus(focused ? sdl_window : NULL);
}

static void OnSize(GLFWwindow *window, int w, int h)
{
    SDL_SendWindowEvent(sdl_window, SDL_EVENT_WINDOW_RESIZED, w, h);
}

static void OnFramebufferSize(GLFWwindow *window, int w, int h)
{
    SDL_SendWindowEvent(sdl_window, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, w, h);
}

static void OnDrop(GLFWwindow *window, int count, const char **files)
{
    for (int i = 0; i < count; ++i) SDL_SendDropFile(sdl_window, NULL, files[i]);
    SDL_SendDropComplete(sdl_window);
}

static bool BanditVideoInit(SDL_VideoDevice *device)
{
    if (!glfwInit()) return SDL_SetError("Bandit CoreWindow initialization failed");

    const GLFWvidmode *mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
    if (!mode || mode->width <= 0 || mode->height <= 0) {
        glfwTerminate();
        return SDL_SetError("Bandit CoreWindow did not report a display mode");
    }
    SDL_DisplayMode desktop;
    SDL_zero(desktop);
    desktop.format = SDL_PIXELFORMAT_XRGB8888;
    desktop.w = mode->width;
    desktop.h = mode->height;
    desktop.refresh_rate = (float)mode->refreshRate;
    SDL_DisplayID id = SDL_AddBasicVideoDisplay(&desktop);
    if (!id) {
        glfwTerminate();
        return false;
    }
    SDL_AddFullscreenDisplayMode(SDL_GetVideoDisplay(id), &desktop);
    return true;
}

static void BanditVideoQuit(SDL_VideoDevice *device)
{
    /* Do not glfwTerminate: Mesa already owns the CoreWindow swapchain. Tearing
     * it down while the JVM is still running native-kills the UWP process. */
    (void)device;
}

static bool BanditCreateWindow(SDL_VideoDevice *device, SDL_Window *window, SDL_PropertiesID props)
{
    if (glfw_window) return SDL_SetError("Bandit uses one Xbox CoreWindow");
    glfw_window = glfwCreateWindow(window->w, window->h, window->title, NULL, NULL);
    if (!glfw_window) return SDL_SetError("Bandit could not create the CoreWindow GL context");

    sdl_window = window;
    relative_mouse = false;
    closed = false;
    SDL_zero(controller);
    SDL_zeroa(physical_buttons);
    pad_actions = 0;
    // GLFW starts in disabled mode. The first menu may never request a
    // relative-mode transition, so explicitly enable the native arrow.
    glfwSetInputMode(glfw_window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    glfwGetWindowSize(glfw_window, &window->w, &window->h);
    glfwSetKeyCallback(glfw_window, OnKey);
    glfwSetCharCallback(glfw_window, OnChar);
    glfwSetCursorPosCallback(glfw_window, OnCursor);
    glfwSetMouseButtonCallback(glfw_window, OnButton);
    glfwSetScrollCallback(glfw_window, OnScroll);
    glfwSetWindowFocusCallback(glfw_window, OnFocus);
    glfwSetWindowSizeCallback(glfw_window, OnSize);
    glfwSetFramebufferSizeCallback(glfw_window, OnFramebufferSize);
    glfwSetDropCallback(glfw_window, OnDrop);
    glfwSetCursorPos(glfw_window, window->w * 0.5, window->h * 0.5);
    OnFocus(glfw_window, glfwGetWindowAttrib(glfw_window, GLFW_FOCUSED));
    return true;
}

static void BanditDestroyWindow(SDL_VideoDevice *device, SDL_Window *window)
{
    if (window != sdl_window) return;
    glfwSetKeyCallback(glfw_window, NULL);
    glfwSetCharCallback(glfw_window, NULL);
    glfwSetCursorPosCallback(glfw_window, NULL);
    glfwSetMouseButtonCallback(glfw_window, NULL);
    glfwSetScrollCallback(glfw_window, NULL);
    glfwSetWindowFocusCallback(glfw_window, NULL);
    glfwSetWindowSizeCallback(glfw_window, NULL);
    glfwSetFramebufferSizeCallback(glfw_window, NULL);
    glfwSetDropCallback(glfw_window, NULL);
    glfwDestroyWindow(glfw_window);
    glfw_window = NULL;
    sdl_window = NULL;
}

static void BanditSendKey(SDL_Scancode scancode, bool down)
{
    SDL_SendKeyboardKey(0, SDL_DEFAULT_KEYBOARD_ID, 0, scancode, down);
}

static void BanditPumpGamepad(void)
{
    GLFWgamepadstate pad = {0};
    const int connected = glfwGetGamepadState(GLFW_JOYSTICK_1, &pad);
    if (!connected && !controller.connected) return;
    static const unsigned mapping[15] = {
        BP_A, BP_B, BP_X, BP_Y, BP_LB, BP_RB, BP_VIEW, BP_MENU, 0,
        BP_LS, BP_RS, BP_UP, BP_RIGHT, BP_DOWN, BP_LEFT
    };
    unsigned buttons = 0;
    for (int i = 0; i < 15; ++i) if (pad.buttons[i]) buttons |= mapping[i];
    const BanditPadFrame f = BanditReadPad(&controller, glfwGetTime(), connected, relative_mouse,
        sdl_window->h, buttons, pad.axes[0], pad.axes[1], pad.axes[2], pad.axes[3],
        (pad.axes[4] + 1) * 0.5f, (pad.axes[5] + 1) * 0.5f);
    if (f.dx || f.dy) {
        if (relative_mouse) {
            SDL_SendMouseMotion(0, sdl_window, SDL_DEFAULT_MOUSE_ID, true, (float)f.dx, (float)f.dy);
        } else {
            // The shim dispatches OnCursor and moves the system pointer together.
            glfwSetCursorPos(glfw_window, SDL_clamp(cursor_x + f.dx, 0, sdl_window->w - 1),
                             SDL_clamp(cursor_y + f.dy, 0, sdl_window->h - 1));
        }
    }
    const unsigned changed = f.actions ^ pad_actions;
    static const struct { unsigned action; SDL_Scancode code; } keys[] = {
        {BP_FORWARD, SDL_SCANCODE_W}, {BP_BACK, SDL_SCANCODE_S},
        {BP_STRAFE_L, SDL_SCANCODE_A}, {BP_STRAFE_R, SDL_SCANCODE_D},
        {BP_JUMP, SDL_SCANCODE_SPACE}, {BP_SPRINT, SDL_SCANCODE_LCTRL},
        {BP_SNEAK, SDL_SCANCODE_LSHIFT}, {BP_INV, SDL_SCANCODE_E},
        {BP_DROP, SDL_SCANCODE_Q}, {BP_PAUSE, SDL_SCANCODE_ESCAPE},
        {BP_CHAT, SDL_SCANCODE_T}, {BP_CONFIG, SDL_SCANCODE_RSHIFT}
    };
    for (int i = 0; i < SDL_arraysize(keys); ++i) {
        if (changed & keys[i].action) BanditSendKey(keys[i].code, (f.actions & keys[i].action) != 0);
    }
    if ((changed & BP_PRIMARY) && !physical_buttons[GLFW_MOUSE_BUTTON_LEFT])
        SDL_SendMouseButton(0, sdl_window, SDL_DEFAULT_MOUSE_ID, SDL_BUTTON_LEFT, (f.actions & BP_PRIMARY) != 0);
    if ((changed & BP_SECONDARY) && !physical_buttons[GLFW_MOUSE_BUTTON_RIGHT])
        SDL_SendMouseButton(0, sdl_window, SDL_DEFAULT_MOUSE_ID, SDL_BUTTON_RIGHT, (f.actions & BP_SECONDARY) != 0);
    if (f.scroll)
        SDL_SendMouseWheel(0, sdl_window, SDL_DEFAULT_MOUSE_ID, 0.0f, (float)f.scroll, SDL_MOUSEWHEEL_NORMAL);
    pad_actions = f.actions;
}

static void BanditPumpEvents(SDL_VideoDevice *device)
{
    if (!glfw_window) return;
    glfwPollEvents();
    BanditPumpGamepad();
    if (!closed && glfwWindowShouldClose(glfw_window)) {
        closed = true;
        SDL_SendWindowEvent(sdl_window, SDL_EVENT_WINDOW_CLOSE_REQUESTED, 0, 0);
    }
}

static bool BanditRelativeMouse(bool enabled)
{
    if (!glfw_window) return SDL_SetError("No Bandit CoreWindow for relative mouse mode");
    glfwSetInputMode(glfw_window, GLFW_CURSOR, enabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    glfwGetCursorPos(glfw_window, &cursor_x, &cursor_y);
    relative_mouse = enabled;
    if (!enabled && sdl_window) {
        glfwSetCursorPos(glfw_window, sdl_window->w * 0.5, sdl_window->h * 0.5);
    }
    return true;
}

static bool BanditWarpMouse(SDL_Window *window, float x, float y)
{
    glfwSetCursorPos(glfw_window, x, y);
    return true;
}

static void BanditWindowPixels(SDL_VideoDevice *device, SDL_Window *window, int *w, int *h)
{
    glfwGetFramebufferSize(glfw_window, w, h);
}

// Pylon requests desktop changes even on a fixed-size CoreWindow. Complete the
// requests with the actual window geometry and keep the installed tile icon.
static bool BanditWindowPosition(SDL_VideoDevice *device, SDL_Window *window)
{
    window->last_position_pending = false;
    SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_MOVED, 0, 0);
    return true;
}

static void BanditWindowSize(SDL_VideoDevice *device, SDL_Window *window)
{
    int w, h;
    glfwGetWindowSize(glfw_window, &w, &h);
    window->last_size_pending = false;
    SDL_SendWindowEvent(window, SDL_EVENT_WINDOW_RESIZED, w, h);
}

static bool BanditWindowIcon(SDL_VideoDevice *device, SDL_Window *window, SDL_Surface *icon)
{
    return true;
}

static void BanditShowWindow(SDL_VideoDevice *device, SDL_Window *window)
{
    glfwShowWindow(glfw_window);
    OnFocus(glfw_window, glfwGetWindowAttrib(glfw_window, GLFW_FOCUSED));
}

static bool BanditLoadGl(SDL_VideoDevice *device, const char *path)
{
    /* The package's GLFW shim owns the OpenGL driver and its lifetime. */
    return true;
}

static SDL_FunctionPointer BanditGlProc(SDL_VideoDevice *device, const char *name)
{
    return (SDL_FunctionPointer)glfwGetProcAddress(name);
}

static SDL_GLContext BanditCreateGl(SDL_VideoDevice *device, SDL_Window *window)
{
    /* glfwCreateWindow already owns the Mesa/D3D12 context. Pylon still
     * calls SDL_GL_CreateContext; returning NULL here blacks the screen
     * and kills the in-process JVM. Reuse the existing CoreWindow context. */
    if (glfwGetCurrentContext() != glfw_window) {
        glfwMakeContextCurrent(glfw_window);
    }
    if (glfwGetCurrentContext() != glfw_window) {
        SDL_SetError("Bandit could not make the CoreWindow GL context current");
        return NULL;
    }
    return (SDL_GLContext)glfw_window;
}

static bool BanditMakeCurrent(SDL_VideoDevice *device, SDL_Window *window, SDL_GLContext context)
{
    GLFWwindow *requested = context ? glfw_window : NULL;
    glfwMakeContextCurrent(requested);
    return glfwGetCurrentContext() == requested || SDL_SetError("Could not switch the Bandit GL context");
}

static bool BanditDestroyGl(SDL_VideoDevice *device, SDL_GLContext context)
{
    (void)device;
    (void)context;
    return true;
}

static bool BanditSwap(SDL_VideoDevice *device, SDL_Window *window)
{
    glfwSwapBuffers(glfw_window);
    return true;
}

static bool BanditSetSwapInterval(SDL_VideoDevice *device, int interval)
{
    glfwSwapInterval(interval);
    swap_interval = interval;
    return true;
}

static bool BanditGetSwapInterval(SDL_VideoDevice *device, int *interval)
{
    *interval = swap_interval;
    return true;
}

static bool BanditSetClipboard(SDL_VideoDevice *device, const char *text)
{
    glfwSetClipboardString(glfw_window, text);
    return true;
}

static char *BanditGetClipboard(SDL_VideoDevice *device)
{
    const char *text = glfwGetClipboardString(glfw_window);
    return SDL_strdup(text ? text : "");
}

static void BanditDeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static SDL_VideoDevice *BanditCreateDevice(void)
{
    SDL_VideoDevice *device = SDL_calloc(1, sizeof(*device));
    if (!device) return NULL;
    device->VideoInit = BanditVideoInit;
    device->VideoQuit = BanditVideoQuit;
    device->CreateSDLWindow = BanditCreateWindow;
    device->DestroyWindow = BanditDestroyWindow;
    device->GetWindowSizeInPixels = BanditWindowPixels;
    device->SetWindowPosition = BanditWindowPosition;
    device->SetWindowSize = BanditWindowSize;
    device->SetWindowIcon = BanditWindowIcon;
    device->ShowWindow = BanditShowWindow;
    device->RaiseWindow = BanditShowWindow;
    device->PumpEvents = BanditPumpEvents;
    device->GL_LoadLibrary = BanditLoadGl;
    device->GL_GetProcAddress = BanditGlProc;
    device->GL_CreateContext = BanditCreateGl;
    device->GL_MakeCurrent = BanditMakeCurrent;
    device->GL_DestroyContext = BanditDestroyGl;
    device->GL_SwapWindow = BanditSwap;
    device->GL_SetSwapInterval = BanditSetSwapInterval;
    device->GL_GetSwapInterval = BanditGetSwapInterval;
    device->SetClipboardText = BanditSetClipboard;
    device->GetClipboardText = BanditGetClipboard;
    device->free = BanditDeleteDevice;
    SDL_GetMouse()->SetRelativeMouseMode = BanditRelativeMouse;
    SDL_GetMouse()->WarpMouse = BanditWarpMouse;
    return device;
}

VideoBootStrap OFFSCREEN_bootstrap = {
    "bandit", "Bandit Launcher Xbox CoreWindow",
    BanditCreateDevice, NULL, false
};

#endif
