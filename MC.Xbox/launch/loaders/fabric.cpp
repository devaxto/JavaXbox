#include "fabric.h"

#include "loader_common.h"
#include "minecraft_launch.h"
#include "profiles.h"
#include "runtime_config.h"

#include "launcher_common.h"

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
    if (IsOneClientTarget(ctx.minecraftVersion + L"-fabric-" + ctx.loaderVersion)) {
        if (!ctx.originalOneClientMods.empty()) {
            vmOptions.push_back("-Dbandit.oneclient.original=true");
            vmOptions.push_back("-Dfabric.debug.disableModIds=crashpatch,windows-priority-boost,polyblur,blur,screencapper,spark");
            fabricAddMods.insert(fabricAddMods.end(), ctx.originalOneClientMods.begin(), ctx.originalOneClientMods.end());
            WriteLogF(L"OneClient original: %u locked mods via Pylon", static_cast<unsigned>(ctx.originalOneClientMods.size()));
        } else {
            vmOptions.push_back("-Dbandit.oneclient.lwjglDir=" +
                w2a(fwd(ctx.exeDir + L"\\game\\libraries\\oneclient\\lwjgl2")));
            // A profile may contain CrashPatch under any filename. Block it by Fabric ID.
            std::string disabled = "-Dfabric.debug.disableModIds=crashpatch";
            for (const wchar_t* id : { L"legacy-skin-layers", L"legacy-waveycapes", L"itemphysiclite",
                                       L"tooltipscroll", L"keyyyyyyyy" }) {
                const auto marker = ctx.gameDir + L"\\config\\bandit-off-" + id;
                if (GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES) {
                    disabled += "," + w2a(id);
                    WriteLogF(L"OneClient disabled by player: %s", id);
                }
            }
            vmOptions.push_back(disabled);
            // Pass individual locked JARs. Never scan the staging directory from older builds.
            const std::wstring downloads = ctx.exeDir + L"\\game\\oneclient\\mods\\";
            vmOptions.push_back("-Dbandit.oneclient.pack=" + w2a(fwd(downloads)));
            for (const wchar_t* name : {
                L"ornithe-standard-libraries-0.22.2.jar",
                L"fabric-language-kotlin-1.14.4+kotlin.2.5.0.jar",
                L"Sarcio-1.2.1.jar",
                L"starlight-1.0.0+1.8.9.jar",
                L"asynclogger-2.2.3+1.8.9-ornithe.jar",
                L"exploint-1.1.0+mc1.8.9.jar",
                L"LegacySkinLayers-1.0.2.jar",
                L"LegacyWaveyCapes-1.0.3.jar",
                L"O-ItemPhysicLite-1.1.1.jar",
                L"Tooltip-Scroll-Ornithe-1.1.0.jar",
                L"Keyyyyyyyy-3.2.0+fabric.jar"
            }) {
                const std::wstring jar = downloads + name;
                if (FileExistsNonEmpty(jar)) {
                    fabricAddMods.push_back(jar);
                } else {
                    WriteLogF(L"Missing OneClient mod: %s", jar.c_str());
                }
            }
            WriteLog(L"OneClient: CrashPatch disabled by Fabric ID");
        }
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
