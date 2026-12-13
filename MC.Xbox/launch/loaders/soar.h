#pragma once

#include <string>
#include <vector>

#include "loader.h"

void SoarFinalizeVersionInfo(
    MinecraftVersionInfo& info,
    const LaunchTarget& target,
    const std::wstring& packageDir,
    const LaunchTarget& defaultTarget);
void SoarCollectExtraClasspathJars(const LoaderPreLaunchContext& ctx, std::vector<std::wstring>& jars);
void SoarAddJvmOptions(const LoaderJvmContext& ctx, std::vector<std::string>& vmOptions);
