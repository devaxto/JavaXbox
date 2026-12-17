#include "minecraft_launch.h"

#include "app_globals.h"
#include "crash_report.h"
#include "launch_internal.h"
#include "loader.h"
#include "loader_common.h"
#include "launch_diagnostics.h"
#include "neoforge.h"
#include "launcher_common.h"
#include "mod_defaults.h"
#include "mods_browser.h"
#include "profiles.h"
#include "runtime_manager.h"
#include "telemetry.h"

#include <jni.h>
#ifndef JNI_VERSION_21
// Host builds may use older JDK headers; the packaged runtime is still Java 21+.
#define JNI_VERSION_21 0x00150000
#endif
#include <roapi.h>
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <errno.h>
#include <cstring>
#if defined(_M_X64)
#include <intrin.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#include <roapi.h>
#include <wrl.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.applicationmodel.core.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.ui.core.h>

#include "third_party/miniz/miniz.h"

using namespace Microsoft::WRL;
using Microsoft::WRL::Wrappers::HStringReference;
using namespace ABI::Windows::ApplicationModel::Core;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Foundation::Collections;
using namespace ABI::Windows::UI::Core;

typedef jint(JNICALL* JNI_CreateJavaVM_t)(JavaVM**, void**, void*);

// hotspot allows one vm per process and refuses forever after DestroyJavaVM, so a failed launch
// leaves the process unable to start anything else. JNI_CreateJavaVM answers -1 or -5 and the
// user just sees a launch that did nothing
static bool g_embeddedJvmUsed = false;

bool EmbeddedJvmAlreadyUsed() {
    return g_embeddedJvmUsed;
}

static void DestroyEmbeddedJvm(JavaVM*& vm, JNIEnv*& env) {
    if (!vm) return;
    vm->DestroyJavaVM();
    vm = nullptr;
    env = nullptr;
    WriteLog(L"Embedded JVM destroyed after launch preparation failure");
}

static constexpr wchar_t kEGLNativeWindowTypeProperty[] = L"EGLNativeWindowTypeProperty";

static unsigned long long ShimPresentedFrames() {
    using ReaderFn = unsigned long long (*)();
    static ReaderFn reader = nullptr;
    // Include both Legacy Fabric and stock LWJGL2 module names.
    if (!reader) {
        const wchar_t* names[] = { kOneClientLwjglDll, L"glfw.dll", L"lwjgl64.dll", L"lwjgl.dll" };
        for (const wchar_t* name : names) {
            HMODULE shim = GetModuleHandleW(name);
            if (!shim) continue;
            reader = reinterpret_cast<ReaderFn>(GetProcAddress(shim, "BanditShimPresentedFrames"));
            if (reader) break;
        }
    }
    return reader ? reader() : 0ull;
}

static volatile LONG g_logTailerRunning = 0;
static HANDLE g_logTailerThreads[8] = {};
static int g_logTailerThreadCount = 0;
static HANDLE g_redirectedStdoutHandle = INVALID_HANDLE_VALUE;
static HANDLE g_redirectedStderrHandle = INVALID_HANDLE_VALUE;

static const ULONGLONG kLogTailerFastWindowMs = 120000;
static const DWORD kLogTailerFastPollMs = 250;
static const DWORD kLogTailerIdlePollMs = 2000;

static constexpr char kPlayableMarker[] = "banditvault:playable";

struct LogTailerConfig {
    std::wstring path;
    std::wstring label;
};
static std::wstring TailTextForUi(const std::wstring& text, size_t maxLines = 14, size_t maxChars = 4200) {
    if (text.empty()) return L"Waiting for pre-launch log output...";

    size_t end = text.size();
    while (end > 0 && (text[end - 1] == L'\r' || text[end - 1] == L'\n')) {
        --end;
    }
    size_t start = end;
    size_t lines = 0;
    while (start > 0 && lines < maxLines) {
        --start;
        if (text[start] == L'\n') {
            ++lines;
        }
    }
    if (lines >= maxLines && start < end) {
        ++start;
    }
    if (end > start && end - start > maxChars) {
        start = end - maxChars;
        while (start < end && text[start] != L'\n') {
            ++start;
        }
        if (start < end) {
            ++start;
        }
    }

    std::wstring tail = text.substr(start, end - start);
    tail.erase(std::remove(tail.begin(), tail.end(), L'\r'), tail.end());
    for (wchar_t& ch : tail) {
        if (ch == L'\t') ch = L' ';
    }
    if (tail.empty()) return L"Waiting for pre-launch log output...";

    // The launch panel is not interactive, so keep each logical log line to one
    // visual row. Very long paths otherwise wrap and hide the newest entries.
    constexpr size_t maxLineChars = 150;
    std::wstring compact;
    size_t lineStart = 0;
    while (lineStart <= tail.size()) {
        size_t lineEnd = tail.find(L'\n', lineStart);
        if (lineEnd == std::wstring::npos) lineEnd = tail.size();
        std::wstring line = tail.substr(lineStart, lineEnd - lineStart);
        if (line.size() > maxLineChars) {
            constexpr size_t headChars = 96;
            constexpr size_t tailChars = maxLineChars - headChars - 5;
            line = line.substr(0, headChars) + L" ... " + line.substr(line.size() - tailChars);
        }
        if (!compact.empty()) compact += L'\n';
        compact += line;
        if (lineEnd >= tail.size()) break;
        lineStart = lineEnd + 1;
    }
    return compact.empty() ? L"Waiting for pre-launch log output..." : compact;
}

std::wstring ReadLaunchLogTailForUi(const std::vector<std::wstring>& paths, size_t maxLines) {
    for (const std::wstring& path : paths) {
        std::wstring text;
        if (ReadTextFile(path, text) && !text.empty()) {
            return TailTextForUi(text, maxLines);
        }
    }
    return L"Waiting for pre-launch log output...";
}

static bool FileContains(const std::wstring& path, const wchar_t* needle) {
    if (!needle || !*needle) return false;
    std::wstring text;
    if (!ReadTextFile(path, text) || text.empty()) return false;
    return text.find(needle) != std::wstring::npos;
}

LaunchUiSnapshot BuildLaunchUiSnapshot(
    const std::vector<std::wstring>& launchLogPaths,
    const std::wstring& glfwLogPath,
    const std::wstring& latestLogPath,
    const std::wstring& loaderLabel) {
    LaunchUiSnapshot snap;
    snap.logTail = ReadLaunchLogTailForUi(launchLogPaths);
    snap.status = L"Starting Minecraft";
    snap.detail = loaderLabel.empty()
        ? L"Preparing the Java runtime and launch files."
        : (L"Preparing " + loaderLabel + L" and the Java runtime.");
    snap.progress = 0.12f;

    std::wstring mcLaunch;
    for (const std::wstring& path : launchLogPaths) {
        std::wstring text;
        if (ReadTextFile(path, text) && !text.empty()) {
            mcLaunch = std::move(text);
            break;
        }
    }

    if (!mcLaunch.empty()) {
        if (mcLaunch.find(L"Launching embedded JVM") != std::wstring::npos) {
            snap.progress = 0.22f;
            snap.status = L"Starting Java runtime";
            snap.detail = L"The embedded JVM is loading.";
        }
        if (mcLaunch.find(L"JNI_CreateJavaVM") != std::wstring::npos) {
            snap.progress = (std::max)(snap.progress, 0.34f);
            snap.status = L"Starting Java runtime";
            snap.detail = L"Java is online. Loader startup comes next.";
        }
        if (mcLaunch.find(L"Invoking ") != std::wstring::npos) {
            snap.progress = (std::max)(snap.progress, 0.50f);
            snap.status = loaderLabel.empty() ? L"Loading Minecraft" : (L"Loading " + loaderLabel);
            snap.detail = L"Mods and libraries are being prepared. First launch can take a while.";
        }
        if (mcLaunch.find(L"NeoForge") != std::wstring::npos &&
            mcLaunch.find(L"deploy") != std::wstring::npos) {
            snap.progress = (std::max)(snap.progress, 0.42f);
            snap.status = L"Preparing NeoForge";
            snap.detail = L"NeoForge client files are being prepared.";
        }
    }

    std::wstring latest;
    if (ReadTextFile(latestLogPath, latest) && latest.size() > 180) {
        snap.progress = (std::max)(snap.progress, 0.58f);
        if (!snap.graphicsReady) {
            snap.status = L"Bootstrapping Minecraft";
            snap.detail = L"Minecraft is initializing in the background.";
        }
    }

    if (FileContains(glfwLogPath, L"glfwInit OK")) {
        snap.graphicsReady = true;
        snap.progress = (std::max)(snap.progress, 0.86f);
        snap.status = L"Opening Minecraft";
        snap.detail = L"Graphics are starting. The Mojang loading screen should appear shortly.";
    }
    if (FileContains(glfwLogPath, L"glfwCreateWindow")) {
        snap.graphicsReady = true;
        snap.progress = (std::max)(snap.progress, 0.93f);
        snap.status = L"Opening Minecraft";
        snap.detail = L"The game window is ready. Minecraft should take over any moment.";
    }

    return snap;
}
static void LogTextFileTail(const std::wstring& path, const wchar_t* label, DWORD maxBytes = 16384) {
    int fd = -1;
    errno_t openErr = _wsopen_s(&fd, path.c_str(), _O_RDONLY | _O_BINARY, _SH_DENYNO, _S_IREAD);
    if (openErr != 0 || fd < 0) {
        WriteLogF(L"%s unavailable: %s errno=%d winerr=%u", label ? label : L"log file", path.c_str(), openErr, GetLastError());
        return;
    }

    const __int64 size = _lseeki64(fd, 0, SEEK_END);
    if (size <= 0) {
        _close(fd);
        WriteLogF(L"%s empty: %s", label ? label : L"log file", path.c_str());
        return;
    }

    const DWORD bytesToRead = static_cast<DWORD>(size < maxBytes ? size : maxBytes);
    _lseeki64(fd, size - bytesToRead, SEEK_SET);

    std::string data(bytesToRead, '\0');
    const int bytesRead = _read(fd, data.data(), bytesToRead);
    _close(fd);
    if (bytesRead <= 0) {
        WriteLogF(L"%s read failed: %s errno=%d", label ? label : L"log file", path.c_str(), errno);
        return;
    }

    data.resize(static_cast<size_t>(bytesRead));
    for (char& ch : data) {
        if (ch == '\0') ch = ' ';
    }

    const int wideLen = MultiByteToWideChar(CP_UTF8, 0, data.c_str(), static_cast<int>(data.size()), nullptr, 0);
    std::wstring wide;
    if (wideLen > 0) {
        wide.resize(wideLen);
        MultiByteToWideChar(CP_UTF8, 0, data.c_str(), static_cast<int>(data.size()), wide.data(), wideLen);
    } else {
        wide = a2w(data.c_str());
    }

    WriteLogF(L"%s tail (%u bytes):\n%s", label ? label : L"log file", static_cast<unsigned>(bytesRead), wide.c_str());
}

static void LogUtf8Chunk(const std::wstring& label, const char* data, DWORD length) {
    if (!data || length == 0) return;

    UINT codePage = CP_UTF8;
    int wideLen = MultiByteToWideChar(codePage, 0, data, static_cast<int>(length), nullptr, 0);
    if (wideLen <= 0) {
        codePage = CP_ACP;
        wideLen = MultiByteToWideChar(codePage, 0, data, static_cast<int>(length), nullptr, 0);
    }
    if (wideLen <= 0) return;

    std::wstring wide(static_cast<size_t>(wideLen), L'\0');
    MultiByteToWideChar(codePage, 0, data, static_cast<int>(length), wide.data(), wideLen);
    for (wchar_t& ch : wide) {
        if (ch == L'\0') ch = L' ';
    }

    while (!wide.empty() && (wide.back() == L'\r' || wide.back() == L'\n')) {
        wide.pop_back();
    }
    if (!wide.empty()) {
        WriteLogF(L"%s:\n%s", label.empty() ? L"log" : label.c_str(), wide.c_str());
    }
}

static DWORD WINAPI LogTailerThreadProc(LPVOID param) {
    std::wstring path;
    std::wstring label;
    if (param) {
        LogTailerConfig* config = static_cast<LogTailerConfig*>(param);
        path = config->path;
        label = config->label;
        delete config;
    }

    LARGE_INTEGER offset = {};
    char buffer[4096];
    bool attached = false;
    // keep enough overlap for a marker split across reads
    const bool watchPlayable = (label == L"xbox_compat.log");
    bool playableSent = false;
    std::string carry;
    // 5 tailers at 250ms is 20 file opens a second against files the jvm is writing
    ULONGLONG startedAt = GetTickCount64();

    while (InterlockedCompareExchange(&g_logTailerRunning, 1, 1) == 1) {
        HANDLE file = CreateFile2(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            OPEN_EXISTING,
            nullptr);

        if (file != INVALID_HANDLE_VALUE) {
            if (!attached) {
                WriteLogF(L"log tailer attached: %s -> %s", label.c_str(), path.c_str());
                attached = true;
            }

            LARGE_INTEGER fileSize = {};
            if (GetFileSizeEx(file, &fileSize)) {
                if (offset.QuadPart > fileSize.QuadPart) {
                    offset.QuadPart = 0;
                }

                SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
                for (;;) {
                    DWORD bytesRead = 0;
                    if (!ReadFile(file, buffer, sizeof(buffer), &bytesRead, nullptr) || bytesRead == 0) {
                        break;
                    }
                    offset.QuadPart += bytesRead;
                    if (watchPlayable && !playableSent) {
                        carry.append(buffer, bytesRead);
                        if (carry.find(kPlayableMarker) != std::string::npos) {
                            playableSent = true;
                            carry.clear();
                            telemetry::SendPlayable();
                        } else if (carry.size() > 1024) {
                            carry.erase(0, carry.size() - 64);
                        }
                    }
                    LogUtf8Chunk(label, buffer, bytesRead);
                }
            }
            CloseHandle(file);
        }

        const bool stillStarting = (GetTickCount64() - startedAt) < kLogTailerFastWindowMs;
        Sleep(stillStarting ? kLogTailerFastPollMs : kLogTailerIdlePollMs);
    }

    return 0;
}

static void StartOneLogTailer(const LogTailerConfig& config) {
    if (config.path.empty() ||
        g_logTailerThreadCount >= static_cast<int>(sizeof(g_logTailerThreads) / sizeof(g_logTailerThreads[0]))) {
        return;
    }

    LogTailerConfig* threadConfig = new (std::nothrow) LogTailerConfig(config);
    if (!threadConfig) {
        WriteLogF(L"Failed to allocate log tailer config for %s", config.label.c_str());
        return;
    }

    HANDLE thread = CreateThread(nullptr, 0, LogTailerThreadProc, threadConfig, 0, nullptr);
    if (!thread) {
        delete threadConfig;
        WriteLogF(L"Failed to start log tailer for %s err=%u", config.label.c_str(), GetLastError());
        return;
    }

    g_logTailerThreads[g_logTailerThreadCount++] = thread;
}

static bool StartLogTailers(const std::vector<LogTailerConfig>& configs) {
    if (configs.empty()) return false;
    if (InterlockedCompareExchange(&g_logTailerRunning, 1, 0) != 0) return false;

    g_logTailerThreadCount = 0;
    for (const auto& config : configs) {
        StartOneLogTailer(config);
    }

    if (g_logTailerThreadCount == 0) {
        InterlockedExchange(&g_logTailerRunning, 0);
        return false;
    }

    WriteLogF(L"started %d log tailer(s)", g_logTailerThreadCount);
    return true;
}

static void StopLogTailers() {
    if (InterlockedExchange(&g_logTailerRunning, 0) == 0) return;
    for (int i = 0; i < g_logTailerThreadCount; ++i) {
        if (!g_logTailerThreads[i]) continue;
        WaitForSingleObject(g_logTailerThreads[i], 1000);
        CloseHandle(g_logTailerThreads[i]);
        g_logTailerThreads[i] = NULL;
    }
    g_logTailerThreadCount = 0;
}

struct LogTailerGuard {
    bool active;

    explicit LogTailerGuard(bool started) : active(started) {}
    ~LogTailerGuard() {
        if (active) {
            StopLogTailers();
        }
    }
};
void CollectJars(const std::wstring& dir, std::vector<std::wstring>& jars) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            CollectJars(full, jars);
        } else {
            size_t len = wcslen(fd.cFileName);
            if (len > 4 && _wcsicmp(fd.cFileName + len - 4, L".jar") == 0) {
                if (!wcsstr(fd.cFileName, L"sources") && !wcsstr(fd.cFileName, L"javadoc")) {
                    jars.push_back(full);
                }
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static std::wstring FileUriFromPath(const std::wstring& path) {
    const std::wstring normalized = fwd(path);
    if (normalized.empty()) return L"file:///";

    std::wstring uri = L"file:///";
    for (wchar_t c : normalized) {
        switch (c) {
        case L' ':
            uri += L"%20";
            break;
        case L'#':
            uri += L"%23";
            break;
        case L'%':
            uri += L"%25";
            break;
        case L'?':
            uri += L"%3F";
            break;
        default:
            uri += c;
            break;
        }
    }
    return uri;
}

static bool IsJvmMemoryOption(const std::wstring& arg) {
    const std::wstring trimmed = TrimWhitespace(arg);
    if (trimmed.empty()) return false;
    const std::wstring lower = ToLowerW(trimmed);
    return lower.rfind(L"-xmx", 0) == 0 ||
        lower.rfind(L"-xms", 0) == 0 ||
        lower.rfind(L"-xx:maxram", 0) == 0 ||
        lower.rfind(L"-xx:initialram", 0) == 0 ||
        lower.rfind(L"-xx:heap", 0) == 0;
}

// Upsert key:value lines in Minecraft/OptiFine options files (CRLF or LF).
static void UpsertOptionsKey(std::wstring& text, const wchar_t* key, const wchar_t* value) {
    if (!key || !value) return;
    const std::wstring prefix = std::wstring(key) + L":";
    const std::wstring line = prefix + value;
    std::wstring out;
    out.reserve(text.size() + line.size() + 4);
    bool replaced = false;
    size_t i = 0;
    while (i < text.size()) {
        size_t end = text.find(L'\n', i);
        if (end == std::wstring::npos) end = text.size();
        std::wstring row = text.substr(i, end - i);
        if (!row.empty() && row.back() == L'\r') row.pop_back();
        if (row.rfind(prefix, 0) == 0) {
            if (!replaced) {
                out.append(line);
                out.push_back(L'\n');
                replaced = true;
            }
        } else if (!row.empty()) {
            out.append(row);
            out.push_back(L'\n');
        }
        if (end >= text.size()) break;
        i = end + 1;
    }
    if (!replaced) {
        out.append(line);
        out.push_back(L'\n');
    }
    text.swap(out);
}

// The desktop OSHI registry probe needs JNA. Read the CPU exposed by the Xbox VM instead.
static std::string OneClientCpuName() {
#if defined(_M_X64)
    int regs[4] = {};
    __cpuid(regs, static_cast<int>(0x80000000u));
    if (static_cast<unsigned>(regs[0]) >= 0x80000004u) {
        char brand[49] = {};
        for (unsigned i = 0; i < 3; ++i) {
            __cpuid(regs, static_cast<int>(0x80000002u + i));
            std::memcpy(brand + 16 * i, regs, 16);
        }
        std::string name(brand);
        if (name.find_first_not_of(' ') != std::string::npos) return name;
    }
    __cpuid(regs, 0);
    int vendor[] = { regs[1], regs[3], regs[2], 0 };
    return reinterpret_cast<const char*>(vendor);
#else
    return {};
#endif
}

// Apply once per OneClient profile. Keep later edits from Video Settings.
static void SeedOneClientVideoOptions(const std::wstring& gameDir) {
    const auto marker = gameDir + L"\\config\\bandit-oneclient-video-v2";
    if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    const auto path = gameDir + L"\\options.txt";
    std::wstring options;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        if (!ReadTextFile(path, options) || options.empty() ||
            !CopyFileW(path.c_str(), (path + L".before-oneclient-video-v2").c_str(), TRUE)) {
            WriteLog(L"OneClient: could not back up video settings, keeping current options");
            return;
        }
    }
    // Vanilla 1.8.9 uses 260 for Unlimited. Render directly into the live drawable.
    UpsertOptionsKey(options, L"renderDistance", L"8");
    // Existing players keep their other graphics preferences.
    if (GetFileAttributesW((gameDir + L"\\config\\bandit-oneclient-video-v1").c_str()) == INVALID_FILE_ATTRIBUTES) {
        UpsertOptionsKey(options, L"fancyGraphics", L"false");
        UpsertOptionsKey(options, L"renderClouds", L"false");
        UpsertOptionsKey(options, L"particles", L"2");
        UpsertOptionsKey(options, L"ao", L"0");
        UpsertOptionsKey(options, L"entityShadows", L"false");
        UpsertOptionsKey(options, L"mipmapLevels", L"0");
        UpsertOptionsKey(options, L"useVbo", L"true");
        UpsertOptionsKey(options, L"fboEnable", L"false");
        UpsertOptionsKey(options, L"enableVsync", L"false");
        UpsertOptionsKey(options, L"maxFps", L"260");
    }
    const auto temp = path + L".oneclient.tmp";
    if (!WriteTextFile(temp, options) ||
        !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) ||
        !WriteTextFile(marker, L"v2\n")) {
        WriteLog(L"OneClient: failed to apply or mark video defaults");
        return;
    }
    WriteLog(L"OneClient: 8 chunk render distance applied");
}

// Force Xbox 1.8.9 max-FPS profile at 1080p. Marker bumps re-apply when we tighten defaults.
// maxFps:260 = MC 1.8.9 "Unlimited". Fast Render is forced ON via MC_SOAR_ALLOW_FAST_RENDER.
static void EnsureSoarXboxPerfProfile(const std::wstring& gameDir) {
    const std::wstring markerDir = gameDir + L"\\soar\\cache";
    EnsureDirectoryTree(markerDir);
    const std::wstring marker = markerDir + L"\\xbox-perf-v7.tmp";
    const bool alreadyApplied = GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES;

    const std::wstring optionsPath = gameDir + L"\\options.txt";
    std::wstring options;
    if (!ReadTextFile(optionsPath, options)) options.clear();
    UpsertOptionsKey(options, L"mipmapLevels", L"0");
    UpsertOptionsKey(options, L"fancyGraphics", L"false");
    UpsertOptionsKey(options, L"ao", L"0");
    UpsertOptionsKey(options, L"renderDistance", L"2");
    UpsertOptionsKey(options, L"particles", L"2");
    UpsertOptionsKey(options, L"clouds", L"false");
    UpsertOptionsKey(options, L"entityShadows", L"false");
    UpsertOptionsKey(options, L"useVbo", L"true");
    UpsertOptionsKey(options, L"fboEnable", L"true");
    UpsertOptionsKey(options, L"enableVsync", L"false");
    UpsertOptionsKey(options, L"maxFps", L"260");
    UpsertOptionsKey(options, L"fullscreen", L"true");
    UpsertOptionsKey(options, L"gamma", L"1.0");
    UpsertOptionsKey(options, L"guiScale", L"2");
    UpsertOptionsKey(options, L"renderClouds", L"false");
    UpsertOptionsKey(options, L"snooperEnabled", L"false");
    if (WriteTextFile(optionsPath, options)) {
        WriteLogF(L"Soar Xbox perf options.txt %s (%s)",
            alreadyApplied ? L"refreshed" : L"applied", optionsPath.c_str());
    }

    const std::wstring optionsofPath = gameDir + L"\\optionsof.txt";
    std::wstring ofOpts;
    if (!ReadTextFile(optionsofPath, ofOpts)) ofOpts.clear();
    const struct { const wchar_t* k; const wchar_t* v; } ofKeys[] = {
        // Keep Fast Render OFF on Mesa — true can hard-crash Bandit (in-process JVM).
        {L"ofFastRender", L"false"},
        {L"ofSmoothFps", L"false"},
        {L"ofSmoothWorld", L"false"},
        {L"ofAaLevel", L"0"},
        {L"ofAfLevel", L"1"},
        {L"ofClouds", L"3"},
        {L"ofTrees", L"0"},
        {L"ofRain", L"3"},
        {L"ofDroppedItems", L"1"},
        {L"ofVignette", L"1"},
        {L"ofDynamicLights", L"3"},
        {L"ofBetterGrass", L"3"},
        {L"ofBetterSnow", L"false"},
        {L"ofRenderRegions", L"true"},
        {L"ofChunkUpdates", L"5"},
        {L"ofChunkUpdatesDynamic", L"true"},
        {L"ofLazyChunkLoading", L"true"},
        {L"ofSmartAnimations", L"true"},
        {L"ofAnimatedWater", L"2"},
        {L"ofAnimatedLava", L"2"},
        {L"ofAnimatedFire", L"false"},
        {L"ofAnimatedPortal", L"false"},
        {L"ofAnimatedRedstone", L"false"},
        {L"ofAnimatedExplosion", L"false"},
        {L"ofAnimatedFlame", L"false"},
        {L"ofAnimatedSmoke", L"false"},
        {L"ofVoidParticles", L"false"},
        {L"ofWaterParticles", L"false"},
        {L"ofPortalParticles", L"false"},
        {L"ofPotionParticles", L"false"},
        {L"ofFireworkParticles", L"false"},
        {L"ofDrippingWaterLava", L"false"},
        {L"ofAnimatedTerrain", L"false"},
        {L"ofAnimatedTextures", L"false"},
        {L"ofRainSplash", L"false"},
        {L"ofCustomSky", L"false"},
        {L"ofCustomFonts", L"false"},
        {L"ofCustomColors", L"false"},
        {L"ofCustomItems", L"false"},
        {L"ofCustomEntityModels", L"false"},
        {L"ofCustomGuis", L"false"},
        {L"ofConnectedTextures", L"3"},
        {L"ofNaturalTextures", L"false"},
        {L"ofEmissiveTextures", L"false"},
        {L"ofShowFps", L"false"},
        {L"ofDynamicFov", L"false"},
        {L"ofAlternateBlocks", L"false"},
        {L"ofFastMath", L"true"},
        {L"ofTranslucentBlocks", L"1"},
        {L"ofLagometer", L"false"},
        {L"ofProfiler", L"false"},
        {L"ofShowGlErrors", L"false"},
        {L"ofWeather", L"false"},
        {L"ofSky", L"false"},
        {L"ofStars", L"false"},
        {L"ofSunMoon", L"false"},
        {L"ofSwampColors", L"false"},
        {L"ofRandomEntities", L"false"},
        {L"ofShowCapes", L"false"},
    };
    for (const auto& e : ofKeys) UpsertOptionsKey(ofOpts, e.k, e.v);
    if (WriteTextFile(optionsofPath, ofOpts)) {
        WriteLogF(L"Soar Xbox perf optionsof.txt applied at %s", optionsofPath.c_str());
    }

    WriteTextFile(marker, L"v7\n");
}

void CollectManifestLibraryJars(
    const std::wstring& manifestPath,
    const std::wstring& runtimeRoot,
    const std::wstring& packageDir,
    std::vector<std::wstring>& jars) {
    std::vector<DownloadManifestEntry> entries;
    if (!ReadDownloadManifest(manifestPath, entries)) return;
    for (const auto& e : entries) {
        std::wstring rel = e.relativePath;
        std::replace(rel.begin(), rel.end(), L'\\', L'/');
        for (wchar_t& c : rel) c = static_cast<wchar_t>(towlower(c));
        if (rel.rfind(L"game/libraries/", 0) != 0) continue;
        if (rel.size() < 4 || rel.compare(rel.size() - 4, 4, L".jar") != 0) continue;
        if (rel.find(L"-natives-") != std::wstring::npos) continue;
        if (rel.find(L"-installer.jar") != std::wstring::npos) continue;
        const std::wstring libraryRelative = e.relativePath.substr(wcslen(L"game\\libraries\\"));
        const std::wstring packagedOverride = packageDir + L"\\runtime\\libraries\\" + libraryRelative;
        const std::wstring abs =
            GetFileAttributesW(packagedOverride.c_str()) != INVALID_FILE_ATTRIBUTES
                ? packagedOverride
                : JoinRuntimeRelativePath(runtimeRoot, e.relativePath);
        if (!abs.empty()) jars.push_back(abs);
    }
}

static HANDLE OpenRedirectOutputFile(const std::wstring& path) {
    EnsureDirectoryTree(GetParentDir(path));
    return CreateFile2(
        path.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        CREATE_ALWAYS,
        nullptr);
}

static bool BindCrtFdToHandle(int targetFd, HANDLE fileHandle) {
    if (fileHandle == INVALID_HANDLE_VALUE) return false;

    HANDLE crtHandle = INVALID_HANDLE_VALUE;
    if (!DuplicateHandle(
            GetCurrentProcess(),
            fileHandle,
            GetCurrentProcess(),
            &crtHandle,
            0,
            TRUE,
            DUPLICATE_SAME_ACCESS)) {
        return false;
    }

    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(crtHandle), _O_TEXT);
    if (fd < 0) {
        CloseHandle(crtHandle);
        return false;
    }

    if (_dup2(fd, targetFd) != 0) {
        _close(fd);
        return false;
    }
    _close(fd);
    return true;
}

static bool RedirectStdStreams(const std::wstring& stdoutPath, const std::wstring& stderrPath) {
    if (g_redirectedStdoutHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_redirectedStdoutHandle);
        g_redirectedStdoutHandle = INVALID_HANDLE_VALUE;
    }
    if (g_redirectedStderrHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_redirectedStderrHandle);
        g_redirectedStderrHandle = INVALID_HANDLE_VALUE;
    }

    g_redirectedStdoutHandle = OpenRedirectOutputFile(stdoutPath);
    if (g_redirectedStdoutHandle == INVALID_HANDLE_VALUE) {
        return false;
    }

    g_redirectedStderrHandle = OpenRedirectOutputFile(stderrPath.empty() ? stdoutPath : stderrPath);
    if (g_redirectedStderrHandle == INVALID_HANDLE_VALUE) {
        CloseHandle(g_redirectedStdoutHandle);
        g_redirectedStdoutHandle = INVALID_HANDLE_VALUE;
        return false;
    }

    if (!SetStdHandle(STD_OUTPUT_HANDLE, g_redirectedStdoutHandle) ||
        !SetStdHandle(STD_ERROR_HANDLE, g_redirectedStderrHandle)) {
        return false;
    }

    if (!BindCrtFdToHandle(1, g_redirectedStdoutHandle) ||
        !BindCrtFdToHandle(2, g_redirectedStderrHandle)) {
        return false;
    }

    FILE* out = _fdopen(_dup(1), "w");
    FILE* err = _fdopen(_dup(2), "w");
    if (out) *stdout = *out;
    if (err) *stderr = *err;
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);

    printf("[launcher] stdout redirect probe\n");
    fprintf(stderr, "[launcher] stderr redirect probe\n");
    fflush(stdout);
    fflush(stderr);

    DWORD written = 0;
    static const char kStdoutProbe[] = "[launcher] Win32 stdout redirect probe\r\n";
    static const char kStderrProbe[] = "[launcher] Win32 stderr redirect probe\r\n";
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), kStdoutProbe, sizeof(kStdoutProbe) - 1, &written, nullptr);
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), kStderrProbe, sizeof(kStderrProbe) - 1, &written, nullptr);
    return true;
}

bool PublishCoreWindowProperty(ICoreWindow* window) {
    if (!window) return false;

    ComPtr<ICoreApplication> coreApp;
    HRESULT hr = GetActivationFactory(
        HStringReference(RuntimeClass_Windows_ApplicationModel_Core_CoreApplication).Get(),
        &coreApp);
    if (FAILED(hr)) {
        WriteLogF(L"CoreApplication activation failed hr=0x%08X", hr);
        return false;
    }

    ComPtr<IPropertySet> props;
    hr = coreApp->get_Properties(props.GetAddressOf());
    if (FAILED(hr)) {
        WriteLogF(L"CoreApplication.get_Properties failed hr=0x%08X", hr);
        return false;
    }

    ComPtr<IMap<HSTRING, IInspectable*>> propMap;
    hr = props.As(&propMap);
    if (FAILED(hr)) {
        WriteLogF(L"CoreApplication properties As(IMap) failed hr=0x%08X", hr);
        return false;
    }

    boolean replaced = false;
    hr = propMap->Insert(HStringReference(kEGLNativeWindowTypeProperty).Get(), window, &replaced);
    if (FAILED(hr)) {
        WriteLogF(L"CoreApplication properties insert failed hr=0x%08X", hr);
        return false;
    }

    Rect bounds = {};
    if (SUCCEEDED(window->get_Bounds(&bounds))) {
        WriteLogF(L"Published CoreWindow for EGL (%dx%d)%s",
            (int)bounds.Width, (int)bounds.Height, replaced ? L" [replaced]" : L"");
    } else {
        WriteLogF(L"Published CoreWindow for EGL%s", replaced ? L" [replaced]" : L"");
    }
    return true;
}

static bool PreloadJvm(
    const std::wstring& exeDir,
    const std::wstring& jreDir,
    const std::wstring& packagedJreRelativeDir,
    const std::wstring& nativesDir,
    HMODULE* jvmModule) {
    const std::wstring jreBin = jreDir + L"\\bin";
    const std::wstring jreServer = jreBin + L"\\server";
    const std::wstring path = jreBin + L";" + jreServer + L";" + exeDir + L";" + nativesDir + L";" + GetEnvVarString(L"PATH");
    SetEnvironmentVariableW(L"PATH", path.c_str());
    SetEnvironmentVariableW(L"JAVA_HOME", jreDir.c_str());

    const std::wstring packagedPrefix = packagedJreRelativeDir.empty() ? L"jre" : packagedJreRelativeDir;
    auto loadPackaged = [&](const std::wstring& relativePath, const wchar_t* label) -> HMODULE {
        HMODULE module = LoadPackagedLibrary(relativePath.c_str(), 0);
        if (!module) {
            WriteLogF(L"LoadPackagedLibrary(%s) failed err=%u", label, GetLastError());
        }
        return module;
    };

    // Preload the JRE CRT/runtime DLLs from jre\bin so jvm.dll can resolve
    // its non-system imports while running inside the app package.
	loadPackaged(packagedPrefix + L"\\bin\\vcruntime140.dll", L"vcruntime140.dll");
    loadPackaged(packagedPrefix + L"\\bin\\vcruntime140_1.dll", L"vcruntime140_1.dll");
    loadPackaged(packagedPrefix + L"\\bin\\msvcp140.dll", L"msvcp140.dll");
    if (packagedPrefix == L"jre8") {
        // Older HotSpot 8 builds often depend on VS2013 CRT instead of vcruntime140.
        loadPackaged(packagedPrefix + L"\\bin\\msvcr120.dll", L"msvcr120.dll");
        loadPackaged(packagedPrefix + L"\\bin\\msvcp120.dll", L"msvcp120.dll");
    }
    loadPackaged(packagedPrefix + L"\\bin\\jli.dll", L"jli.dll");

    *jvmModule = loadPackaged(packagedPrefix + L"\\bin\\server\\jvm.dll", L"jvm.dll");
    if (!*jvmModule) {
        return false;
    }

	loadPackaged(packagedPrefix + L"\\bin\\java.dll", L"java.dll");

    const std::wstring banditSdl3 = nativesDir + L"\\SDL3.dll";
    if (GetFileAttributesW(banditSdl3.c_str()) != INVALID_FILE_ATTRIBUTES) {
        HMODULE sdl = LoadLibraryExW(banditSdl3.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        WriteLogF(L"Preloaded Bandit SDL3.dll from %s handle=%p err=%u",
            banditSdl3.c_str(), sdl, sdl ? 0 : GetLastError());
    }

    WriteLogF(L"JVM DLLs loaded from package runtime %s", packagedPrefix.c_str());
    return true;
}

static std::wstring JStringToWide(JNIEnv* env, jstring value) {
    if (!env || !value) return std::wstring();
    const char* utf8 = env->GetStringUTFChars(value, nullptr);
    if (!utf8) {
        env->ExceptionClear();
        return std::wstring();
    }
    std::wstring wide = a2w(utf8);
    env->ReleaseStringUTFChars(value, utf8);
    return wide;
}

static std::wstring JavaObjectToWideString(JNIEnv* env, jobject object) {
    if (!env || !object) return std::wstring();
    jclass objectClass = env->FindClass("java/lang/Object");
    if (!objectClass) {
        env->ExceptionClear();
        return std::wstring();
    }
    jmethodID toString = env->GetMethodID(objectClass, "toString", "()Ljava/lang/String;");
    env->DeleteLocalRef(objectClass);
    if (!toString) {
        env->ExceptionClear();
        return std::wstring();
    }
    jstring stringValue = static_cast<jstring>(env->CallObjectMethod(object, toString));
    if (!stringValue || env->ExceptionCheck()) {
        env->ExceptionClear();
        return std::wstring();
    }
    std::wstring wide = JStringToWide(env, stringValue);
    env->DeleteLocalRef(stringValue);
    return wide;
}

static bool CheckAndClearReturnToLauncherSignal(JNIEnv* env, const wchar_t* stage) {
    if (!env || !env->ExceptionCheck()) return false;

    jthrowable throwable = env->ExceptionOccurred();
    env->ExceptionClear();
    if (!throwable) {
        return false;
    }

    const std::wstring exceptionText = JavaObjectToWideString(env, throwable);
    const bool isReturnSignal =
        exceptionText.find(L"BanditVaultReturnToLauncher") != std::wstring::npos ||
        exceptionText.find(L"ReturnToLauncherSignal") != std::wstring::npos;

    if (isReturnSignal) {
        WriteLogF(L"Java return-to-launcher signal during %s: %s", stage, exceptionText.c_str());
        env->DeleteLocalRef(throwable);
        return true;
    }

    env->Throw(throwable);
    env->DeleteLocalRef(throwable);
    return false;
}




static void DumpJavaThreadStacks(JavaVM* vm, const wchar_t* reason) {
    if (!vm) return;

    JNIEnv* env = nullptr;
    bool attached = false;
    jint envResult = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8);
    if (envResult == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr) != JNI_OK || !env) {
            WriteLog(L"Java thread dump failed: AttachCurrentThread failed");
            return;
        }
        attached = true;
    } else if (envResult != JNI_OK || !env) {
        WriteLogF(L"Java thread dump failed: GetEnv => %d", envResult);
        return;
    }

    WriteLogF(L"Java thread dump begin: %s", reason ? reason : L"watchdog");

    jclass threadClass = env->FindClass("java/lang/Thread");
    jclass mapClass = env->FindClass("java/util/Map");
    jclass setClass = env->FindClass("java/util/Set");
    jclass iteratorClass = env->FindClass("java/util/Iterator");
    jclass entryClass = env->FindClass("java/util/Map$Entry");
    if (!threadClass || !mapClass || !setClass || !iteratorClass || !entryClass || env->ExceptionCheck()) {
        env->ExceptionClear();
        WriteLog(L"Java thread dump failed: class lookup failed");
        goto done;
    }

    {
        jmethodID getAllStackTraces = env->GetStaticMethodID(threadClass, "getAllStackTraces", "()Ljava/util/Map;");
        jmethodID getName = env->GetMethodID(threadClass, "getName", "()Ljava/lang/String;");
        jmethodID getState = env->GetMethodID(threadClass, "getState", "()Ljava/lang/Thread$State;");
        jmethodID entrySet = env->GetMethodID(mapClass, "entrySet", "()Ljava/util/Set;");
        jmethodID iterator = env->GetMethodID(setClass, "iterator", "()Ljava/util/Iterator;");
        jmethodID hasNext = env->GetMethodID(iteratorClass, "hasNext", "()Z");
        jmethodID next = env->GetMethodID(iteratorClass, "next", "()Ljava/lang/Object;");
        jmethodID getKey = env->GetMethodID(entryClass, "getKey", "()Ljava/lang/Object;");
        jmethodID getValue = env->GetMethodID(entryClass, "getValue", "()Ljava/lang/Object;");
        if (!getAllStackTraces || !getName || !getState || !entrySet || !iterator ||
            !hasNext || !next || !getKey || !getValue || env->ExceptionCheck()) {
            env->ExceptionClear();
            WriteLog(L"Java thread dump failed: method lookup failed");
            goto done;
        }

        jobject traces = env->CallStaticObjectMethod(threadClass, getAllStackTraces);
        jobject entries = traces ? env->CallObjectMethod(traces, entrySet) : nullptr;
        jobject iter = entries ? env->CallObjectMethod(entries, iterator) : nullptr;
        if (!iter || env->ExceptionCheck()) {
            env->ExceptionClear();
            WriteLog(L"Java thread dump failed: iterator creation failed");
            if (traces) env->DeleteLocalRef(traces);
            if (entries) env->DeleteLocalRef(entries);
            goto done;
        }

        int threadCount = 0;
        while (threadCount < 64 && env->CallBooleanMethod(iter, hasNext) == JNI_TRUE && !env->ExceptionCheck()) {
            jobject entry = env->CallObjectMethod(iter, next);
            jobject thread = entry ? env->CallObjectMethod(entry, getKey) : nullptr;
            jobjectArray frames = entry ? static_cast<jobjectArray>(env->CallObjectMethod(entry, getValue)) : nullptr;
            if (env->ExceptionCheck()) {
                env->ExceptionClear();
                WriteLog(L"Java thread dump stopped: entry read failed");
                if (entry) env->DeleteLocalRef(entry);
                break;
            }

            jstring nameString = thread ? static_cast<jstring>(env->CallObjectMethod(thread, getName)) : nullptr;
            jobject stateObject = thread ? env->CallObjectMethod(thread, getState) : nullptr;
            std::wstring name = JStringToWide(env, nameString);
            std::wstring state = JavaObjectToWideString(env, stateObject);
            const jsize frameCount = frames ? env->GetArrayLength(frames) : 0;

            WriteLogF(L"  Thread \"%s\" state=%s frames=%d",
                name.empty() ? L"?" : name.c_str(),
                state.empty() ? L"?" : state.c_str(),
                static_cast<int>(frameCount));

            const jsize framesToLog = frameCount < 12 ? frameCount : 12;
            for (jsize i = 0; i < framesToLog; ++i) {
                jobject frame = env->GetObjectArrayElement(frames, i);
                std::wstring frameText = JavaObjectToWideString(env, frame);
                WriteLogF(L"    at %s", frameText.empty() ? L"?" : frameText.c_str());
                if (frame) env->DeleteLocalRef(frame);
            }

            if (nameString) env->DeleteLocalRef(nameString);
            if (stateObject) env->DeleteLocalRef(stateObject);
            if (frames) env->DeleteLocalRef(frames);
            if (thread) env->DeleteLocalRef(thread);
            if (entry) env->DeleteLocalRef(entry);
            ++threadCount;
        }

        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            WriteLog(L"Java thread dump ended after clearing an exception");
        }
        WriteLogF(L"Java thread dump end: %d threads", threadCount);

        env->DeleteLocalRef(iter);
        env->DeleteLocalRef(entries);
        env->DeleteLocalRef(traces);
    }

done:
    if (entryClass) env->DeleteLocalRef(entryClass);
    if (iteratorClass) env->DeleteLocalRef(iteratorClass);
    if (setClass) env->DeleteLocalRef(setClass);
    if (mapClass) env->DeleteLocalRef(mapClass);
    if (threadClass) env->DeleteLocalRef(threadClass);
    if (attached) {
        vm->DetachCurrentThread();
    }
}

bool RunEmbeddedMinecraft(const std::wstring& exeDir,
    const std::wstring& packageDir,
    const std::wstring& jreDir,
    const std::wstring& packagedJreRelativeDir,
    const std::wstring& javaBasePatchName,
    const std::wstring& javaZipfsPatchName,
    const std::wstring& gameDir,
    const std::wstring& assetsDir,
    const std::wstring& nativesDir,
    const std::wstring& bundledModsDir,
    const std::wstring& userModsDir,
    const std::wstring& clientJar,
    const std::wstring& javaLog,
    const std::wstring& argsPath,
    const std::wstring& classPath,
    const std::wstring& launchVersion,
    const std::wstring& assetIndex,
    const std::wstring& minecraftVersion,
    const std::wstring& loader,
    const std::wstring& loaderVersion,
    const std::wstring& mainClassName,
    const std::vector<std::wstring>& extraJvmArgs,
    const std::vector<std::wstring>& extraGameArgs,
    const std::wstring& neoFormVersion,
    const std::wstring& neoForgeInstallToolsVersion,
    const std::wstring& neoForgeJarSplitterVersion,
    const std::wstring& neoForgeBinaryPatcherVersion,
    const std::wstring& neoForgeAutoRenamingToolVersion,
    const LaunchAuthConfig& authConfig,
    LaunchProgressCallback progress)
{
    const auto reportProgress = [&](const wchar_t* status, const wchar_t* detail, float value) {
        if (progress) {
            progress(status, detail, value);
        }
    };

    if (g_embeddedJvmUsed) {
        WriteLog(L"Refusing launch: this process has already run a JVM, it cannot start another");
        reportProgress(
            L"Restart the launcher",
            L"A previous launch already used this session's Java runtime. Close the launcher and open it again.",
            1.0f);
        return false;
    }

    const LoaderId loaderId = ParseLoaderId(loader);
    std::wstring loaderLabel = L"Minecraft";
    if (loaderId == LoaderId::Fabric) {
        loaderLabel = L"Fabric";
    } else if (loaderId == LoaderId::NeoForge) {
        loaderLabel = L"NeoForge";
    } else if (loaderId == LoaderId::Forge) {
        loaderLabel = L"Forge";
    }
    reportProgress(
        L"Starting Minecraft",
        (L"Preparing " + loaderLabel + L" and launch files.").c_str(),
        0.12f);
    const std::wstring effectiveMainClass = LoaderDefaultMainClass(loaderId, mainClassName);
    std::wstring mainClassPath = effectiveMainClass;
    std::replace(mainClassPath.begin(), mainClassPath.end(), L'.', L'/');
    const std::wstring libraryDir = exeDir + L"\\game\\libraries";
    const std::wstring neoForgeVersionForLaunch = NeoForgeVersionFromLaunchVersion(launchVersion);
    std::wstring neoFormVersionForLaunch = !neoFormVersion.empty()
        ? neoFormVersion
        : FirstArgValue(extraGameArgs, L"--fml.neoFormVersion");
    if (neoFormVersionForLaunch.empty() && loaderId == LoaderId::Forge) {
        neoFormVersionForLaunch = FirstArgValue(extraGameArgs, L"--fml.mcpVersion");
    }
    const std::wstring neoForgeUniversalJar =
        loaderId == LoaderId::NeoForge && !neoForgeVersionForLaunch.empty()
            ? libraryDir + L"\\" + MavenPath(L"net.neoforged", L"neoforge", neoForgeVersionForLaunch, L"universal")
            : L"";
    std::wstring neoForgeMinecraftSrgJar;
    if (!minecraftVersion.empty() && !neoFormVersionForLaunch.empty()) {
        const std::wstring mcAndNeoForm = minecraftVersion + L"-" + neoFormVersionForLaunch;
        neoForgeMinecraftSrgJar = libraryDir + L"\\" + MavenPath(L"net.minecraft", L"client", mcAndNeoForm, L"srg");
    }
    auto expandLaunchArg = [&](std::wstring arg) {
        auto replaceAll = [&](const std::wstring& from, const std::wstring& to) {
            size_t pos = 0;
            while ((pos = arg.find(from, pos)) != std::wstring::npos) {
                arg.replace(pos, from.size(), to);
                pos += to.size();
            }
        };
        replaceAll(L"${library_directory}", fwd(libraryDir));
        replaceAll(L"${classpath_separator}", L";");
        replaceAll(L"${version_name}", launchVersion);
        replaceAll(L"${natives_directory}", fwd(nativesDir));
        replaceAll(L"${launcher_name}", L"BanditLauncher");
        replaceAll(L"${launcher_version}", L"1");
        return arg;
    };
    const std::wstring jnaTmpDir = gameDir + L"\\tmp";
    const std::wstring lwjglTmpDir = exeDir + L"\\tmp";
    const std::wstring launcherOverrideDir = gameDir + L"\\launcher-overrides";
    const std::wstring packagedNativesDir = packageDir + L"\\natives";
    const bool soarLoader = loaderId == LoaderId::Soar;
    const bool oneClientLoader = loaderId == LoaderId::Fabric &&
        minecraftVersion == L"1.8.9" &&
        loaderVersion == L"0.20.1";
    std::vector<std::wstring> originalMods;
    const auto pylonDir = nativesDir + L"\\original";
    const bool original = oneClientLoader &&
        PrepareOriginalOneClient(packageDir, exeDir, gameDir, pylonDir, originalMods);
    SetEnvironmentVariableW(L"MC_ONECLIENT_VIEW", oneClientLoader && !original ? L"1" : nullptr);
    SetEnvironmentVariableW(L"MC_ONECLIENT_SDL", original ? L"1" : nullptr);
    if (oneClientLoader) {
        SeedOneClientVideoOptions(gameDir);
        if (original) {
            // PolyCompose renders through several offscreen targets. Keep Mesa
            // validation and ordered draws until the compositor can present.
            SetEnvironmentVariableW(L"glthread_nop_check_framebuffer_status", L"false");
            SetEnvironmentVariableW(L"allow_draw_out_of_order", L"false");
            SetEnvironmentVariableW(L"MESA_NO_ERROR", L"0");
            WriteLog(L"OneClient SDL: ordered draws, real framebuffer checks, GL validation");
        }
        SetEnvironmentVariableW(L"MC_LEGACY_OPENGL_CONTEXT", L"1");
        SetEnvironmentVariableW(L"MC_OPENGL_BASE_CONTEXT", L"1");
        WriteLog(original ? L"OneClient original: Pylon + Bandit SDL3 + Mesa"
                          : L"OneClient compatibility mode: LWJGL2 UWP shim");
    }
    if (soarLoader) {
        SetEnvironmentVariableW(L"MC_SOAR_SKIP_DOWNLOADS", L"1");
        SetEnvironmentVariableW(L"MC_SOAR_SKIP_MENU_SPLASH", L"1");
        SetEnvironmentVariableW(L"MC_SOAR_SKIP_BLUR", L"1");
        SetEnvironmentVariableW(L"MC_LEGACY_OPENGL_CONTEXT", L"1");
        SetEnvironmentVariableW(L"MC_OPENGL_BASE_CONTEXT", L"1");
        SetEnvironmentVariableW(L"MC_SOAR_FORCE_NO_VSYNC", L"1");
        // Full 1080p; clamp only if the CoreWindow is above that (4K).
        SetEnvironmentVariableW(L"MC_SOAR_MAX_WIDTH", L"1920");
        SetEnvironmentVariableW(L"MC_SOAR_MAX_HEIGHT", L"1080");
        // Fast Render stays OFF by default: on Mesa/D3D12 it can native-crash the
        // in-process JVM and take the whole Bandit process down (app "opens then closes").
        // Set MC_SOAR_ALLOW_FAST_RENDER=1 in LocalState if you want to experiment.
        SetEnvironmentVariableW(L"MC_SOAR_ALLOW_FAST_RENDER", L"0");
        WriteLog(L"Soar UWP boot flags: FastRender OFF (safe), 1080p, no-vsync, legacy+base GL, skip splash/blur");

        // Skip first-login welcome scenes (BlurUtils post shaders crash on Mesa/"Rendering screen").
        const std::wstring soarCache = gameDir + L"\\soar\\cache";
        EnsureDirectoryTree(soarCache);
        const std::wstring firstLogin = soarCache + L"\\first.tmp";
        if (GetFileAttributesW(firstLogin.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (WriteTextFile(firstLogin, L"")) {
                WriteLogF(L"Seeded Soar first-login marker %s", firstLogin.c_str());
            }
        }

        EnsureSoarXboxPerfProfile(gameDir);
    }
    // OneClient requires the exact Legacy Fabric DLL name prepared in nativesDir.
    std::wstring lwjglNativeDir = original ? pylonDir : nativesDir;
    if (soarLoader) {
        const std::wstring soarDir = packageDir + L"\\runtime\\soar";
        if (!FileExistsNonEmpty(nativesDir + L"\\lwjgl64.dll") &&
            FileExistsNonEmpty(soarDir + L"\\lwjgl.dll")) {
            lwjglNativeDir = soarDir;
        }
    } else if (!oneClientLoader) {
        const auto hasGlfwNatives = [](const std::wstring& dir) {
            return FileExistsNonEmpty(dir + L"\\lwjgl.dll") && FileExistsNonEmpty(dir + L"\\glfw.dll");
        };
        if (!hasGlfwNatives(nativesDir) && hasGlfwNatives(packagedNativesDir)) {
            lwjglNativeDir = packagedNativesDir;
        }
    }
    const std::wstring lwjglGlfwDll = lwjglNativeDir + L"\\glfw.dll";
    // 1.8.9 ships Log4j 2.0-beta9; client-uwp.xml uses Tracy / {nolookups} and kills startup.
    std::wstring logConfigPath = exeDir + L"\\game\\log_configs\\" +
        ((soarLoader || oneClientLoader) ? L"client-1.8.9.xml" : L"client-uwp.xml");
    if ((soarLoader || oneClientLoader) && GetFileAttributesW(logConfigPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        WriteLogF(L"1.8.9 log4j config missing at %s; falling back to client-uwp.xml", logConfigPath.c_str());
        logConfigPath = exeDir + L"\\game\\log_configs\\client-uwp.xml";
    }
    const std::wstring fabricLogPath = gameDir + L"\\logs\\fabric-loader.log";
    const std::wstring forgeLogPath = gameDir + L"\\logs\\forge-loader.log";
    const std::wstring latestLogPath = gameDir + L"\\logs\\latest.log";
    const std::wstring xboxCompatLogPath = gameDir + L"\\xbox_compat.log";
    const std::wstring launcherLogDir = LogsCurrentDir(exeDir);
    EnsureDirectoryTree(launcherLogDir);
    const std::wstring stderrLogPath = launcherLogDir + L"\\stderr_stream.log";

    EnsureDirectoryTree(gameDir + L"\\logs");
    EnsureDirectoryTree(gameDir + L"\\crash-reports");
    EnsureDirectoryTree(gameDir + L"\\saves");
    EnsureDirectoryTree(gameDir + L"\\resourcepacks");
    EnsureDirectoryTree(gameDir + L"\\screenshots");
    EnsureDirectoryTree(gameDir + L"\\config");
    EnsureDirectoryTree(jnaTmpDir);
    EnsureDirectoryTree(launcherOverrideDir);
    DeleteDirectoryTree(gameDir + L"\\showdown");
    DeleteDirectoryTree(exeDir + L"\\showdown");
    EnsureDirectoryTree(gameDir + L"\\showdown");
    EnsureDirectoryTree(exeDir + L"\\showdown");
    EnsureDirectoryTree(userModsDir);
    if ((loaderId == LoaderId::Forge || loaderId == LoaderId::NeoForge) &&
        !bundledModsDir.empty() &&
        DirectoryExists(bundledModsDir)) {
        CopyDirectoryContentsAlways(bundledModsDir, userModsDir);
        WriteLogF(L"Synced bundled loader mods from %s to %s", bundledModsDir.c_str(), userModsDir.c_str());
    }
    const int earlyBlockedRemoved = PurgeBlockedModsFromDir(exeDir, userModsDir);
    if (earlyBlockedRemoved > 0) {
        WriteLogF(L"Removed %d blocked mod(s) from active profile before configuring launch", earlyBlockedRemoved);
    }
    ConfigureKnownModDefaults(gameDir, userModsDir, minecraftVersion, bundledModsDir);
    if (SetCurrentDirectoryW(gameDir.c_str())) {
        WriteLogF(L"Process current directory set to gameDir: %s", gameDir.c_str());
    } else {
        WriteLogF(L"Failed to set process current directory to gameDir err=%u", GetLastError());
    }
    EnsureDirectoryTree(lwjglTmpDir);
    DeleteFileW(javaLog.c_str());
    DeleteFileW(stderrLogPath.c_str());
    DeleteFileW(fabricLogPath.c_str());
    DeleteFileW(forgeLogPath.c_str());
    DeleteFileW(latestLogPath.c_str());
    DeleteFileW(xboxCompatLogPath.c_str());

    if (!RedirectStdStreams(javaLog, stderrLogPath)) {
        WriteLogF(L"Failed to redirect stdout/stderr errno=%d winerr=%u", errno, GetLastError());
    } else {
        WriteLog(L"stdout redirected to logs/current/java_output.log; stderr redirected to logs/current/stderr_stream.log");
    }

    const std::vector<LogTailerConfig> tailerConfigs = {
        LogTailerConfig{ javaLog, L"java_output.log" },
        LogTailerConfig{ stderrLogPath, L"stderr_stream.log" },
        LogTailerConfig{ loaderId == LoaderId::Fabric ? fabricLogPath : forgeLogPath, LoaderTailLogLabel(loaderId) },
        LogTailerConfig{ latestLogPath, L"latest.log" },
        LogTailerConfig{ xboxCompatLogPath, L"xbox_compat.log" }
    };
    LogTailerGuard logTailers(StartLogTailers(tailerConfigs));

    FILE* af = nullptr;
    _wfopen_s(&af, argsPath.c_str(), L"w");
    if (!af) {
        WriteLogF(L"FAILED args file err=%u", GetLastError());
        return false;
    }

    LoaderJvmContext loaderCtx;
    loaderCtx.originalOneClientMods.swap(originalMods);
    loaderCtx.loader = loaderId;
    loaderCtx.exeDir = exeDir;
    loaderCtx.packageDir = packageDir;
    loaderCtx.gameDir = gameDir;
    loaderCtx.clientJar = clientJar;
    loaderCtx.bundledModsDir = bundledModsDir;
    loaderCtx.userModsDir = userModsDir;
    loaderCtx.launchVersion = launchVersion;
    loaderCtx.loaderVersion = loaderVersion;
    loaderCtx.minecraftVersion = minecraftVersion;
    loaderCtx.neoFormVersion = neoFormVersion;
    loaderCtx.neoForgeInstallToolsVersion = neoForgeInstallToolsVersion;
    loaderCtx.neoForgeJarSplitterVersion = neoForgeJarSplitterVersion;
    loaderCtx.neoForgeBinaryPatcherVersion = neoForgeBinaryPatcherVersion;
    loaderCtx.neoForgeAutoRenamingToolVersion = neoForgeAutoRenamingToolVersion;
    loaderCtx.extraGameArgs = extraGameArgs;
    loaderCtx.launcherOverrideDir = launcherOverrideDir;
    loaderCtx.launcherLogDir = launcherLogDir;
    loaderCtx.fabricLogPath = fabricLogPath;
    loaderCtx.libraryDir = libraryDir;
    loaderCtx.neoForgeMinecraftSrgJar = neoForgeMinecraftSrgJar;
    loaderCtx.expandLaunchArg = expandLaunchArg;

    std::wstring effectiveClassPath = classPath;
    LoaderJvmSetupResult loaderSetup;
    LoaderAdjustClasspath(loaderCtx, effectiveClassPath, loaderSetup);
    effectiveClassPath = loaderSetup.effectiveClassPath;
    const bool neoForgeStartedWithGameClassPath = loaderSetup.neoForgeStartedWithGameClassPath;

    std::vector<std::string> vmOptionStorage;
    vmOptionStorage.reserve(64);
    const bool java8Runtime =
        packagedJreRelativeDir == L"jre8" ||
        javaBasePatchName.find(L"-8.jar") != std::wstring::npos;
    // 5120 MB app budget on Series S. Java 8 / Soar needs headroom for natives + Mesa.
    if (java8Runtime) {
        if (soarLoader) {
            // Pre-size heap so ParallelGC is not resizing while Mesa is translating draws.
            vmOptionStorage.push_back("-Xmx2560M");
            vmOptionStorage.push_back("-Xms1536M");
            vmOptionStorage.push_back("-XX:MaxDirectMemorySize=384M");
            WriteLog(L"JVM heap (Java 8 / Soar Xbox): -Xmx2560M -Xms1536M -XX:MaxDirectMemorySize=384M");
        } else {
            vmOptionStorage.push_back("-Xmx2G");
            vmOptionStorage.push_back("-Xms512M");
            vmOptionStorage.push_back("-XX:MaxDirectMemorySize=256M");
            WriteLog(L"JVM heap (Java 8 / Soar): -Xmx2G -Xms512M -XX:MaxDirectMemorySize=256M");
        }
    } else if (oneClientLoader) {
        // Series S is a 5 GB process. Committing 3G at start leaves Mesa/SDL no room and hard-kills the app.
        vmOptionStorage.push_back("-Xmx2560M");
        vmOptionStorage.push_back("-Xms1536M");
        vmOptionStorage.push_back("-XX:MaxDirectMemorySize=384M");
        WriteLog(L"JVM heap (Java 25 / OneClient Xbox): -Xmx2560M -Xms1536M -XX:MaxDirectMemorySize=384M");
    } else {
        vmOptionStorage.push_back("-Xmx3G");
        vmOptionStorage.push_back("-Xms3G");
        vmOptionStorage.push_back("-XX:MaxDirectMemorySize=512M");
        WriteLog(L"JVM heap: -Xmx3G -Xms3G -XX:MaxDirectMemorySize=512M, G1 at 50ms pause target");
    }

    // ignoreUnrecognized is JNI_FALSE, so a typo in jvm_args.txt would stop it booting
    vmOptionStorage.push_back("-XX:+IgnoreUnrecognizedVMOptions");
    vmOptionStorage.push_back("-XX:+UnlockExperimentalVMOptions");
    if (soarLoader && java8Runtime) {
        // 1.8.9 is draw-call / GC throughput bound on Mesa; ParallelGC uses Series cores
        // better than G1's pause-oriented tuning (which helps Sodium 1.20 more).
        vmOptionStorage.push_back("-XX:+UseParallelGC");
        vmOptionStorage.push_back("-XX:ParallelGCThreads=8");
        vmOptionStorage.push_back("-XX:CICompilerCount=4");
        WriteLog(L"JVM GC (Java 8 / Soar): ParallelGC threads=8, CICompilerCount=4");
    } else {
        vmOptionStorage.push_back("-XX:+UseG1GC");
        // the 200ms default target lets young gen reach 2.2G before collecting
        vmOptionStorage.push_back("-XX:MaxGCPauseMillis=50");
        vmOptionStorage.push_back("-XX:G1NewSizePercent=20");
        vmOptionStorage.push_back("-XX:G1ReservePercent=20");
        vmOptionStorage.push_back("-XX:G1HeapRegionSize=32M");
    }
    // hsperfdata is mmapped and rewritten every collection, on console storage that is a frame hitch
    vmOptionStorage.push_back("-XX:+PerfDisableSharedMem");
    if (!java8Runtime) {
        vmOptionStorage.push_back("-Dbandit.keyboard.library=" + w2a(fwd(oneClientLoader ? packagedNativesDir + L"\\glfw.dll" : lwjglGlfwDll)));
        vmOptionStorage.push_back("--enable-native-access=ALL-UNNAMED");
        vmOptionStorage.push_back("--add-opens=jdk.zipfs/jdk.nio.zipfs=ALL-UNNAMED");
        const std::wstring selectedJavaBasePatchName =
            javaBasePatchName.empty() ? L"java-base-uwp-filesystem.jar" : javaBasePatchName;
        const std::wstring localJavaBasePatch = exeDir + L"\\" + selectedJavaBasePatchName;
        const std::wstring packagedJavaBasePatch = packageDir + L"\\" + selectedJavaBasePatchName;
        const std::wstring javaBasePatch =
            GetFileAttributesW(localJavaBasePatch.c_str()) != INVALID_FILE_ATTRIBUTES
                ? localJavaBasePatch
                : packagedJavaBasePatch;
        if (GetFileAttributesW(javaBasePatch.c_str()) != INVALID_FILE_ATTRIBUTES) {
            vmOptionStorage.push_back("--patch-module=java.base=" + w2a(fwd(javaBasePatch)));
            WriteLogF(L"Java base UWP filesystem patch enabled: %s", javaBasePatch.c_str());
        } else {
            WriteLogF(L"Java base UWP filesystem patch missing: %s", javaBasePatch.c_str());
        }
        const std::wstring selectedJavaZipfsPatchName =
            javaZipfsPatchName.empty() ? L"java-zipfs-realpath.jar" : javaZipfsPatchName;
        const std::wstring localJavaZipfsPatch = exeDir + L"\\" + selectedJavaZipfsPatchName;
        const std::wstring packagedJavaZipfsPatch = packageDir + L"\\" + selectedJavaZipfsPatchName;
        const std::wstring javaZipfsPatch =
            GetFileAttributesW(localJavaZipfsPatch.c_str()) != INVALID_FILE_ATTRIBUTES
                ? localJavaZipfsPatch
                : packagedJavaZipfsPatch;
        if (GetFileAttributesW(javaZipfsPatch.c_str()) != INVALID_FILE_ATTRIBUTES) {
            vmOptionStorage.push_back("--patch-module=jdk.zipfs=" + w2a(fwd(javaZipfsPatch)));
            WriteLogF(L"Java ZipFS realpath patch enabled: %s", javaZipfsPatch.c_str());
        } else {
            WriteLogF(L"Java ZipFS realpath patch missing: %s", javaZipfsPatch.c_str());
        }
        const bool useJava21DesktopPatch = selectedJavaBasePatchName.find(L"-21.jar") != std::wstring::npos;
        const std::wstring javaDesktopPatchName = packagedJreRelativeDir == L"jre25"
            ? L"java-desktop-uwp-awt-25.jar"
            : (useJava21DesktopPatch ? L"java-desktop-uwp-awt-21.jar" : L"java-desktop-uwp-awt.jar");
        const std::wstring localJavaDesktopPatch = exeDir + L"\\" + javaDesktopPatchName;
        const std::wstring packagedJavaDesktopPatch = packageDir + L"\\" + javaDesktopPatchName;
        const std::wstring javaDesktopPatch =
            GetFileAttributesW(localJavaDesktopPatch.c_str()) != INVALID_FILE_ATTRIBUTES
                ? localJavaDesktopPatch
                : packagedJavaDesktopPatch;
        if (GetFileAttributesW(javaDesktopPatch.c_str()) != INVALID_FILE_ATTRIBUTES) {
            vmOptionStorage.push_back("--patch-module=java.desktop=" + w2a(fwd(javaDesktopPatch)));
            WriteLogF(L"Java desktop UWP AWT patch enabled: %s", javaDesktopPatch.c_str());
        } else {
            WriteLogF(L"Java desktop UWP AWT patch missing: %s", javaDesktopPatch.c_str());
        }
    } else {
        WriteLog(L"Java 8 / legacy runtime: skipping --patch-module and module opens");
    }
    vmOptionStorage.push_back("-Djava.home=" + w2a(fwd(jreDir)));
    {
        // Java 8 needs FQCN providers; the modern xbox_security.properties uses short aliases.
        const std::wstring packagedJava8Security = packageDir + L"\\xbox_security_java8.properties";
        const std::wstring localJava8Security = exeDir + L"\\xbox_security_java8.properties";
        const std::wstring confSecurity = jreDir + L"\\conf\\security\\xbox.properties";
        const std::wstring libSecurity = jreDir + L"\\lib\\security\\xbox.properties";
        std::wstring securityProps;
        if (java8Runtime) {
            if (GetFileAttributesW(localJava8Security.c_str()) != INVALID_FILE_ATTRIBUTES) {
                securityProps = localJava8Security;
            } else if (GetFileAttributesW(packagedJava8Security.c_str()) != INVALID_FILE_ATTRIBUTES) {
                securityProps = packagedJava8Security;
            } else if (GetFileAttributesW(libSecurity.c_str()) != INVALID_FILE_ATTRIBUTES) {
                securityProps = libSecurity;
            } else {
                securityProps = confSecurity;
            }
        } else {
            securityProps =
                GetFileAttributesW(confSecurity.c_str()) != INVALID_FILE_ATTRIBUTES ? confSecurity : libSecurity;
        }
        vmOptionStorage.push_back("-Djava.security.properties==" + w2a(fwd(securityProps)));
        WriteLogF(L"java.security.properties override: %s", securityProps.c_str());
    }
    vmOptionStorage.push_back("-Djava.security.egd=file:/dev/urandom");
    // Only desktop LWJGL2 Display needs AWT. Pylon uses SDL directly.
    if (loaderId == LoaderId::Soar || (oneClientLoader && !original)) {
        vmOptionStorage.push_back("-Djava.awt.headless=false");
        WriteLog(oneClientLoader
            ? L"OneClient: java.awt.headless=false for LWJGL2 Display"
            : L"Soar: java.awt.headless=false for LWJGL2 Display");
    } else {
        vmOptionStorage.push_back("-Djava.awt.headless=true");
    }
    vmOptionStorage.push_back("-Dbanditvault.awt.skipDesktopProperties=true");
    vmOptionStorage.push_back("-Dswing.defaultlaf=javax.swing.plaf.metal.MetalLookAndFeel");
    vmOptionStorage.push_back("-Dfml.readTimeout=300");
    vmOptionStorage.push_back("-Dfml.loginTimeout=300");
    LoaderAddJvmOptions(loaderCtx, vmOptionStorage);
    for (const std::wstring& arg : extraJvmArgs) {
        const std::wstring expanded = expandLaunchArg(arg);
        if (IsJvmMemoryOption(expanded)) {
            WriteLogF(L"Ignoring modpack JVM memory override on Xbox: %s", expanded.c_str());
        } else if (!expanded.empty()) {
            vmOptionStorage.push_back(w2a(expanded));
        }
    }
    if (VerboseLoggingEnabled()) {
        vmOptionStorage.push_back("-Dmixin.debug.verbose=true");
    }
    vmOptionStorage.push_back("-Djava.io.tmpdir=" + w2a(fwd(jnaTmpDir)));
    vmOptionStorage.push_back("-Djna.tmpdir=" + w2a(fwd(jnaTmpDir)));
    if (oneClientLoader) {
        const auto cpu = OneClientCpuName();
        if (!cpu.empty()) vmOptionStorage.push_back("-Dbandit.oneclient.cpu=" + cpu);
        vmOptionStorage.push_back("-Djna.nosys=true");
        vmOptionStorage.push_back("-Djna.nounpack=true");
        WriteLog(L"OneClient: JNA native load disabled (oshi must not LoadLibrary Win32 jnidispatch)");
    } else {
        vmOptionStorage.push_back("-Djna.nosys=true");
        vmOptionStorage.push_back("-Djna.nounpack=true");
        vmOptionStorage.push_back("-Djna.boot.library.name=jnidispatch");
        vmOptionStorage.push_back("-Djna.boot.library.path=" + w2a(fwd(nativesDir)));
    }
    vmOptionStorage.push_back("-Djava.library.path=" + w2a(fwd(lwjglNativeDir)));
    vmOptionStorage.push_back("-Dorg.lwjgl.librarypath=" + w2a(fwd(lwjglNativeDir)));
    if (VerboseLoggingEnabled()) {
        vmOptionStorage.push_back("-Dorg.lwjgl.util.Debug=true");
        vmOptionStorage.push_back("-Dorg.lwjgl.util.DebugLoader=true");
    }
    vmOptionStorage.push_back("-Dorg.lwjgl.system.SharedLibraryExtractDirectory=" + w2a(fwd(lwjglTmpDir)));
    if (original) {
        vmOptionStorage.push_back("-Dorg.lwjgl.sdl.libname=" + w2a(fwd(packagedNativesDir + L"\\oneclient\\SDL3.dll")));
        vmOptionStorage.push_back("-Dorg.lwjgl.system.allocator=system");
        vmOptionStorage.push_back("-Dorg.lwjgl.openal.libname=" + w2a(fwd(pylonDir + L"\\OpenAL-disabled.dll")));
        vmOptionStorage.push_back("-Dorg.lwjgl.opengl.explicitInit=true");
    } else if (oneClientLoader) {
        WriteLogF(L"OneClient LWJGL2 shim: %s\\%s", lwjglNativeDir.c_str(), kOneClientLwjglDll);
    } else if (loaderId != LoaderId::Soar) {
        vmOptionStorage.push_back("-Dorg.lwjgl.glfw.libname=" + w2a(fwd(lwjglGlfwDll)));
        WriteLogF(L"LWJGL GLFW library forced: %s", lwjglGlfwDll.c_str());
        std::wstring graphicsRuntime = GetEnvVarString(L"MC_GRAPHICS_RUNTIME");
        if (graphicsRuntime.empty()) {
            graphicsRuntime = L"mesa";
        }
        const std::wstring packagedOpenGl = packageDir + L"\\graphics\\" + graphicsRuntime + L"\\opengl32.dll";
        const std::wstring localOpenGl = exeDir + L"\\graphics\\" + graphicsRuntime + L"\\opengl32.dll";
        const std::wstring selectedOpenGl =
            GetFileAttributesW(packagedOpenGl.c_str()) != INVALID_FILE_ATTRIBUTES
                ? packagedOpenGl
                : localOpenGl;
        if (GetFileAttributesW(selectedOpenGl.c_str()) != INVALID_FILE_ATTRIBUTES) {
            vmOptionStorage.push_back("-Dorg.lwjgl.opengl.libname=" + w2a(fwd(selectedOpenGl)));
            WriteLogF(L"LWJGL OpenGL library forced: %s", selectedOpenGl.c_str());
        } else {
            WriteLogF(L"LWJGL OpenGL library override missing: %s", selectedOpenGl.c_str());
        }
    } else {
        WriteLog(L"Soar/LWJGL2: skipping GLFW/OpenGL libname overrides; using lwjgl.dll shim");
    }
    WriteLogF(L"LWJGL native directory: %s", lwjglNativeDir.c_str());
    WriteLogF(L"Log4j configuration: %s", FileUriFromPath(logConfigPath).c_str());
    vmOptionStorage.push_back("-Djava.class.path=" + w2a(effectiveClassPath));
    if (loaderId == LoaderId::Forge) {
        vmOptionStorage.push_back("-DlegacyClassPath=" + w2a(effectiveClassPath));
        WriteLog(L"Forge legacyClassPath aligned with game classpath");
    }
    vmOptionStorage.push_back("-Duser.dir=" + w2a(fwd(gameDir)));
    vmOptionStorage.push_back("-Dlog4j.configurationFile=" + w2a(FileUriFromPath(logConfigPath)));
    vmOptionStorage.push_back("-XX:ErrorFile=" + w2a(fwd(gameDir + L"\\hs_err_pid%p.log")));

    // appended last on purpose, hotspot takes the last occurrence so this overrides the built ins
    const std::wstring jvmArgsPath = exeDir + L"\\jvm_args.txt";
    if (GetFileAttributesW(jvmArgsPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // resolved here because the template has no way to know where LocalState landed
        const std::wstring gcLogPath = fwd(launcherLogDir) + L"/gc.log";
        const std::wstring tpl =
            L"# Bandit Launcher JVM options\n"
            L"# One option per line. Lines starting with # are ignored.\n"
            L"#\n"
            L"# These are appended after the launcher's own options, so anything set here\n"
            L"# overrides the built in value. The built ins are:\n"
            L"#   -Xmx3G -Xms3G -XX:MaxDirectMemorySize=512M\n"
            L"#   -XX:+UseG1GC -XX:+PerfDisableSharedMem\n"
            L"#   -XX:MaxGCPauseMillis=50 -XX:G1NewSizePercent=20\n"
            L"#   -XX:G1ReservePercent=20 -XX:G1HeapRegionSize=32M\n"
            L"#\n"
            L"# Unrecognised options are ignored rather than failing the launch, so a typo\n"
            L"# here will not stop the game starting. Check mc_launch.log for lines reading\n"
            L"# \"jvm_args.txt applying:\" to confirm what was actually picked up.\n"
            L"\n"
            L"# Write a garbage collection log next to the other logs.\n"
            L"#-Xlog:gc:file=" + gcLogPath + L":time,uptime\n"
            L"\n"
            L"# The 50ms pause target is now a built in, measured on box: it took the worst\n"
            L"# young collection from 154ms down to 62ms. Lower it further if stalls are still\n"
            L"# visible, at the cost of collecting more often.\n"
            L"#-XX:MaxGCPauseMillis=20\n"
            L"\n"
            L"# More aggressive alternative, derived from server side flag sets. Only worth\n"
            L"# trying if the built ins are not enough and you want to push further.\n"
            L"#-XX:G1NewSizePercent=30\n"
            L"#-XX:G1MaxNewSizePercent=40\n"
            L"#-XX:G1HeapRegionSize=8M\n"
            L"#-XX:MaxGCPauseMillis=37\n"
            L"#-XX:+ParallelRefProcEnabled\n"
            L"#-XX:+DisableExplicitGC\n"
            L"\n"
            L"# Cap concurrent marking to one thread if half second mark cycles are stealing\n"
            L"# cores from the render thread. 8 cores here, minus render, server and glthread.\n"
            L"#-XX:ConcGCThreads=1\n"
            L"\n"
            L"# Cap the background worker pools if chunk loading starves the render thread.\n"
            L"#-Dmax.bg.threads=3\n"
            L"#-XX:ActiveProcessorCount=4\n";
        if (WriteTextFile(jvmArgsPath, tpl)) {
            WriteLogF(L"jvm_args.txt seeded at %s", jvmArgsPath.c_str());
        } else {
            WriteLogF(L"jvm_args.txt could not be seeded at %s", jvmArgsPath.c_str());
        }
    }

    std::wstring jvmArgsText;
    if (ReadTextFile(jvmArgsPath, jvmArgsText)) {
        int applied = 0;
        size_t pos = 0;
        while (pos < jvmArgsText.size()) {
            size_t end = jvmArgsText.find(L'\n', pos);
            if (end == std::wstring::npos) end = jvmArgsText.size();
            const std::wstring arg = TrimWhitespace(jvmArgsText.substr(pos, end - pos));
            pos = end + 1;

            if (arg.empty() || arg[0] == L'#') continue;
            if (arg[0] != L'-') {
                WriteLogF(L"jvm_args.txt ignoring line, not an option: %s", arg.c_str());
                continue;
            }
            vmOptionStorage.push_back(w2a(arg));
            WriteLogF(L"jvm_args.txt applying: %s", arg.c_str());
            ++applied;
        }
        WriteLogF(L"jvm_args.txt applied %d option(s) from %s", applied, jvmArgsPath.c_str());
    } else {
        WriteLogF(L"jvm_args.txt not present at %s, using built in options only", jvmArgsPath.c_str());
    }

    std::vector<std::string> appArgs = {
        "--username", authConfig.username,
        "--version", w2a(launchVersion),
        "--gameDir", w2a(fwd(gameDir)),
        "--assetsDir", w2a(fwd(assetsDir)),
        "--assetIndex", w2a(assetIndex),
        "--uuid", authConfig.uuid,
        "--accessToken", authConfig.accessToken,
        "--versionType", "release"
    };
    for (const std::wstring& arg : extraGameArgs) {
        appArgs.push_back(w2a(expandLaunchArg(arg)));
    }

    // Minecraft 1.8.9 defaults to 854x480. Soar splash / NanoVG use those fields as the
    // render size, so without an explicit size the logo sits in the bottom-left of the
    // CoreWindow swapchain. Prefer the live CoreWindow size published by SetWindow.
    {
        wchar_t launchW[32] = {};
        wchar_t launchH[32] = {};
        const DWORD wLen = GetEnvironmentVariableW(oneClientLoader ? L"MC_VIEW_WIDTH" : L"MC_LAUNCH_WIDTH", launchW, 32);
        const DWORD hLen = GetEnvironmentVariableW(oneClientLoader ? L"MC_VIEW_HEIGHT" : L"MC_LAUNCH_HEIGHT", launchH, 32);
        int width = 0;
        int height = 0;
        if (wLen > 0 && wLen < 32) width = _wtoi(launchW);
        if (hLen > 0 && hLen < 32) height = _wtoi(launchH);
        if (oneClientLoader && (width < 320 || height < 240)) {
            width = 1280;
            height = 720;
        }
        if (width < 320) width = soarLoader ? 1920 : 0;
        if (height < 240) height = soarLoader ? 1080 : 0;
        if (width > 0 && height > 0) {
            // Replace any prior --width/--height from manifests.
            auto stripDim = [](std::vector<std::string>& args, const char* key) {
                for (size_t i = 0; i + 1 < args.size();) {
                    if (args[i] == key) {
                        args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                            args.begin() + static_cast<std::ptrdiff_t>(i + 2));
                    } else {
                        ++i;
                    }
                }
            };
            stripDim(appArgs, "--width");
            stripDim(appArgs, "--height");
            appArgs.push_back("--width");
            appArgs.push_back(std::to_string(width));
            appArgs.push_back("--height");
            appArgs.push_back(std::to_string(height));
            if (soarLoader || oneClientLoader) {
                bool hasFs = false;
                for (const auto& a : appArgs) {
                    if (a == "--fullscreen") { hasFs = true; break; }
                }
                if (!hasFs) appArgs.push_back("--fullscreen");
            }
            WriteLogF(L"Launch framebuffer size %dx%d", width, height);
        }
    }
    if (loaderId == LoaderId::NeoForge && !neoForgeUniversalJar.empty()) {
        if (GetFileAttributesW(neoForgeUniversalJar.c_str()) != INVALID_FILE_ATTRIBUTES) {
            WriteLogF(L"NeoForge universal jar available for launch-handler discovery: %s", neoForgeUniversalJar.c_str());
        } else {
            WriteLogF(L"NeoForge universal jar missing for launch-handler discovery: %s", neoForgeUniversalJar.c_str());
        }
    }

    fprintf(af, "# JVM options\n");
    for (const auto& opt : vmOptionStorage) {
        fprintf(af, "%s\n", opt.c_str());
    }
    fprintf(af, "# Main class\n%s\n", w2a(effectiveMainClass).c_str());
    fprintf(af, "# App args\n");
    for (size_t i = 0; i < appArgs.size(); ++i) {
        fprintf(af, "%s\n", launchdiag::DiagnosticMinecraftAppArg(appArgs, i).c_str());
    }
    fclose(af);
    WriteLog(L"Embedded JVM options written");
    reportProgress(
        L"Starting Java runtime",
        L"Loading the embedded JVM.",
        0.24f);

    HMODULE jvmModule = nullptr;
    if (!PreloadJvm(exeDir, jreDir, packagedJreRelativeDir, nativesDir, &jvmModule)) {
        return false;
    }

    auto createJavaVm = reinterpret_cast<JNI_CreateJavaVM_t>(GetProcAddress(jvmModule, "JNI_CreateJavaVM"));
    if (!createJavaVm) {
        WriteLogF(L"GetProcAddress(JNI_CreateJavaVM) failed err=%u", GetLastError());
        return false;
    }

    std::vector<JavaVMOption> vmOptions(vmOptionStorage.size());
    for (size_t i = 0; i < vmOptionStorage.size(); ++i) {
        vmOptions[i].optionString = const_cast<char*>(vmOptionStorage[i].c_str());
        vmOptions[i].extraInfo = nullptr;
    }

    JavaVMInitArgs vmArgs = {};
    // Soar / javaRuntime=legacy boots HotSpot 8, which only accepts up to JNI_VERSION_1_8.
    // Asking for JNI_VERSION_21 returns JNI_EVERSION (-3) and never starts LaunchWrapper.
    vmArgs.version = java8Runtime ? JNI_VERSION_1_8 : JNI_VERSION_21;
    vmArgs.nOptions = static_cast<jint>(vmOptions.size());
    vmArgs.options = vmOptions.data();
    // Java 8 rejects unknown -XX / -Xlog flags when this is false; keep modern targets strict.
    vmArgs.ignoreUnrecognized = java8Runtime ? JNI_TRUE : JNI_FALSE;

    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
    WriteLogF(L"JNI_CreateJavaVM requesting version=0x%08X java8=%d",
        static_cast<unsigned>(vmArgs.version),
        java8Runtime ? 1 : 0);
    const jint createResult = createJavaVm(&vm, reinterpret_cast<void**>(&env), &vmArgs);
    WriteLogF(L"JNI_CreateJavaVM => %d", createResult);
    if (createResult != JNI_OK || !vm || !env) {
        if (createResult == JNI_EVERSION) {
            WriteLog(L"JNI_CreateJavaVM failed: JNI version unsupported by this JRE");
        } else if (createResult == JNI_ENOMEM) {
            WriteLog(L"JNI_CreateJavaVM failed: not enough memory for the JVM heap");
        }
        return false;
    }
    g_embeddedJvmUsed = true;
    {
        // App.cpp reads this before the heap exists, so that one says nothing about headroom
        unsigned long long limitMb = 0;
        unsigned long long usedMb = 0;
        if (ReadAppMemoryBudget(limitMb, usedMb)) {
            WriteLogF(L"app memory after jvm create: %llu of %llu MB", usedMb, limitMb);
        }
    }
    reportProgress(
        L"Starting Java runtime",
        L"Java is online. Preparing loader startup next.",
        0.38f);

    if (!LoaderPrepareArtifactsAfterJvm(env, loaderCtx, effectiveClassPath, neoForgeStartedWithGameClassPath)) {
        DestroyEmbeddedJvm(vm, env);
        return false;
    }
    reportProgress(
        (L"Loading " + loaderLabel).c_str(),
        L"Loader artifacts are ready. Minecraft main is starting next.",
        0.52f);

    jclass mainClass = env->FindClass(w2a(mainClassPath).c_str());
    if (!mainClass || CheckAndLogJavaException(env, (L"FindClass(" + effectiveMainClass + L")").c_str())) {
        DestroyEmbeddedJvm(vm, env);
        return false;
    }

    jmethodID mainMethod = env->GetStaticMethodID(mainClass, "main", "([Ljava/lang/String;)V");
    if (!mainMethod || CheckAndLogJavaException(env, L"GetStaticMethodID(main)")) {
        DestroyEmbeddedJvm(vm, env);
        return false;
    }

    jclass stringClass = env->FindClass("java/lang/String");
    if (!stringClass || CheckAndLogJavaException(env, L"FindClass(String)")) {
        DestroyEmbeddedJvm(vm, env);
        return false;
    }

    jobjectArray argv = env->NewObjectArray(static_cast<jsize>(appArgs.size()), stringClass, nullptr);
    if (!argv || CheckAndLogJavaException(env, L"NewObjectArray")) {
        DestroyEmbeddedJvm(vm, env);
        return false;
    }

    for (jsize i = 0; i < static_cast<jsize>(appArgs.size()); ++i) {
        jstring value = env->NewStringUTF(appArgs[i].c_str());
        if (!value || CheckAndLogJavaException(env, L"NewStringUTF")) {
            DestroyEmbeddedJvm(vm, env);
            return false;
        }
        env->SetObjectArrayElement(argv, i, value);
        env->DeleteLocalRef(value);
        if (CheckAndLogJavaException(env, L"SetObjectArrayElement")) {
            DestroyEmbeddedJvm(vm, env);
            return false;
        }
    }

    WriteLogF(L"Invoking %s.main via embedded JVM", effectiveMainClass.c_str());
    reportProgress(
        (L"Loading " + loaderLabel).c_str(),
        L"Mods and libraries are starting. The Mojang loading screen appears once graphics initialize.",
        0.64f);
    const std::wstring modsetHash = telemetry::ComputeModsetHash(userModsDir);
    WriteTextFile(CrashLaunchMarkerPath(exeDir),
        std::wstring(L"minecraftVersion=") + minecraftVersion + L"\n" +
        L"launchVersion=" + launchVersion + L"\n" +
        L"jreDir=" + jreDir + L"\n" +
        L"gameDir=" + gameDir + L"\n" +
        L"nativesDir=" + nativesDir + L"\n" +
        L"launcherBuild=" + telemetry::LauncherBuild() + L"\n" +
        L"loader=" + loader + L"\n" +
        L"loaderVersion=" + loaderVersion + L"\n" +
        L"modsetHash=" + modsetHash + L"\n");
    DeleteFileW(LaunchSuspendedMarkerPath(exeDir).c_str());

    telemetry::LaunchContext telemetryContext;
    telemetryContext.launcherBuild = telemetry::LauncherBuild();
    telemetryContext.mcVersion = minecraftVersion;
    telemetryContext.loader = loader;
    telemetryContext.loaderVersion = loaderVersion;
    telemetryContext.modsetHash = modsetHash;
    const unsigned long long presentedFramesAtLaunch = ShimPresentedFrames();
    telemetry::BeginLaunch(telemetryContext);
    telemetry::SendLaunch();

    std::atomic<bool> javaMainRunning{ true };
    // getAllStackTraces is a safepoint, every dump stalls the render thread
    const bool alwaysDumpThreads = !GetEnvVarString(L"BANDIT_JAVA_THREAD_DUMPS").empty();
    std::thread javaMainWatchdog([
        &javaMainRunning,
        vm,
        effectiveMainClass,
        alwaysDumpThreads,
        presentedFramesAtLaunch]() {
        // MemoryManager is a winrt static, without an apartment here every read throws
        const HRESULT roHr = RoInitialize(RO_INIT_MULTITHREADED);
        unsigned seconds = 0;
        bool firstFrameSent = false;
        while (javaMainRunning.load()) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            ++seconds;
            if (!firstFrameSent && ShimPresentedFrames() > presentedFramesAtLaunch) {
                firstFrameSent = true;
                WriteLogF(L"First successful buffer swap after %u seconds", seconds);
                telemetry::SendFirstFrame();
            }
            if ((seconds % 5) != 0) continue;
            if (javaMainRunning.load()) {
                unsigned long long limitMb = 0;
                unsigned long long usedMb = 0;
                if (ReadAppMemoryBudget(limitMb, usedMb)) {
                    WriteLogF(L"%s.main still running after %u seconds, app memory %llu of %llu MB",
                        effectiveMainClass.c_str(), seconds, usedMb, limitMb);
                } else {
                    WriteLogF(L"%s.main still running after %u seconds", effectiveMainClass.c_str(), seconds);
                }
                const bool dumpDue = alwaysDumpThreads
                    ? (seconds == 15 || (seconds >= 30 && (seconds % 30) == 0))
                    : (seconds == 15 || seconds == 45);
                if (dumpDue) {
                    DumpJavaThreadStacks(vm, (effectiveMainClass + L".main watchdog").c_str());
                }
            }
        }
        if (SUCCEEDED(roHr)) {
            RoUninitialize();
        }
    });

    env->CallStaticVoidMethod(mainClass, mainMethod, argv);
    javaMainRunning.store(false);
    if (javaMainWatchdog.joinable()) {
        javaMainWatchdog.join();
    }

    if (CheckAndClearReturnToLauncherSignal(env, L"CallStaticVoidMethod(main)")) {
        LogTextFileTail(javaLog, L"java_output.log");
        LogTextFileTail(stderrLogPath, L"stderr_stream.log");
        WriteLog(L"Minecraft requested return to launcher");
        telemetry::SendExit();
        telemetry::EndLaunch();
        StopLogTailers();
        DeleteFileW(CrashLaunchMarkerPath(exeDir).c_str());
        return true;
    }

    if (CheckAndLogJavaMainException(env, L"CallStaticVoidMethod(main)")) {
        LogTextFileTail(javaLog, L"java_output.log");
        LogTextFileTail(stderrLogPath, L"stderr_stream.log");
        WriteLog(L"Embedded JVM failed after startup; terminating host process to avoid JVM/native reuse");
        StopLogTailers();
        CreateCrashReportZip(exeDir, L"Java exception after Minecraft startup");
        // the local crash screen links to the zip written above
        telemetry::ReportSoftCrash(exeDir);
        telemetry::EndLaunch();
        DeleteFileW(CrashLaunchMarkerPath(exeDir).c_str());
        ExitProcess(1);
        return false;
    }

    WriteLogF(L"%s.main returned", effectiveMainClass.c_str());
    g_minecraftRunning.store(false);
    WriteLog(L"Minecraft exited normally; returning to launcher menu");
    telemetry::SendExit();
    telemetry::EndLaunch();
    StopLogTailers();
    DeleteFileW(CrashLaunchMarkerPath(exeDir).c_str());
    return true;
}
