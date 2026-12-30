# 构建、测试并打包 EnglishDictation Windows x64 版本。
# 产物：dist\EnglishDictation-<version>-windows-x64\ 与同名 .zip（以及 .msi）
param(
    [string]$Version = '1.1.1',
    [string]$QtDir = 'C:\Qt\6.8.3\msvc2022_64'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $repo

. (Join-Path $PSScriptRoot 'windows_env.ps1')

function Find-CMakeTool([string]$Name) {
    $cmd = Get-Command "$Name.exe" -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $fallback = Join-Path ${env:ProgramFiles} "CMake\bin\$Name.exe"
    if (Test-Path -LiteralPath $fallback) { return $fallback }
    throw "找不到 $Name.exe"
}

function Remove-Checked([string]$Path, [switch]$Recurse) {
    for ($i = 0; $i -lt 6; $i++) {
        if (-not (Test-Path -LiteralPath $Path)) { return }
        try {
            if ($Recurse) { Remove-Item -Recurse -Force -LiteralPath $Path -ErrorAction Stop }
            else { Remove-Item -Force -LiteralPath $Path -ErrorAction Stop }
            return
        } catch {
            if ($i -eq 5) { throw }
            Start-Sleep -Milliseconds 600
        }
    }
}

function Run-Checked([string]$Exe, [string[]]$Arguments, [string]$Action) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Action 失败（退出码 $LASTEXITCODE）" }
}

$cmake = Find-CMakeTool 'cmake'
$ctest = Find-CMakeTool 'ctest'
$windeployqt = Join-Path $QtDir 'bin\windeployqt.exe'
if (-not (Test-Path -LiteralPath $windeployqt)) { throw "找不到 windeployqt：$windeployqt" }
$env:Path = (Join-Path $QtDir 'bin') + ';' + $env:Path

Write-Host '== 1/5 配置 Release 构建'
Run-Checked $cmake @('--preset', 'windows-release') 'CMake 配置'

Write-Host '== 2/5 编译'
Run-Checked $cmake @('--build', '--preset', 'windows-release', '--parallel', '1') '编译'

Write-Host '== 3/5 运行测试'
Run-Checked $ctest @('--preset', 'windows-release') '单元测试'

$builtExe = Join-Path $repo 'build\windows-release\EnglishDictation.exe'
if (-not (Test-Path -LiteralPath $builtExe)) { throw "编译产物不存在：$builtExe" }

Write-Host '== 4/5 组装发行目录并部署 Qt'
$distRoot = Join-Path $repo 'dist'
$packageName = "EnglishDictation-$Version-windows-x64"
$packageDir = Join-Path $distRoot $packageName
Remove-Checked -Path $packageDir -Recurse
New-Item -ItemType Directory -Force -Path $packageDir | Out-Null
Copy-Item -LiteralPath $builtExe -Destination (Join-Path $packageDir 'EnglishDictation.exe')

Run-Checked $windeployqt @('--release', '--no-translations', '--dir', $packageDir,
    (Join-Path $packageDir 'EnglishDictation.exe')) 'windeployqt 部署'

# windeployqt 的 --compiler-runtime 只附带 vc_redist 安装程序，这里改为把 MSVC 运行库 DLL 直接放进安装目录，
# 解压即可运行，不需要管理员安装运行库。
$crtDir = $null
if ($env:VCToolsRedistDir) {
    $candidate = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT'
    if (Test-Path -LiteralPath $candidate) { $crtDir = $candidate }
}
if (-not $crtDir) {
    $redistRoot = Join-Path $vsInstall.Trim() 'VC\Redist\MSVC'
    $crtDir = Get-ChildItem -LiteralPath $redistRoot -Recurse -Directory -Filter 'Microsoft.VC143.CRT' |
        Where-Object { $_.FullName -match '\\x64\\' } |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (-not $crtDir) { throw '找不到 MSVC x64 CRT 运行库目录（Microsoft.VC143.CRT）' }
Get-ChildItem -LiteralPath $crtDir -Filter '*.dll' | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $packageDir -Force
}
$vcRedistExe = Join-Path $packageDir 'vc_redist.x64.exe'
if (Test-Path -LiteralPath $vcRedistExe) { Remove-Item -Force -LiteralPath $vcRedistExe }

$readmeText = @"
EnglishDictation $Version（Windows 64 位）使用说明

1. 解压整个文件夹后，双击 EnglishDictation.exe 即可运行，无需安装 Qt 或 Python。
   也可以使用同目录的英文 .msi 安装包安装到当前用户目录并创建桌面/开始菜单快捷方式。
2. 已内置 6 个单元、140 个单词、277 段离线语音，不联网、不启动 TTS Gateway 也能完整听写。
3. 在左侧选择单元，点击「听写」按顺序自动听写，或点击任意中文词条单独听写。
   每个单词先读 2 遍英语，再读 2 遍中文意思，然后停顿 15 秒（可在 1-60 秒之间调整）。
4. 设置里可以填写 NAS 服务注册页和可选的 TTS Gateway 地址、更换音色；不填写时会直接使用内置语音。
   也可以勾选「使用 TTS Gateway 重新生成语音」，或点击「重新生成全部语音」用网关生成并缓存 277 段语音。
5. 如果 Windows 提示“已保护你的电脑”，点击“更多信息 -> 仍要运行”即可。
"@
Set-Content -LiteralPath (Join-Path $packageDir 'README.txt') -Value $readmeText -Encoding UTF8

Write-Host '== 5/5 运行部署包自检并压缩'
# 用部署目录里的独立 DLL 运行自检，确认不依赖开发机 Qt 环境。
$savedPath = $env:Path
$env:Path = ($env:SystemRoot + '\System32;' + $env:SystemRoot)
$exeInPackage = Join-Path $packageDir 'EnglishDictation.exe'
# 这是 GUI 子系统程序，PowerShell 直接调用不会等待，必须用 Start-Process -Wait 才能拿到真实退出码。
$selfTest = Start-Process -FilePath $exeInPackage -ArgumentList '--self-test' -Wait -PassThru
$selfTestCode = $selfTest.ExitCode
$env:Path = $savedPath
if ($selfTestCode -ne 0) { throw "部署包自检失败（退出码 $selfTestCode）" }

$zipPath = Join-Path $distRoot "$packageName.zip"
Remove-Checked -Path $zipPath
Compress-Archive -Path $packageDir -DestinationPath $zipPath -CompressionLevel Optimal

$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zipPath).Hash.ToLowerInvariant()
$size = (Get-Item -LiteralPath $zipPath).Length
Write-Host ("打包完成：{0}" -f $zipPath)
Write-Host ("大小：{0:N1} MB，SHA-256：{1}" -f ($size / 1MB), $hash)