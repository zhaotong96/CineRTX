# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# 文件路径: cmake/RtxFfmpegScriptBat.cmake
# 功能说明: 写出调度前述两脚本的 build_ffmpeg_static.bat 批处理包装，脚本配方内嵌于本模块的括号正文

include_guard(GLOBAL)

function(rtx_ffmpeg_write_bat_script SCRIPTS_DIR)
    file(WRITE "${SCRIPTS_DIR}/build_ffmpeg_static.bat" [=[@echo off
setlocal

REM SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
REM Auto-generated FFmpeg surgical static build wrapper (stored in ffmpeg-scripts,
REM separate from BUILD_DIR so rm -rf "${BUILD_DIR}" never deletes running scripts).

set "TOOLCHAIN_SH=build_ffmpeg_static_msvc.sh"
set "USE_MSVC=1"
if defined RTX_ZIG set "USE_MSVC="
if not defined USE_MSVC goto :check_msvc_done

REM ---- 1. Try to establish MSVC before enabling delayed expansion ----
REM vcvars64.bat / vsdevcmd.bat fails ("not was unexpected at this time") when
REM invoked with enabledelayedexpansion active or inside parenthesized blocks.
where cl.exe >nul 2>&1
if not errorlevel 1 goto :check_msvc_done

set "VS_DIR="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VS_DIR=%%i"
)
if not defined VS_DIR goto :verify_cl
if not exist "%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat" goto :verify_cl
echo [CineRTX-FFmpeg] Initializing MSVC x64 environment from %VS_DIR%...
call "%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

:verify_cl
where cl.exe >nul 2>&1
if errorlevel 1 set "USE_MSVC="

:check_msvc_done
setlocal enabledelayedexpansion

REM ---- 2. Zig/MinGW-w64 cross path when MSVC is unavailable or bypassed ----
if not defined USE_MSVC (
    set "ZIG_EXE="
    if defined RTX_ZIG set "ZIG_EXE=!RTX_ZIG!"
    if not defined ZIG_EXE (
        for /f "delims=" %%i in ('where zig.exe 2^>nul') do (
            if not defined ZIG_EXE set "ZIG_EXE=%%i"
        )
    )
    if defined ZIG_EXE (
        echo [CineRTX-FFmpeg] Using Zig/MinGW-w64 cross path: !ZIG_EXE!
        set "RTX_ZIG=!ZIG_EXE!"
        set "TOOLCHAIN_SH=build_ffmpeg_static_zig.sh"
        for %%D in ("!ZIG_EXE!") do set "PATH=%%~dpD;!PATH!"
    ) else (
        echo [CineRTX-FFmpeg] ERROR: neither cl.exe nor zig could be found.
        exit /b 1
    )
)

REM ---- 3. Find bash.exe (RTX_BASH, PATH, Git.exe relative, PortableGit, MSYS2) ----
set "BASH_CMD="
if defined RTX_BASH (
    if exist "!RTX_BASH!" set "BASH_CMD=!RTX_BASH!"
)
if not defined BASH_CMD (
    where bash.exe >nul 2>&1
    if !errorlevel! equ 0 (
        for /f "delims=" %%i in ('where bash.exe') do (
            if not defined BASH_CMD (
                echo "%%~fi" | findstr /i "System32\bash.exe" >nul
                if errorlevel 1 set "BASH_CMD=%%~fi"
            )
        )
    )
)
if not defined BASH_CMD (
    where git.exe >nul 2>&1
    if !errorlevel! equ 0 (
        for /f "delims=" %%g in ('where git.exe') do (
            for %%d in ("%%~dpg..") do (
                if not defined BASH_CMD if exist "%%~fd\bin\bash.exe" set "BASH_CMD=%%~fd\bin\bash.exe"
                if not defined BASH_CMD if exist "%%~fd\usr\bin\bash.exe" set "BASH_CMD=%%~fd\usr\bin\bash.exe"
            )
        )
    )
)
if not defined BASH_CMD (
    for %%p in (
        "C:\Program Files\Git\bin\bash.exe"
        "C:\Program Files\Git\usr\bin\bash.exe"
        "C:\Program Files (x86)\Git\bin\bash.exe"
        "%LOCALAPPDATA%\Programs\Git\bin\bash.exe"
        "%LOCALAPPDATA%\Programs\Git\usr\bin\bash.exe"
        "C:\msys64\usr\bin\bash.exe"
    ) do (
        if not defined BASH_CMD if exist %%p set "BASH_CMD=%%~p"
    )
)
if not defined BASH_CMD (
    for /d %%g in (
        "%USERPROFILE%\program\PortableGit*"
        "%USERPROFILE%\program\Git*"
        "%USERPROFILE%\scoop\apps\git\current"
        "C:\Program Files\Git*"
        "C:\Program Files (x86)\Git*"
        "C:\Program Files\PortableGit*"
        "%LOCALAPPDATA%\Programs\Git*"
    ) do (
        if not defined BASH_CMD if exist "%%~fg\bin\bash.exe" set "BASH_CMD=%%~fg\bin\bash.exe"
        if not defined BASH_CMD if exist "%%~fg\usr\bin\bash.exe" set "BASH_CMD=%%~fg\usr\bin\bash.exe"
    )
)

if not defined BASH_CMD (
    echo [CineRTX-FFmpeg] ERROR: bash.exe not found. Git for Windows / PortableGit or MSYS2 is required.
    exit /b 1
)

echo [CineRTX-FFmpeg] Using bash: !BASH_CMD!

REM ---- 4. Append bash's bin and usr\bin to the END of PATH ----
REM Keeping them at the end ensures MSVC's link.exe always wins over GNU /usr/bin/link.exe
REM while still providing sh.exe, cygpath.exe, sed.exe, grep.exe, stat.exe, rm.exe to make.exe!
for %%D in ("!BASH_CMD!") do (
    set "BASH_DIR=%%~dpD"
    for %%R in ("!BASH_DIR!..") do (
        if exist "%%~fR\usr\bin" (
            set "PATH=!PATH!;!BASH_DIR!;%%~fR\usr\bin"
        ) else (
            set "PATH=!PATH!;!BASH_DIR!"
        )
    )
)

set "SCRIPT_DIR=%~dp0"
set "SH_SCRIPT=!SCRIPT_DIR!!TOOLCHAIN_SH!"
set "SH_SCRIPT=!SH_SCRIPT:\=/!"

"!BASH_CMD!" "!SH_SCRIPT!" %*
exit /b %errorlevel%
]=])
endfunction()
