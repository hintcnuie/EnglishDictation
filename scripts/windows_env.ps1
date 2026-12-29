# 在当前 PowerShell 会话中加载 Visual Studio 2022 x64 编译环境（cl / rc / link 等）。
# 用法：在脚本中 dot-source 本文件，再调用 cmake / ninja。
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) {
    throw "找不到 vswhere.exe：$vswhere"
}
$vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) {
    throw '找不到已安装 MSVC x64 工具链的 Visual Studio 2022。'
}
$vcvars = Join-Path $vsInstall.Trim() 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) {
    throw "找不到 vcvars64.bat：$vcvars"
}
$cmd = if ($env:ComSpec) { $env:ComSpec } else { 'C:\Windows\System32\cmd.exe' }
$envLines = & $cmd /c "`"$vcvars`" >nul && set"
foreach ($line in $envLines) {
    $idx = $line.IndexOf('=')
    if ($idx -gt 0) {
        Set-Item -Path ("Env:" + $line.Substring(0, $idx)) -Value $line.Substring($idx + 1)
    }
}

# 本机 vcvars64 没有自动登记 Windows SDK（WindowsSdkDir 为空），这里显式补齐 rc/mt 和 SDK 头文件/库路径。
if (-not $env:WindowsSdkDir) {
    $sdkRoot = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
    $includeRoot = Join-Path $sdkRoot 'Include'
    $libRoot = Join-Path $sdkRoot 'Lib'
    $sdkVersion = Get-ChildItem -LiteralPath $includeRoot -Directory |
        Where-Object { Test-Path -LiteralPath (Join-Path (Join-Path $libRoot $_.Name) 'um\x64') } |
        Sort-Object Name -Descending | Select-Object -First 1
    if (-not $sdkVersion) {
        throw "找不到可用的 Windows 10/11 SDK（$sdkRoot）"
    }
    $ver = $sdkVersion.Name
    $env:WindowsSdkDir = "$sdkRoot\"
    $env:WindowsSDKVersion = "$ver\"
    $env:UCRTVersion = $ver
    $sdkInclude = @(
        (Join-Path $sdkRoot "Include\$ver\ucrt"),
        (Join-Path $sdkRoot "Include\$ver\shared"),
        (Join-Path $sdkRoot "Include\$ver\um"),
        (Join-Path $sdkRoot "Include\$ver\winrt"),
        (Join-Path $sdkRoot "Include\$ver\cppwinrt")
    ) -join ';'
    $sdkLib = @(
        (Join-Path $sdkRoot "Lib\$ver\ucrt\x64"),
        (Join-Path $sdkRoot "Lib\$ver\um\x64")
    ) -join ';'
    $env:INCLUDE = $sdkInclude + ';' + $env:INCLUDE
    $env:LIB = $sdkLib + ';' + $env:LIB
    $env:Path = (Join-Path $sdkRoot "bin\$ver\x64") + ';' + $env:Path
}