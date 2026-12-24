Windows MSVC Bootstrap
======================

This directory contains a Windows-native dependency bootstrap path for an
MSVC-based build. It is intentionally separate from `depends/`, which is
currently centered around the MinGW host path.

Goals
-----

- Provide a native Windows bootstrap path suitable for Qt WebEngine.
- Pin the major Windows GUI stack to:
  - Qt `6.12.1` with WebEngine `6.140.1`
  - Boost `1.93.0`
  - OpenSSL `4.0.4`

What the bootstrap script does
------------------------------

`bootstrap.ps1` will:

1. import a Visual Studio x64 developer environment
2. install Qt `6.12.1` with WebEngine `6.140.1` using MSVC 2022 binaries via `aqtinstall`
3. build Boost `1.93.0` from source with MSVC
4. build OpenSSL `4.0.4` from source with MSVC
5. build Berkeley DB `4.8.30.NC` from source with MSVC
6. bootstrap `vcpkg` and install Windows-native support libraries currently
   used by the project:
   - `zlib` `1.4` (pinned vcpkg revision)
   - `libevent` `2.1.13-stable` (pinned overlay port)
   - `protobuf`
   - `qrencode`
   - `miniupnpc`
   - `zeromq`
7. write `env-msvc.ps1` with the resulting paths and pkg-config hints

Usage
-----

From a Windows PowerShell prompt on a machine with Visual Studio Build Tools:

```powershell
pwsh -File contrib/windows-msvc/bootstrap.ps1
. .\build-msvc\env-msvc.ps1
```

The script supports skip switches for iterative work:

```powershell
pwsh -File contrib/windows-msvc/bootstrap.ps1 -SkipQt -SkipBoost
```

CI usage
--------

The Windows x86-64 CI and release jobs use this bootstrap with `build-msys.sh`.
The packaging step checks for both WebEngine DLLs and `QtWebEngineProcess.exe`.
