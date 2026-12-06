# CrystalDiskMark WinUI 3 front-end

An alternative CrystalDiskMark UI built with WinUI 3 (Windows App SDK 2.7, C++/WinRT). The MFC application in the repository root is unchanged.

* Unpackaged and framework-dependent (`WindowsPackageType=None`, `WindowsAppSDKSelfContained=false`): the exe uses the shared Windows App Runtime 2.7 instead of carrying a copy of it (about 10 MB instead of about 120 MB on disk). If the runtime is missing, the app offers to open the download page at startup. Install it with the [Windows App Runtime installer](https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads), or set `WindowsAppSDKSelfContained=true` to bundle it.
* Requires Windows 10 version 1809 (build 17763) or later.
* Relaunches itself elevated at startup, like the MFC build (`RunAsRestart`).
* `BenchmarkEngine` is an MFC-free port of `DiskBench.cpp`. It uses the same DiskSpd command lines, shared-memory latency channel, test-file preparation and score calculation, so results match the MFC build.
* Settings use the same `[Setting]` keys as the MFC build, stored in `DiskMarkWinUI.ini` next to the exe. Strings come from the existing `CdmResource\Language\*.lang` files.

## Build

Requires Visual Studio 2022 or later with the "Desktop development with C++" and "WinUI application development" (C++ WinUI app development tools) workloads.

```
cd WinUI
nuget restore DiskMarkWinUI\packages.config -PackagesDirectory packages
msbuild DiskMarkWinUI.sln -p:Configuration=Release -p:Platform=x64
```

Output goes to `Build\WinUI\<Platform>\<Configuration>\`.

DiskSpd and the language files are distributed with CrystalDiskMark in the `CdmResource` folder, not in this repository. Put `CdmResource` in the repository root, or pass `-p:CdmResourceDir=<path>\CdmResource\`. The build then copies `CdmResource\diskspd` and `CdmResource\Language` next to the exe.
