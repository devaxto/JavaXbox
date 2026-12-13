#include "soar.h"

#include "loader_common.h"
#include "minecraft_launch.h"

#include "launcher_common.h"

namespace {

std::wstring SoarRuntimeDir(const std::wstring& packageDir) {
    return packageDir + L"\\runtime\\soar";
}

std::wstring SoarClientJarPath(const std::wstring& packageDir) {
    return SoarRuntimeDir(packageDir) + L"\\SoarClient-Release.jar";
}

std::wstring SoarLibsDir(const std::wstring& packageDir) {
    return SoarRuntimeDir(packageDir) + L"\\libs";
}

bool DirHasOptiFineJar(const std::wstring& libsDir) {
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((libsDir + L"\\OptiFine*.jar").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        h = FindFirstFileW((libsDir + L"\\optifine*.jar").c_str(), &fd);
    }
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return true;
}

bool SoarHasOptiFine(const std::wstring& packageDir, const std::wstring& exeDir = L"") {
    if (DirHasOptiFineJar(SoarLibsDir(packageDir))) return true;
    if (!exeDir.empty()) {
        const std::wstring localLibs = exeDir + L"\\runtime\\soar\\libs";
        if (localLibs != SoarLibsDir(packageDir) && DirHasOptiFineJar(localLibs)) return true;
    }
    return false;
}

}  // namespace

void SoarFinalizeVersionInfo(
    MinecraftVersionInfo& info,
    const LaunchTarget& target,
    const std::wstring& packageDir,
    const LaunchTarget& defaultTarget) {
    (void)defaultTarget;

    // Soar is a LaunchWrapper client overlay, not a Fabric/Forge modpack target.
    info.missingBundledModsDir.clear();
    info.bundledModsDir.clear();

    if (info.mainClass.empty()) {
        info.mainClass = L"net.minecraft.launchwrapper.Launch";
    }
    if (info.launchVersion.empty()) {
        info.launchVersion = target.minecraftVersion + L"-soar-" + target.loaderVersion;
    }
    if (info.assetIndex.empty()) {
        info.assetIndex = L"1.8";
    }

    info.extraJvmArgs.clear();
    info.extraGameArgs.clear();
    // OptiFine must register transformers BEFORE Soar mixins rewrite the same classes.
    if (SoarHasOptiFine(packageDir)) {
        info.extraGameArgs.push_back(L"--tweakClass");
        info.extraGameArgs.push_back(L"optifine.OptiFineTweaker");
        WriteLog(L"Soar: OptiFine jar detected — OptiFineTweaker enabled");
    } else {
        WriteLog(L"Soar: OptiFine jar missing under runtime\\soar\\libs (OptiFineTweaker skipped)");
    }
    info.extraGameArgs.push_back(L"--tweakClass");
    info.extraGameArgs.push_back(L"me.eldodebug.soar.injection.mixin.SoarTweaker");
    info.extraGameArgs.push_back(L"--userProperties");
    info.extraGameArgs.push_back(L"{}");
    info.extraGameArgs.push_back(L"--userType");
    info.extraGameArgs.push_back(L"mojang");

    const std::wstring soarJar = SoarClientJarPath(packageDir);
    if (GetFileAttributesW(soarJar.c_str()) != INVALID_FILE_ATTRIBUTES) {
        info.loaderJar = soarJar;
    }

    const bool hasJre8 =
        GetFileAttributesW((packageDir + L"\\jre8\\bin\\server\\jvm.dll").c_str()) != INVALID_FILE_ATTRIBUTES;

    info.supported = !info.manifestPath.empty() &&
        !info.assetIndex.empty() &&
        !info.launchVersion.empty() &&
        !info.mainClass.empty() &&
        !info.loaderJar.empty() &&
        hasJre8;
}

void SoarCollectExtraClasspathJars(const LoaderPreLaunchContext& ctx, std::vector<std::wstring>& jars) {
    CollectJars(SoarLibsDir(ctx.packageDir), jars);

    const std::wstring localLibs = ctx.exeDir + L"\\runtime\\soar\\libs";
    if (localLibs != SoarLibsDir(ctx.packageDir)) {
        CollectJars(localLibs, jars);
    }
}

void SoarAddJvmOptions(const LoaderJvmContext& ctx, std::vector<std::string>& vmOptions) {
    (void)ctx;
    vmOptions.push_back("-XX:-DisableExplicitGC");
}
