#!/bin/bash
# 构建 macOS Universal（Intel x86_64 + Apple Silicon arm64）应用并打包成可安装 DMG。
# 用法：./scripts/package_macos.sh
# 可用环境变量：QT_PREFIX（默认 /Users/think/Qt/6.11.0/macos）
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
QT_PREFIX="${QT_PREFIX:-/Users/think/Qt/6.11.0/macos}"
MACDEPLOYQT="$QT_PREFIX/bin/macdeployqt"
VERSION="1.1.0"
APP_NAME="EnglishDictation"
DIST_DIR="$ROOT/dist"
DMG_PATH="$DIST_DIR/${APP_NAME}-${VERSION}-macOS-universal.dmg"

if [ ! -x "$MACDEPLOYQT" ]; then
    echo "找不到 macdeployqt：$MACDEPLOYQT" >&2
    echo "请通过 QT_PREFIX 指定 Qt 安装路径，例如：QT_PREFIX=/path/to/Qt/6.11.0/macos $0" >&2
    exit 1
fi

cd "$ROOT"
echo "==> 配置 Release（x86_64;arm64）"
cmake --preset macos-release -DCMAKE_PREFIX_PATH="$QT_PREFIX"

echo "==> 构建"
cmake --build --preset macos-release

APP="$ROOT/build/macos-release/${APP_NAME}.app"
if [ ! -d "$APP" ]; then
    echo "构建后没有找到 ${APP}" >&2
    exit 1
fi

echo "==> macdeployqt 部署 Qt 框架与插件"
"$MACDEPLOYQT" "$APP" -always-overwrite -verbose=1

echo "==> Ad-hoc 签名"
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"

ARCHS="$(lipo -archs "$APP/Contents/MacOS/${APP_NAME}")"
echo "==> 可执行文件架构：${ARCHS}"
echo "$ARCHS" | grep -q "x86_64"
echo "$ARCHS" | grep -q "arm64"

mkdir -p "$DIST_DIR"
STAGE="$ROOT/build/dmg-stage"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"

cat > "$STAGE/使用说明.txt" <<'EOF'
英语听写 EnglishDictation v1.1.0（macOS Universal，Intel + Apple Silicon）

安装：把 EnglishDictation.app 拖到 Applications 文件夹。

离线使用：应用已内置 6 个单元共 140 个单词的英语/中文语音（去重后 277 段），
不需要联网，也不需要启动 TTS Gateway，打开即可直接听写。

使用：打开应用 → 左侧点单元卡片切换词表 → 点单元右侧「听写」按顺序自动听写，
或直接点任意单词单独听写。每个单词读 2 遍英语、2 遍中文意思，再停顿
（默认 15 秒，可在右上角卡片调整），然后进入下一个单词。

TTS Gateway（可选）：只在更换朗读音色或重新生成语音时需要。
右上角「设置」里可以填写 NAS 服务注册页（默认 http://192.168.50.60）后点击
「从 NAS 查找网关」，也可以手动填写 TTS Gateway 地址或留空只用内置语音。
EOF

echo "==> 生成 DMG"
rm -f "$DMG_PATH"
hdiutil create -volname "EnglishDictation" -srcfolder "$STAGE" -ov -format UDZO "$DMG_PATH" >/dev/null
hdiutil verify "$DMG_PATH" >/dev/null

MNT="$(mktemp -d /tmp/yed-dmg.XXXXXX)"
trap 'hdiutil detach "$MNT" >/dev/null 2>&1 || true; rmdir "$MNT" >/dev/null 2>&1 || true' EXIT
hdiutil attach "$DMG_PATH" -nobrowse -readonly -mountpoint "$MNT" >/dev/null
test -d "$MNT/${APP_NAME}.app"
test -L "$MNT/Applications"
test -f "$MNT/使用说明.txt"
lipo -archs "$MNT/${APP_NAME}.app/Contents/MacOS/${APP_NAME}" | grep -q "x86_64"
lipo -archs "$MNT/${APP_NAME}.app/Contents/MacOS/${APP_NAME}" | grep -q "arm64"
hdiutil detach "$MNT" >/dev/null
rmdir "$MNT"
trap - EXIT

echo "==> 完成：$DMG_PATH"
ls -lh "$DMG_PATH"