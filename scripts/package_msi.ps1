# 将已经打包好的 Windows 发行目录制作成可安装的 MSI（WiX Toolset 3.14，per-user 安装，无需管理员权限）。
# 产物：dist\EnglishDictation-<version>-windows-x64.msi
param(
    [string]$Version = '1.1.2',
    [string]$PackageDir = '',
    [string]$WixDir = 'C:\dev\tools\wix314',
    [switch]$BuildPackage,
    [string]$QtDir = 'C:\Qt\6.8.3\msvc2022_64'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $repo

function Run-Checked([string]$Exe, [string[]]$Arguments, [string]$Action) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Action 失败（退出码 $LASTEXITCODE）" }
}

if ($BuildPackage) {
    & (Join-Path $PSScriptRoot 'package_windows.ps1') -Version $Version -QtDir $QtDir
    if ($LASTEXITCODE -ne 0) { throw 'package_windows.ps1 失败' }
}

if ([string]::IsNullOrWhiteSpace($PackageDir)) {
    $PackageDir = Join-Path $repo "dist\EnglishDictation-$Version-windows-x64"
}
if (-not (Test-Path -LiteralPath (Join-Path $PackageDir 'EnglishDictation.exe'))) {
    throw "发行目录不存在或不完整：$PackageDir；请先运行 scripts\package_windows.ps1"
}

$candle = Join-Path $WixDir 'candle.exe'
$light = Join-Path $WixDir 'light.exe'
$heat = Join-Path $WixDir 'heat.exe'
foreach ($tool in @($candle, $light, $heat)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "找不到 WiX 工具：$tool" }
}

$stage = Join-Path $repo 'build\msi'
if (Test-Path -LiteralPath $stage) { Remove-Item -Recurse -Force -LiteralPath $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

Write-Host '== 1/4 收集发行目录文件'
$filesWxs = Join-Path $stage 'ProductFiles.wxs'
Run-Checked $heat @('dir', $PackageDir, '-cg', 'ProductFiles', '-dr', 'INSTALLFOLDER',
    '-srd', '-sreg', '-scom', '-sfrag', '-var', 'var.PackageDir', '-gg', '-g1',
    '-out', $filesWxs) 'WiX heat 收集文件'

Write-Host '== 2/4 生成 MSI 定义文件'
$iconPath = Join-Path $repo 'resources\AppIcon.ico'
$licensePath = Join-Path $repo 'installer\License.rtf'
$templatePath = Join-Path $repo 'installer\Product.wxs.in'
if (-not (Test-Path -LiteralPath $iconPath)) { throw "找不到图标：$iconPath" }
if (-not (Test-Path -LiteralPath $licensePath)) { throw "找不到许可协议：$licensePath" }
$template = Get-Content -LiteralPath $templatePath -Raw -Encoding UTF8
$wxs = $template.Replace('@VERSION@', $Version).
    Replace('@ICON_PATH@', [System.Security.SecurityElement]::Escape($iconPath)).
    Replace('@LICENSE_RTF@', [System.Security.SecurityElement]::Escape($licensePath))
$productWxs = Join-Path $stage 'Product.wxs'
Set-Content -LiteralPath $productWxs -Value $wxs -Encoding UTF8

Write-Host '== 3/4 编译与链接 MSI'
Run-Checked $candle @('-arch', 'x64', '-ext', 'WixUIExtension',
    "-dPackageDir=$PackageDir", '-out', (Join-Path $stage 'Product.wixobj'),
    $productWxs) 'WiX candle（Product）'
Run-Checked $candle @('-arch', 'x64', "-dPackageDir=$PackageDir", '-out',
    (Join-Path $stage 'ProductFiles.wixobj'), $filesWxs) 'WiX candle（ProductFiles）'

$distDir = Join-Path $repo 'dist'
New-Item -ItemType Directory -Force -Path $distDir | Out-Null
$msiPath = Join-Path $distDir "EnglishDictation-$Version-windows-x64.msi"
if (Test-Path -LiteralPath $msiPath) {
    for ($i = 0; $i -lt 5; $i++) {
        try { Remove-Item -Force -LiteralPath $msiPath -ErrorAction Stop; break }
        catch { if ($i -eq 4) { throw }; Start-Sleep -Milliseconds 500 }
    }
}
# 这是 perUser 安装（安装到当前用户的 LocalAppData），ICE38/ICE64/ICE91 会按 perMachine 假设报错，
# 与 Windows Installer 的 perUser 模式不冲突，这里显式跳过这三项校验。
Run-Checked $light @('-ext', 'WixUIExtension', '-cultures:en-us',
    '-sice:ICE38', '-sice:ICE64', '-sice:ICE91',
    '-out', $msiPath, (Join-Path $stage 'Product.wixobj'),
    (Join-Path $stage 'ProductFiles.wixobj')) 'WiX light 生成 MSI'

Write-Host '== 4/4 计算 MSI 信息'
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $msiPath).Hash.ToLowerInvariant()
$size = (Get-Item -LiteralPath $msiPath).Length
Write-Host ("MSI 打包完成：{0}" -f $msiPath)
Write-Host ("大小：{0:N1} MB，SHA-256：{1}" -f ($size / 1MB), $hash)