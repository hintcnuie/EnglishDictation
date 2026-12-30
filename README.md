# EnglishDictation · 四上英语听写

人教 PEP 四年级上册英语单词听写桌面应用（C++20 + Qt 6 Widgets，CLion / CMake 工程，支持 Windows x64 与 macOS）。
听写内容与《英语单词默写_四上_人教PEP》默写纸 **6 个单元、140 条词目、顺序完全一致**。全部单词的英语/中文朗读语音已提前通过 TTS Gateway 录制并内置在 App 中（去重后 277 段），**不联网、不启动 TTS Gateway 也能完整听写**；只有在设置里更换音色或重新生成语音时才需要连接网关。

macOS 主界面：

![主界面](docs/screenshot.png)

Windows 主界面：

![Windows 主界面](docs/screenshot-windows.png)

## 功能

- **6 个单元词表**：U1 `Helping at home`（22）、U2 `My friends`（18）、U3 `Places we live in`（23）、U4 `Helping in the community`（25）、U5 `The weather and us`（27）、U6 `Changing for the seasons`（25）。
- **单元自动听写**：点击单元卡片右侧「▶ 听写」，按默写纸顺序逐词播放，并在停顿结束后自动进入下一个单词。
- **单词手动点播**：点击任意中文词条卡片，只听写当前这个单词，停顿结束后停下，不自动跳下一个。
- **固定听写节奏**：每个单词先读 **2 遍英语**，再读 **2 遍中文意思**，然后停顿 **15 秒**（可在 1–60 秒之间调整），之后进入下一个单词。
- **不显示英文答案**：界面只显示中文提示和题号，学生把听到的单词按顺序写到纸质默写纸上。
- **播放控制**：支持暂停/继续、重播本词、停止；当前词条会在词表中高亮并自动滚动到可见位置。
- **进度提示**：显示当前是第几个词、进行到「英语 1/2 → 英语 2/2 → 中文 1/2 → 中文 2/2 → 停顿倒计时」的哪一步，以及停顿进度条。
- **内置离线语音**：
  - 英语用 `girl_english_gentle`、中文用 `man_tingli_school_kaoshi` 提前录好全部 140 个词（去重后 277 段 WAV），打包进 App；
  - 默认音色直接播放内置录音，零等待、不需要网关；
  - 只有用户手动换了其他音色、或词库新增了还没内置录音的词时，才调用 TTS Gateway 合成。
- **TTS Gateway 联动（可选）**：
  - 自动从 NAS 服务注册页 `http://192.168.50.60`（接口 `/api/services.php`）发现 TTS Gateway，再依次尝试本机/局域网候选地址；
  - 读取 `/voices` 音色列表，自动选择名字含 `English`、`tingli` 的音色（详见下方「音色选择」）；
  - 合成结果按 `文本 + 音色 + 语言` 缓存在本地，缓存命中时秒开；自动听写停顿期间会预取下一个词的语音；
  - 自定义音色合成失败或断网时，自动回退到内置录音，保证听写不中断。
- **设置**：右上角「设置」或点击顶部状态标签可配置 NAS 服务注册页、TTS Gateway 地址（可留空）、从 NAS 查找网关、测试连接、手动指定英语/中文音色、勾选「使用 TTS Gateway 重新生成语音」并一键重新生成全部 277 段语音；设置自动保存。
- **可安装 MSI（Windows）**：`scripts/package_msi.ps1` 把发行目录封装成 per-user 安装包，双击后无需管理员权限即可安装到当前用户目录，并创建桌面与开始菜单快捷方式，支持标准卸载。

## 听写流程

```text
选单元 → 点单元「听写」或点某个单词
      → 英语 第 1 遍
      → 英语 第 2 遍
      → 中文意思 第 1 遍
      → 中文意思 第 2 遍
      → 停顿 N 秒（默认 15，1–60 可调）
      → 自动模式：下一个单词；手动模式：结束本词
```

细节说明：

- 朗读英文前会去掉默写纸里的中文括号注释：`child（复数 children）` 朗读 `child`，`leaf（复数 leaves）` 朗读 `leaf`；界面和高亮、词库里的答案仍保持默写纸原文。
- 朗读中文提示时只去掉括号符号、保留括号内文字：`体育（课）` 朗读 `体育课`，`（表示存在或发生）` 朗读 `表示存在或发生`。
- 朗读过程中点击「暂停」，继续时会从**当前单词的英语第 1 遍**重新开始，避免只听到半句。
- 在倒数停顿期间点击「暂停」，继续后按剩余秒数接着计时；此时修改停顿秒数对下一次停顿生效。
- 手动模式听完一个词后，点击别的单词会立即切过去；自动听写中点击任意单词也会切换为手动点播该词。

## 内置离线语音

- 预生成内容：6 个单元 140 个词条的英文（去重 138 条）+ 中文（去重 139 条），共 **277 段 WAV**，总大小约 22.3 MB（压缩进 Qt 资源后更小）。
- 资源位置：`resources/audio/*.wav`、`resources/audio/manifest.json`，通过 `audio.qrc` 编译进 App 和界面测试。
- 固定录制音色：英语 `girl_english_gentle`、中文 `man_tingli_school_kaoshi`（即自动选择的默认音色）。
- 播放优先级：
  1. 设置中勾选了「使用 TTS Gateway 重新生成语音」时，跳过内置录音，优先播放 `tts-cache` 中已重新生成的缓存；缓存不存在则调用 TTS Gateway 生成并缓存，网关不可用或合成失败时仍回退到内置录音；
  2. 未勾选时：请求音色与内置录制音色一致 → 直接播放内置录音；
  3. 自定义音色 → 本地缓存命中则播放缓存，否则调用 TTS Gateway 合成并缓存；
  4. 网关不可用或合成失败 → 自动回退到内置录音。
- 设置里的「重新生成全部语音」会按 277 段清单顺序调用 `POST /tts` 强制重新生成（忽略已有缓存），界面显示进度并支持停止；全部成功后自动勾选重新生成选项，保存后生效。已生成的缓存保存在本机，之后可离线复播。
- Qt 资源路径 `:/audio/...` 会先释放到本机缓存文件再交给 `afplay` / `PlaySoundW` 播放（两者都不能直接读取 qrc 资源路径）。
- 变更词库后要重新录制（需要能访问 TTS Gateway，例如 Windows ROG 上的 `http://127.0.0.1:8080` 或 Mac Mini 的 `http://192.168.50.246:8080`）：

```bash
# 编译预生成工具
cmake --preset macos-debug
cmake --build --preset macos-debug --target yed_prefetch_audio

# 重新合成全部语音并生成 resources/audio/manifest.json 与 audio.qrc
./build/macos-debug/yed_prefetch_audio --gateway http://192.168.50.63:8080 --concurrency 4 --force

# 重新配置 CMake（让 audio.qrc 进入构建），再构建/测试/打包
cmake --preset macos-debug && cmake --build --preset macos-debug
```

工具会跳过已有且合法的 WAV（不加 `--force` 可断点续跑），自动去重，输出进度、校验每个 WAV 头，并写入 `manifest.json` 和 `audio.qrc`。`--en-voice` / `--zh-voice` 可替换录制音色（默认按 `/voices` 自动挑选）。

## NAS 服务注册页与 TTS Gateway（可选）

TTS Gateway 不是听写运行的必要条件；它只用于重新生成语音或使用自定义音色。

- NAS 服务注册页：默认 `http://192.168.50.60`，服务列表接口为 `http://192.168.50.60/api/services.php`（格式见 [nas-service-nav](https://github.com/hintcnuie/nas-service-nav)）。
- 注册表中查找 `hosts[].services[]` 里名称带 `TTS Gateway` / `tts` 且在线（`online` / `is_up`）的服务，拼出 `proto://ip:port`。
- 「设置」中可以修改 NAS 服务注册页地址和 TTS Gateway 地址；TTS Gateway 地址可以留空（只用内置语音）。
- 自动查找网关的顺序：
  1. 设置中保存的 TTS Gateway 地址（如果有）
  2. 从 NAS 服务注册页 `/api/services.php` 解析出的在线 TTS Gateway
  3. 本机/局域网默认候选：`http://127.0.0.1:8080`、`http://127.0.0.1:8081`、`http://192.168.50.246:8080`、`http://192.168.50.249:8080`
- 用到的网关接口：
  - `GET /health` → `{"ok": true}`（网关探测）
  - `GET /voices` → 音色列表
  - `POST /tts` → JSON `{"text","voice","speed":1.0,"lang":"EN"|"ZH","cache":true}`，返回 `audio/wav`
- 真实合成（自定义音色/重新录制）需要网关后面的 IndexTTS worker 已启动，`/health` 里 `engines.indextts.available` 为 `true`，否则会报「worker 未启动」并回退内置录音（如果该词已有内置录音）。在 TTS Gateway 目录下的启动示例：

```bash
# 终端 1：网关
cd /Users/think/Documents-Local/dev/tts-gateway
TTS_DATA_DIR=$PWD .venv-desktop/bin/python -m desktop.runtime gateway

# 终端 2：IndexTTS MLX worker（Mac Apple Silicon）
cd /Users/think/Documents-Local/dev/tts-gateway
.venv-mlx/bin/python worker_mlx/worker_mlx.py --port 7860 --model_dir models/IndexTTS-2.5-mlx
```

也可以直接使用 TTS Gateway 打包好的 `TTS 网关.app` 托盘程序按需拉起 worker。

### 音色选择

自动模式下跳过 `mock` / `demo` 及被禁用的音色，其余按以下优先级选择：

| 语言 | 优先级（从高到低） |
| --- | --- |
| 英语（`EN`） | `girl_english_gentle` → `woman_tingli_kaoshi_english` → `man_english_nanshen` → `man_tingli_school_kaoshi` → 其他可用音色兜底 |
| 中文（`ZH`） | `man_tingli_school_kaoshi` → `woman_tingli_kaoshi_english` → `girl_english_gentle` → `man_english_nanshen` → 其他可用音色兜底 |

在「设置」中也可以把英语或中文音色改成非自动的指定音色；保存后立即生效。改动音色后会走 TTS Gateway 合成并缓存，没有网关时自动回退内置录音。顶部状态标签的悬浮提示会显示当前实际使用的网关地址、两个音色和内置语音数量。

### 缓存与等待时间

- 默认音色直接播放内置语音，没有合成等待。
- 本地 WAV 缓存目录（仅自定义音色或新词合成时使用）：由 `QStandardPaths::AppDataLocation` 决定，macOS 为 `~/Library/Application Support/hintcnuie/EnglishDictation/tts-cache/`，Windows 为 `%APPDATA%\hintcnuie\EnglishDictation\tts-cache\`；可用环境变量 `YED_CACHE_DIR` 覆盖，删除该目录即可清空缓存。
- 在 Mac Mini M4 上实测 IndexTTS MLX worker：英文短词首次合成约 3 秒，中文短词首次约 8 秒；Windows ROG（RTX 4090）约 1.7 秒 / 2.9 秒；相同文本第二次请求网关缓存或本地缓存均约 0.02 秒。

## 构建（Windows x64）

环境要求：

- Windows 10/11 x64
- Visual Studio 2022（MSVC v143 x64 工具链 + Windows 10/11 SDK）
- CMake ≥ 3.25
- Ninja（本机放在项目 conda 环境 `englishdictation` 的 `Scripts\ninja.exe`）
- Qt 6.8.3 MSVC 2022 64 位（开发机路径：`C:\Qt\6.8.3\msvc2022_64`）
- Python 3.12 专用 conda 环境 `englishdictation`（用于安装 `aqtinstall`、`ninja`）

准备工具链（只需一次）：

```powershell
conda create -y -n englishdictation python=3.12 pip
conda activate englishdictation
pip install aqtinstall ninja pillow
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O C:\Qt --archives qtbase qttools
```

> 说明：本机 `vcvars64.bat` 没有自动登记 Windows SDK，`scripts/windows_env.ps1` 会在加载 MSVC 环境后自动补齐 Windows SDK 的 `rc.exe`、`mt.exe`、头文件和库路径。
> `CMakePresets.json` 里的 Qt 与 Ninja 路径按当前开发机填写，换机器时改 `windows-base` 预设或直接传 `-DCMAKE_PREFIX_PATH=...`、`-DCMAKE_MAKE_PROGRAM=...`。

### 命令行构建与测试

```powershell
cd C:\dev\EnglishDictation
. .\scripts\windows_env.ps1
cmake --preset windows-release
cmake --build --preset windows-release

# 测试（需要 Qt 的 bin 目录在 PATH 中，package_windows.ps1 会自动处理）
$env:Path = "C:\Qt\6.8.3\msvc2022_64\bin;" + $env:Path
ctest --preset windows-release --output-on-failure

# 自检（GUI 子系统程序需用 Start-Process 等待）
Start-Process .\build\windows-release\EnglishDictation.exe -ArgumentList '--self-test' -Wait -PassThru
```

### Windows 打包

```powershell
# 生成释放目录 + zip（同时运行全部测试）
.\scripts\package_windows.ps1

# 生成可安装 MSI（WiX Toolset 3.14；默认从 C:\dev\tools\wix314 查找）
.\scripts\package_msi.ps1
```

`package_windows.ps1` 会：

1. 配置并编译 `windows-release`（MSVC 2022 x64 + Qt 6.8.3，Ninja，单线程编译避免 qrc 音频资源内存峰值）；
2. 运行全部 6 个测试；
3. 用 `windeployqt --release --no-translations` 部署 Qt DLL、平台插件和样式插件；
4. 把 MSVC 运行库 DLL（`vcruntime140.dll`、`msvcp140.dll` 等）直接复制进发行目录，不需要管理员安装 `vc_redist`；
5. 对部署目录里的 `EnglishDictation.exe --self-test` 做自检；
6. 生成 `dist\EnglishDictation-1.1.2-windows-x64\` 和 `dist\EnglishDictation-1.1.2-windows-x64.zip`（内含 `README.txt`）。

`package_msi.ps1` 用 `heat`/`candle`/`light` 生成 `dist\EnglishDictation-1.1.2-windows-x64.msi`：

- per-user 安装（`InstallScope="perUser"`），默认安装到 `%LOCALAPPDATA%\Programs\EnglishDictation`，无需管理员权限；
- 创建桌面与开始菜单快捷方式，产品信息带图标和帮助链接；卸载时清理安装目录及快捷方式；
- 使用同一个 UpgradeCode，支持后续版本升级；
- 安装/卸载冒烟：`msiexec /i dist\EnglishDictation-1.1.2-windows-x64.msi /qn`，`msiexec /x dist\EnglishDictation-1.1.2-windows-x64.msi /qn`。

Windows 音频后端使用系统自带的 `winmm`（`PlaySoundW` 异步播放 WAV，按 WAV 头计算时长触发播放完成，`stop()` 立即停止），不需要额外部署 Qt Multimedia 或编解码器。播放前 `AudioPlayer::materializeAudioFile()` 会把内置 `:/audio/...` 资源复制到 `%LOCALAPPDATA%\hintcnuie\EnglishDictation\cache\playable-audio`（随 Qt 缓存目录）再播放，修复了此前把 qrc 路径直接传给 `PlaySoundW` 导致无声的问题。macOS 仍使用 `/usr/bin/afplay`，同样先释放资源文件。

## 构建（macOS / CLion）

环境要求：

- macOS 13.0 及以上（Qt 6.11 构建最低版本为 13.0）
- Xcode Command Line Tools（`clang++`）
- CMake ≥ 3.25
- Qt 6（开发机路径：`/Users/think/Qt/6.11.0/macos`）

### 命令行

```bash
cd /Users/think/Documents-Local/dev/EnglishDictation

# Debug（当前主机架构，带测试）
cmake --preset macos-debug
cmake --build --preset macos-debug

# 运行
open build/macos-debug/EnglishDictation.app
# 或离屏自检
QT_QPA_PLATFORM=offscreen build/macos-debug/EnglishDictation.app/Contents/MacOS/EnglishDictation --self-test

# 测试
ctest --test-dir build/macos-debug --output-on-failure
```

> 说明：`CMakePresets.json` 里的 `CMAKE_PREFIX_PATH` 和 `CMAKE_MAKE_PROGRAM` 是当前 Mac 的路径（系统 `/usr/local/bin/ninja` 已损坏，所以指向 Qt 自带的 `/Users/think/Qt/Tools/Ninja/ninja`）。换机器时按实际 Qt / Ninja 路径修改，或直接传 `-DCMAKE_PREFIX_PATH=...`。

### CLion

1. `File → Open` 选择项目目录 `/Users/think/Documents-Local/dev/EnglishDictation`。
2. CLion 会自动识别 `CMakeLists.txt`；在 `Settings → Build, Execution, Deployment → CMake` 里选择 `clion-debug` 预设，或手动设置：
   - CMake options：`-DCMAKE_PREFIX_PATH=/Users/think/Qt/6.11.0/macos`
   - Build directory：`build/clion-debug`
3. 运行目标选 `EnglishDictation`（带 `MACOSX_BUNDLE`，会生成 `.app`）。

## 测试

```bash
ctest --test-dir build/macos-debug --output-on-failure
```

当前共 6 个测试可执行文件，在 Windows x64（MSVC 2022 + Qt 6.8.3）上全部通过：

| 测试 | 覆盖内容 |
| --- | --- |
| `yed_core_tests` | 6 单元 / 140 词词库数量、顺序、单元标题；朗读文本清洗；音色解析与优先级；听写四步顺序；无音色时的错误处理；NAS 注册表解析与 URL 归一化 |
| `yed_tts_client_tests` | 本地 mock TTS 网关：自动发现 `/health`、经 NAS 注册页 `/api/services.php` 发现网关、读取 `/voices`、`POST /tts` 参数、WAV 校验与缓存命中、网关报错信息 |
| `yed_dictation_flow_tests` | 用 mock 网关 + 测试音频后端跑完整控制器流程：自动听写两词的 11 个阶段顺序（英1→英2→中1→中2→停顿→下一词）、手动点播不跳词、切换/停止、停顿中暂停继续、朗读中暂停后从英语第 1 遍重启 |
| `yed_ui_smoke_tests` | 离屏 Qt Widgets 界面：内置语音立即可用且自动听写不请求网关、无任何网关配置时仍可自动听写、暂停/继续/停止、切换单元、手动点播、设置对话框刷新音色与保存；勾选重新生成语音后走网关请求、设置里一键重新生成全部 277 段语音并自动勾选保存 |
| `yed_offline_audio_tests` | 校验 140 词 / 277 段内置 WAV 清单、每个词 EN/ZH 资源都存在且为合法 WAV；无网关时 `TtsClient` 直接返回内置录音、自定义音色回退内置录音；无网关下控制器完整跑完两词自动听写 |
| `yed_audio_player_tests` | 内置 `:/audio/...` 资源释放为真实 WAV 文件并可被播放器读取；设置 `YED_TEST_REAL_AUDIO=1` 时用真实音频设备验证 `PlaySoundW` 能播放完成、播放中可立即停止 |

测试专用：`YED_AUDIO_FAKE=1` 时 `AudioPlayer` 不调用 `afplay`，而是在 5 ms 后模拟播放完成；`YED_CACHE_DIR` 可把语音缓存重定向到临时目录；生产运行不会设置这些变量。

## 打包 macOS Universal DMG

```bash
./scripts/package_macos.sh
```

脚本会：

1. 用 `macos-release` 预设构建 `x86_64;arm64` 通用二进制；
2. 调用 `macdeployqt` 把 Qt 框架和插件放进 `.app`；
3. 进行 ad-hoc 签名（`codesign --force --deep --sign -`）；
4. 用 `lipo -archs` 检查同时包含 `x86_64` 与 `arm64`；
5. 生成带 `Applications` 快捷方式和《使用说明.txt》的 `dist/EnglishDictation-1.1.0-macOS-universal.dmg` 并校验、挂载检查；内置的 277 段语音随 `audio.qrc` 编译进 `.app`，无需额外拷贝资源目录。

如果拷贝到别的 Mac 上首次打开提示「无法验证开发者」，右键应用选择「打开」，或执行：

```bash
xattr -dr com.apple.quarantine /Applications/EnglishDictation.app
```

第一版只支持 macOS；v1.1.0 起同时支持 Windows x64。音频播放后端已按平台适配：macOS 使用 `/usr/bin/afplay`，Windows 使用 `winmm` 的 `PlaySoundW` 异步播放 WAV（详见「构建（Windows x64）」）。Windows 版使用 Qt 6.8.3 MSVC 2022 64 位编译，`scripts/package_windows.ps1` 自动完成 `windeployqt` 部署和 zip 打包。

## 词库文件

`data/english_grade4_upper.json`：

- 顶层：`title` / `subtitle` / `source` / `total` / `units`
- `units[]`：`{ no, title, words: [{ index, zh, en }] }`
- 全册 `index` 从 1 到 140 连续编号，与默写纸题号对应
- 来源：`chinese-dictation-workbook/_build_english_dictation.py @ 9e3a249`（与仓库里已提交的英语默写纸同一份数据）
- 修改词表时改这个 JSON 即可，界面、测试和资源会一起生效；改完请同步更新 `tests/test_core.cpp` 里的数量与顺序断言。

## 目录结构

```text
EnglishDictation/
├── CMakeLists.txt
├── CMakePresets.json          # macos-debug / macos-release / clion-debug / windows-debug / windows-release
├── README.md
├── data/
│   └── english_grade4_upper.json   # 6 单元 140 词（与默写纸一致）
├── audio.qrc                  # 由预生成工具生成：内置语音 manifest + 277 段 WAV
├── resources/
│   ├── audio/                 # 预生成的离线语音 WAV 与 manifest.json
│   ├── style.qss
│   ├── Info.plist.in
│   ├── icon.png / AppIcon.icns / AppIcon.ico
│   └── windows_app.rc         # Windows EXE 图标与版本信息
├── resources.qrc
├── installer/
│   ├── Product.wxs.in         # WiX MSI 模板（WiX 3.14）
│   └── License.rtf            # 安装界面许可协议
├── scripts/
│   ├── package_macos.sh       # Universal 构建 + macdeployqt + 签名 + DMG
│   ├── package_windows.ps1    # MSVC 构建 + 测试 + windeployqt + VC 运行库 + zip
│   ├── package_msi.ps1        # 用 WiX 生成 per-user MSI 安装包
│   └── windows_env.ps1        # 加载 Visual Studio 2022 x64 + Windows SDK 环境
├── tools/
│   └── prefetch_audio.cpp     # 调 TTS Gateway 预生成语音、manifest.json、audio.qrc
├── src/
│   ├── main.cpp               # 入口、--self-test / --screenshot
│   ├── core/
│   │   ├── BundledAudio.*      # 读取内置语音 manifest 与资源查找
│   │   ├── DictationData.*     # WordBook / Unit / Word 加载、朗读文本清洗
│   │   ├── DictationSequence.* # 四步听写顺序与阶段名称
│   │   └── VoiceSelector.*     # /voices 解析、English/tingli 优先级、候选网关、NAS 注册表解析
│   ├── services/
│   │   ├── TtsClient.*         # 内置语音优先、/health 探测（含 NAS 注册页）、/voices、/tts、WAV 缓存
│   │   ├── AudioPlayer.*       # macOS afplay / Windows winmm PlaySoundW（含测试用 YED_AUDIO_FAKE）
│   │   └── DictationController.* # 自动/手动听写状态机、停顿计时、预取、暂停/继续/重播/停止
│   └── ui/
│       ├── MainWindow.*        # 单元卡片、听写面板、词表网格、离线/网关状态
│       └── SettingsDialog.*    # NAS 注册页、网关与音色设置
├── tests/
│   ├── test_core.cpp
│   ├── test_tts_client.cpp
│   ├── test_dictation_flow.cpp
│   ├── test_offline_audio.cpp
│   ├── test_audio_player.cpp
│   └── test_ui_smoke.cpp
└── docs/
    ├── screenshot.png          # macOS 界面截图
    └── screenshot-windows.png  # Windows 界面截图
```

## 版本

- v1.0.0：首版，macOS Universal（Intel + Apple Silicon）。
- v1.1.0：内置 140 词 / 277 段离线语音，无网关可完整听写；支持从 NAS 服务注册页自动发现 TTS Gateway；设置里可配置 NAS 注册页与可选网关地址，自定义音色/网关失败自动回退内置语音。macOS DMG：`dist/EnglishDictation-1.1.0-macOS-universal.dmg`；Windows x64 免安装 zip：`dist/EnglishDictation-1.1.0-windows-x64.zip`。
- v1.1.2：设置界面「重新生成全部语音」按钮改用与「测试连接并刷新音色」一致的 `secondaryBtn` 样式，鼠标悬停时呈淡蓝色变化；版本更新为 1.1.2（`dist\EnglishDictation-1.1.2-windows-x64.msi` / `.zip`）。
- v1.1.1：修复 Windows/macOS 内置 qrc 资源路径直接交给播放器导致的无声 bug（播放前释放为真实缓存文件）；设置新增「使用 TTS Gateway 重新生成语音」选项与一键重新生成全部 277 段语音（进度/停止/缓存/保存后生效）；新增 per-user MSI 安装包 `dist/EnglishDictation-1.1.2-windows-x64.msi` 与 ZIP `dist/EnglishDictation-1.1.2-windows-x64.zip`。
