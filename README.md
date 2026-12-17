# JavaXbox · Bandit Launcher

[![Nightly build](https://github.com/devaxto/JavaXbox/actions/workflows/nightly.yml/badge.svg?branch=main)](https://github.com/devaxto/JavaXbox/actions/workflows/nightly.yml)
![Xbox Series S and X](https://img.shields.io/badge/Xbox-Series%20S%20%7C%20X-107c10)
![Developer Mode](https://img.shields.io/badge/Developer%20Mode-UWP-0078d4)

Play **Minecraft Java Edition on Xbox Series S and Series X** in Developer Mode. Bandit signs you in with Microsoft, checks ownership and downloads the official game files. Keep separate profiles for modern modpacks and OneClient 1.8.9.

**[Download the nightly APPX](https://github.com/devaxto/JavaXbox/releases/download/nightly/BanditLauncher-nightly.appx)** · [SHA-256](https://github.com/devaxto/JavaXbox/releases/download/nightly/BanditLauncher-nightly.sha256) · [Release notes](https://github.com/devaxto/JavaXbox/releases/tag/nightly) · [Build from source](docs/BUILDING.md)

> [!IMPORTANT]
> This fork of [Bandit Launcher by veroxsity / BanditVault](https://github.com/veroxsity/JavaUWP) publishes experimental builds. Back up your worlds before updating. You need Developer Mode, a network connection, free storage and a Microsoft account that owns Minecraft Java Edition. Xbox One is currently unsupported.

**Using Fabric 1.20.1?** Choose the [OneClient x64 APPX](https://github.com/devaxto/JavaXbox/releases/download/oneclient-1.8.9-ornithe/BanditLauncher-oneclient-1.8.9-ornithe.appx). Version 1.0.0.23 of that package includes the server keyboard for OneClient 1.8.9 and Fabric 1.20.1 and 1.20.4. The 1.0.0.23 nightly omitted the Fabric 1.20.1 controller module. Install only one package.

## Get started

1. Download the x64 APPX above. Install it through Xbox Device Portal in Developer Mode.
2. Open **Bandit Launcher**. Go to [microsoft.com/link](https://www.microsoft.com/link) on a second device and enter the code shown on your console.
3. Choose a profile and a Minecraft version. Start with **Fabric** for modern Minecraft or **OneClient 1.8.9 → Base** for legacy servers.
4. Press **Play** and let the first download finish. The launcher fetches the game, loader, libraries and assets for that profile.

## Add a multiplayer server

Open **Multiplayer → Add Server**. Select **Server Name** with **A** and enter a label on the Xbox keyboard. Select **Server Address** and enter the host, including the port if required, for example `play.example.org:25565`. Choose **Done** to save. Select the saved entry and choose **Join Server**.

The keyboard opens when a supported field receives focus. Close it before navigating the menu. A physical keyboard remains available if Xbox declines the on-screen keyboard. The new server input path targets OneClient 1.8.9, Fabric 1.20.x and the other bundled controller adapters. Modded screens with custom text fields may need separate support. Console verification is pending.

## OneClient 1.8.9

Open **OneClient [+] → Client / Render** to change mode. Fully quit and reopen Bandit after switching.

| Mode | What loads | When to use it |
| --- | --- | --- |
| **Base** | Minecraft menus and the LWJGL2 UWP bridge | Start here to check input and server performance. |
| **Original** | 14 JARs including PolyPlus, OneConfig and Pylon | Select **OC** at the top right of the Minecraft title screen for the original interface. Press D-pad Up or Right Shift in game for OneConfig. |
| **Pack** | 78 of 80 JARs from the locked bundle | Test the wider mod set. SoundFix and Windows Priority Boost require unavailable desktop features. |

Original and Pack start with the Minecraft title screen to avoid loading the Compose splash and lobby during startup. You can go straight to **Multiplayer** with the mods loaded, or select **OC** for PolyPlus.

**Black screen after Play?** Quit Bandit from Xbox Home using **Menu → Quit**. Reopen it and press **Play** without selecting Original again. An interrupted startup triggers Base recovery. Check **Last step** and [the recovery guide](docs/ONECLIENT-1.8.9.md) if it repeats.

[Supported targets](#supported-targets) · [Profiles](#profiles) · [Remote Files](#remote-files) · [Storage](#persistent-storage) · [Known issues](#known-issues) · [License](#license-and-ownership)

## Supported Targets

| Target | State | Notes |
| --- | --- | --- |
| `26.2 + Fabric 0.19.3` | Experimental | First calendar versioned target. Unobfuscated client with no Fabric intermediary, LWJGL 3.4.1, and the Java 25 runtime. |
| `1.21.11 + Fabric 0.19.2` | Supported | Current default target with bundled controller support. Base game has been tested. |
| `1.21.1 + Fabric 0.19.2` | Testing | Base game, bundled controller support, and Cobblemon have been verified. Uses Java 21 for mods that require it. |
| `1.21.1 + NeoForge 21.1.233` | Experimental | Base game, Sodium, JEI, and Modrinth modpack installs have been tested. Includes the bundled controller bridge and uses Java 21. |
| `1.20.4 + Fabric 0.19.2` | Testing | Base game has been tested and includes bundled controller support. Uses Java 21. |
| `1.20.1 + Fabric 0.19.2` | Testing | Bundled Bandit controller layer. Uses Java 21. Still needs broader testing. |
| `1.20.1 + Forge 47.4.20` | Experimental | Initial Forge provider with bundled controller mod. Uses Java 21. |
| `1.19.2 + Fabric 0.14.25` | Testing | Base game and controller support have been tested. Uses Java 21. |
| `1.16.5 + Fabric 0.14.25` | Testing | Legacy target under active validation. Uses Java 21 and the built in controller layer. |
| `1.8.9 + Fabric/Ornithe 0.20.1` | Experimental | OneClient 1.8.9 Ornithe on Java 25 with LWJGL2 in Base and Pylon/SDL3 in Original and Pack. See [docs/ONECLIENT-1.8.9.md](docs/ONECLIENT-1.8.9.md). |

Other catalog entries (additional Forge versions, older vanilla targets, and future loaders) may appear in the launcher before their launch providers are finished. Fabric is the most mature path today; NeoForge and Forge 1.20.1 are experimental.

## Features

**Account and launch**

- Microsoft sign in with device code flow.
- Minecraft Java ownership verification before runtime downloads.
- Multiple Minecraft launch targets without rebuilding the APPX.
- Profile targets, so each profile can carry its own Minecraft version and loader.
- Launcher owned repair flow for runtime downloads.

**Downloads and storage**

- Dynamic official Minecraft, asset, library, Fabric, Forge, NeoForge, and OneClient 1.8.9 Ornithe downloads into UWP `LocalState`.
- Persistent isolated profile storage under UWP `LocalState`.
- Packaged current Java runtime (JDK 21 or newer) for the default target.
- Bundled Java 21 and optional Java 17 runtimes for mods and targets that require them.
- Java 25 for OneClient 1.8.9 Ornithe, either as the packaged current runtime or as a separate `jre25`.

**Mods and content**

- Modrinth browsing and install support for the selected target.
- Browser based mod, resource pack, and datapack uploads to the active profile.
- Per version Fabric loader support.
- Initial NeoForge 1.21.1 launch provider support.
- Experimental Forge 1.20.1 launch provider support.
- Built in Xbox compatibility mod with Minecraft and mod compatibility fixes.
- Bundled Xbox controller mods under `controller_mod/` for Fabric, Forge 1.20.1, and NeoForge 1.21.1.

**Xbox integration**

- Custom GLFW shim for UWP windowing, input, gamepad state, and EGL.
- Mesa based graphics path for Xbox Series consoles.
- Optional mouse relay: use a phone or PC as a mouse over the local network, in the launcher menus and in game.
- Native USB mouse when the Xbox delivers GameInput mouse readings to the app (no companion required).
- GameInput based controller support through the GLFW shim.
- Bundled Bandit controller layer for every supported Fabric target from `1.16.5` through `1.21.11`, `1.20.1` Forge, and `1.21.1` NeoForge.
- Shared OneClient controller mappings across LWJGL2 and SDL3.
- Shared controller settings at `config/bandit-controller.properties` (deadzones, look speed, toggle crouch/sprint).

**Diagnostics and file access**

- Remote file manager over your local network for uploads and log downloads.
- Current and previous run logs, plus packaged crash report zips.
- UWP tile assets and packaged menu panorama assets.

## Profiles

Each profile keeps its own game folder, mods, resource packs, saves, configs, and logs. Shared downloaded Minecraft libraries and assets are stored once and reused across profiles that need the same versions.

When you add a new profile, pick the Minecraft version and loader you want that profile to use. Switching profiles lets you keep separate mod setups or worlds without mixing files.

## Recommended Mods

For the best current experience, install recommended mods from the Mods page after signing in.

For modern Fabric targets:

- Sodium

For `1.21.1 + NeoForge 21.1.233`:

- Sodium
- JEI

For supported Fabric targets from `1.16.5` through `1.21.11`, plus `1.20.1` Forge, Bandit Launcher includes its own controller support layer. Press **View/Back** in-game to open Bandit Controller settings. Sodium can still help performance on Fabric, but older Sodium versions may need launcher compatibility settings that are seeded automatically.

Cobblemon has been verified on `1.21.1 + Fabric 0.19.2` using the Java 21 runtime.

## Remote Files

The launcher includes a remote file manager for devices on the same local network. Start it from the launcher, open the shown URL and PIN in a browser, then manage files without using Xbox Device Portal.

A profile picker lets you manage any profile, not just the active one. Remote Files can:

- Browse files in a full explorer: breadcrumbs, drag and drop upload, rename, delete, new folder, and an inline editor for text files like configs.
- Export and import full world saves as `.zip` files for the active profile.
- Upload `.jar` mods to the active profile.
- Upload `.zip` resource packs to the active profile.
- Upload `.zip` datapacks into a selected world under the active profile.
- Import Modrinth `.mrpack` files into the active profile.
- Export the active profile as a Modrinth-compatible `.mrpack` for use on PC.
- Browse active profile files, saves, mods, resource packs, logs, crash reports, and the shared runtime cache.
- Download current logs, previous run logs, and crash report zips for debugging.

Uploads are scoped to known safe folders. Remote Files does not provide arbitrary write access to all of `LocalState`.

## Persistent Storage

The installed app keeps downloaded runtime files, profiles, saves, configs, mods, resource packs, datapacks, logs, and crash reports in UWP `LocalState`. Updating or reinstalling the APPX should not wipe normal profile data.

Profile data is isolated by profile:

```text
LocalState
  profiles
    <profile-id>
      game
        mods
        resourcepacks
        saves
          <world>
            datapacks
        config
        screenshots
        logs
```

Shared downloaded runtime data is kept separately:

```text
LocalState
  game
    libraries
    versions
  assets
```

Launcher diagnostics are organized separately from game data:

```text
LocalState
  logs
    current
  logs_previous
  crash-reports
  state
```

`logs/current` is the latest launcher run. On the next launcher start, those files move to `logs_previous` before new logs are written. Crash report zips collect launcher logs, previous logs, profile game logs, and Minecraft crash files when possible.

## How It Works

At a high level, Bandit Launcher keeps the game inside one UWP process and adapts desktop Minecraft expectations to the Xbox sandbox:

1. `MC.Xbox.exe` starts as a UWP app.
2. The launcher checks for a saved Microsoft refresh token.
3. If needed, it shows a device code sign in screen for `microsoft.com/link`.
4. The launcher verifies Xbox and Minecraft Services ownership.
5. The signed in menu opens with Play, Mods, repair downloads, and sign out.
6. The selected profile chooses the launch target.
7. The app verifies and downloads official files for that target into `LocalState`.
8. The app seeds launcher owned support files and compatibility mods.
9. The app uses the selected profile's isolated game folder for saves, mods, resource packs, config, and logs.
10. The app publishes the live UWP `CoreWindow` for EGL.
11. The app loads `jvm.dll` and starts Java in the same process.
12. The selected loader launches Minecraft.
13. LWJGL loads the custom `glfw.dll`.
14. Mesa translates OpenGL calls to D3D12 on the Xbox graphics path.
15. Remote Files can be started from the launcher to upload profile files or download diagnostics from another device.

## Known Issues

These are the main areas still being worked on for the pre release:

- Forge support is experimental and currently focused on `1.20.1 + Forge 47.4.20`.
- Additional Forge versions and older vanilla targets are cataloged but not launchable yet.
- NeoForge support is new and currently focused on `1.21.1 + NeoForge 21.1.233`.
- Mod compatibility depends on each mod working inside the Xbox UWP sandbox.
- First launch can take a while because official files need to download.
- Chunk loading can still be choppy on some older versions.
- Some Java diagnostics may warn because the sandbox does not look like desktop Windows.
- Legacy graphics and controller support are still being tuned.
- OneClient 1.8.9 Ornithe is experimental. Original and Pack can stall during startup. Base is the recovery mode. See [docs/ONECLIENT-1.8.9.md](docs/ONECLIENT-1.8.9.md).

## Videos And Streaming

You may make public videos, streams, screenshots, reviews, benchmarks, tutorials, and other creator content about Bandit Launcher.

Creator content must:

- Credit veroxsity / BanditVault and include a visible link to the official project page or another official BanditVault page.
- Use legitimate Microsoft/Xbox sign in and Minecraft Java ownership verification.
- Avoid sharing generated APPX packages, private builds, modified builds, source archives, mirrors, or re uploads.
- Avoid instructions, patches, scripts, configuration, or links intended to bypass Microsoft/Xbox authentication, Minecraft ownership checks, token validation, account checks, or entitlement enforcement.
- Avoid implying endorsement by veroxsity / BanditVault, Microsoft, Mojang, Xbox, Minecraft, Fabric, Forge, NeoForge, LWJGL, Mesa, or other third parties unless permission has been given separately.

## For Developers

Detailed build, patching, architecture, compatible mods, FAQs and legal notes live in `docs/`.

- [Building](docs/BUILDING.md): requirements, cache setup, packaging, nightly workflow.
- [Architecture](docs/ARCHITECTURE.md): UWP host layout, launch flow, and loader modules.
- [OneClient 1.8.9 Ornithe](docs/ONECLIENT-1.8.9.md): locked pack versions, Pylon/SDL3 path, and Xbox-only limits.
- [Patching notes](docs/PATCHING.md): why Fabric, GLFW, and sandbox patches exist.
- [Legal notes](docs/LEGAL.md): licensing, redistribution, and nightly package rules.
- [Privacy](docs/PRIVACY.md): account data, opt-in telemetry, and the local network servers.
- [Contributing](CONTRIBUTING.md): auth policy and contribution expectations.
- [FAQ](docs/FAQ.md) - Contains answers to frequent questions asked by many users.

Quick local build from the repo root:

```powershell
.\scripts\setup.ps1
.\build.ps1
```

Generated build output goes to `staging` and `output`. These folders are ignored by git.

To preview or apply cleanup:

```powershell
.\scripts\clean.ps1
.\scripts\clean.ps1 -Apply
```

## Repo Layout

| Path | Purpose |
| --- | --- |
| `MC.Xbox/` | UWP host app: sign in, launcher UI, downloads, profiles, mods, and JVM launch. |
| `glfw_shim/` | Replacement `glfw.dll` for UWP windowing, input, gamepad state, and EGL. |
| `oneclient_uwp/` | CoreWindow SDL3 driver, OneClient UWP compat mod, and Xbox control mapping for 1.8.9 Ornithe. |
| `mouse_support/` | Standalone `mouse_support.dll` that owns relay mouse input; linked into the GLFW shim and loaded by the launcher. |
| `compat_mod/` | Fabric compatibility mod for Minecraft, mod, filesystem, and graphics fixes. |
| `controller_mod/` | Shared controller core plus Fabric and Forge Xbox controller mods built under `runtime/version-mods/`. |
| `patch/` | Patched Fabric Loader and securejarhandler classes used by the build. |
| `scripts/` | Setup, cleanup, asset, patch, manifest, and build helpers. |
| `config/` | Launch target catalog used by the launcher and build. |
| `mesa-runtime/` | Mesa UWP runtime DLLs used by local builds. |
| `tools/mouse-relay/` | Bandit Mouse Relay companion apps (Windows and Android) that send mouse input to the console over UDP. |
| `build.ps1` | Main APPX build script. |
| `docs/` | Build, architecture, patching, and legal notes. |

This repo does not include Minecraft game files, signed APPX packages, or local signing certificates. Runtime game files are downloaded by the installed app after ownership verification.

## License And Ownership

Original project code in this repository is available under the custom terms in [LICENSE](LICENSE). Private use is allowed with credit. Public forks, redistribution, mirrors, modified public copies, and packaged builds require prior written permission from veroxsity / BanditVault.

Videos, streams, screenshots, reviews, benchmarks, tutorials, and other creator content are allowed when they follow the attribution, redistribution, endorsement, and authentication rules in [LICENSE](LICENSE).

Redistribution of generated APPX packages, including nightly and pre release packages, is not permitted without prior written permission.

Removing, bypassing, disabling, stubbing, faking, or making optional Microsoft/Xbox authentication or Minecraft entitlement checks is not permitted.

Minecraft, Fabric, Mojang assets, Mesa, LWJGL, Java, and other external components remain under their own licenses and terms.
