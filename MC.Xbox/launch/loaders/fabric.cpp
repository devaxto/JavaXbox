#include "fabric.h"

#include "loader_common.h"
#include "minecraft_launch.h"
#include "profiles.h"
#include "runtime_config.h"

#include "launcher_common.h"
#include "runtime_manager.h"

static bool OneClientSkipModFile(const std::wstring& fileName) {
    const std::wstring lower = ToLowerW(fileName);
    return lower.find(L"windowspriorityboost") != std::wstring::npos ||
        lower.find(L"legacy-lwjgl3") != std::wstring::npos ||
        lower.find(L"polyplus") != std::wstring::npos ||
        lower.find(L"spark-") != std::wstring::npos ||
        lower.find(L"polyblur") != std::wstring::npos ||
        lower.find(L"legacyguiblur") != std::wstring::npos ||
        lower.find(L"screencapper") != std::wstring::npos ||
        lower.find(L"oneconfig") != std::wstring::npos ||
        lower.find(L"polycompose") != std::wstring::npos ||
        lower.find(L"polydium") != std::wstring::npos;
}

static void PurgeOneClientSkippedStagedMods(const std::wstring& modsDir) {
    if (!DirectoryExists(modsDir)) return;
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW((modsDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0 || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0))) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!OneClientSkipModFile(fd.cFileName)) continue;
        const std::wstring path = modsDir + L"\\" + fd.cFileName;
        if (DeleteFileW(path.c_str())) {
            WriteLogF(L"Removed previously staged OneClient desktop-only mod: %s", fd.cFileName);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void RewriteStagedPylonJars(const std::wstring& modsDir, const std::wstring& packageDir) {
    if (!DirectoryExists(modsDir)) return;
    const std::wstring banditSdl3 = packageDir + L"\\natives\\oneclient\\SDL3.dll";
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW((modsDir + L"\\pylon-*.jar").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring path = modsDir + L"\\" + fd.cFileName;
        if (!RewriteOneClientPylonJar(path, banditSdl3)) {
            WriteLogF(L"Pylon UWP rewrite failed: %s", path.c_str());
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void CopyOneClientDownloadedMods(const std::wstring& srcDir, const std::wstring& dstDir) {
    EnsureDirectoryTree(dstDir);
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW((srcDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0 || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0))) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (OneClientSkipModFile(fd.cFileName)) {
            WriteLogF(L"Skipping OneClient desktop-only mod: %s", fd.cFileName);
            continue;
        }
        const std::wstring src = srcDir + L"\\" + fd.cFileName;
        const std::wstring dst = dstDir + L"\\" + fd.cFileName;
        CopyFileW(src.c_str(), dst.c_str(), FALSE);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void CopyOneClientResourcePacks(const std::wstring& srcDir, const std::wstring& dstDir) {
    if (!DirectoryExists(srcDir)) return;
    EnsureDirectoryTree(dstDir);
    WIN32_FIND_DATAW fd = {};
    const HANDLE h = FindFirstFileW((srcDir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.cFileName[0] == L'.' && (fd.cFileName[1] == 0 || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0))) {
            continue;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring src = srcDir + L"\\" + fd.cFileName;
        const std::wstring dst = dstDir + L"\\" + fd.cFileName;
        CopyFileW(src.c_str(), dst.c_str(), FALSE);
        WriteLogF(L"Seeded OneClient resource pack %s", fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

void FabricFinalizeVersionInfo(
    MinecraftVersionInfo& info,
    const LaunchTarget& target,
    const std::wstring& packageDir,
    const LaunchTarget& defaultTarget) {
    const std::wstring packagedLoaderJar = packageDir + L"\\runtime\\libraries\\net\\fabricmc\\fabric-loader\\" +
        target.loaderVersion + L"\\fabric-loader-" + target.loaderVersion + L".jar";

    if (info.mainClass.empty()) info.mainClass = L"net.fabricmc.loader.impl.launch.knot.KnotClient";
    if (!IsOneClientTarget(target)) {
        info.extraJvmArgs.clear();
        info.extraGameArgs.clear();
    }

    if (GetFileAttributesW(packagedLoaderJar.c_str()) != INVALID_FILE_ATTRIBUTES) {
        info.loaderJar = packagedLoaderJar;
    }

    info.supported = !info.manifestPath.empty() &&
        !info.assetIndex.empty() && !info.launchVersion.empty() &&
        !info.mainClass.empty() && !info.loaderJar.empty() && !info.bundledModsDir.empty();
}

void FabricBeforeLaunch(const LoaderPreLaunchContext& ctx) {
    if (!IsOneClientTarget(ctx.versionInfo.targetId)) return;

    const std::wstring downloadedMods = ctx.exeDir + L"\\game\\oneclient\\mods";
    const std::wstring stagedMods = ctx.exeDir + L"\\runtime\\oneclient-mods";
    if (DirectoryExists(downloadedMods)) {
        CopyOneClientDownloadedMods(downloadedMods, stagedMods);
        PurgeOneClientSkippedStagedMods(stagedMods);
        RewriteStagedPylonJars(stagedMods, ctx.packageDir);
        WriteLogF(L"Staged OneClient 1.8.9 Ornithe mods from %s", downloadedMods.c_str());
    } else {
        WriteLogF(L"OneClient mods have not been downloaded yet: %s", downloadedMods.c_str());
    }
    CopyOneClientResourcePacks(
        ctx.exeDir + L"\\game\\oneclient\\resourcepacks",
        ctx.gameDir + L"\\resourcepacks");
}

void FabricCollectExtraClasspathJars(const LoaderPreLaunchContext& ctx, std::vector<std::wstring>& jars) {
    if (ctx.versionInfo.loaderJar.empty()) {
        CollectJars(ctx.packagedLibrariesDir, jars);
    }
}

void FabricAddJvmOptions(const LoaderJvmContext& ctx, std::vector<std::string>& vmOptions) {
    vmOptions.push_back("-Dfabric.log.file=" + w2a(fwd(ctx.fabricLogPath)));
    if (VerboseLoggingEnabled()) {
        vmOptions.push_back("-Dfabric.log.level=debug");
        vmOptions.push_back("-Dfabric.debug.throwDirectly=true");
    } else {
        vmOptions.push_back("-Dfabric.log.level=info");
    }
    vmOptions.push_back("-Dfabric.gameJarPath=" + w2a(fwd(ctx.clientJar)));
    vmOptions.push_back("-Dfabric.modsFolder=" + w2a(fwd(ctx.userModsDir)));

    std::vector<std::wstring> fabricAddMods;
    if (DirectoryExists(ctx.bundledModsDir)) {
        fabricAddMods.push_back(ctx.bundledModsDir);
    }
    const std::wstring oneClientMods = ctx.exeDir + L"\\runtime\\oneclient-mods";
    if (IsOneClientTarget(ctx.minecraftVersion + L"-fabric-" + ctx.loaderVersion) &&
        DirectoryExists(oneClientMods)) {
        fabricAddMods.push_back(oneClientMods);
    }
    if (ctx.launchVersion.find(L"fabric-loader-0.14.") != std::wstring::npos &&
        DirectoryExists(ctx.userModsDir)) {
        fabricAddMods.push_back(ctx.userModsDir);
    }
    if (!fabricAddMods.empty()) {
        std::wstring addModsValue;
        for (const std::wstring& path : fabricAddMods) {
            if (!addModsValue.empty()) addModsValue += L";";
            addModsValue += fwd(path);
        }
        vmOptions.push_back("-Dfabric.addMods=" + w2a(addModsValue));
        WriteLogF(L"Fabric addMods paths: %s", addModsValue.c_str());
    }
}
