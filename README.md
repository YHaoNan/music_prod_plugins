# Chord Tools

两个给 [Bitwig Studio](https://www.bitwig.com/) 用的 [CLAP](https://github.com/free-audio/clap) 插件，Windows x64。
界面全部用 GDI / 原生 Win32 控件手写，不依赖任何 UI 框架，单个 `.clap` 只有 170–320 KB。

| 插件 | 干什么 |
|---|---|
| **ChordMonitor** | 实时把正在弹的音符解析成和弦名，附带音阶、音级与 MIDI 视图 |
| **LyricsPad** | 记歌词的便签，中英混排，字号可调，自动进工程 state |

![ChordMonitor](docs/chord-monitor-main.png)

---

## ChordMonitor

- **四个识别引擎**，可在界面右上角切换，结果会即时对照
  - `Classic` —— 叠三度，最快的兜底，遇到张力音会丢信息
  - `Weighted` —— **默认**。按权重给候选和弦打分（根音 1.0 / 单张力 0.6 / 转位 0.5 /
    多张力 0.45 / 缺五度 0.4），既认张力音又输出通行记法
  - `Voicing` —— 看实际音高距离决定是 2 度还是 9 度、4 度还是 11 度
  - `music21` —— 移植自 [music21](https://github.com/cuthbertLab/music21) 的
    `chordSymbolFigureFromChord`，和弦类型表最全，表外和弦会输出很长的 `add/omit` 串
- **新手模式**：把当前调的主音（每个八度）高亮成琥珀色，一眼看出和弦落在调内哪一级
- 音名可切 **阿拉伯 / 罗马数字 / 绝对音名**
- 和弦卡片横向排布，关掉一块剩下的会自动放大居中
- 全部配置（引擎、显示选项、音域）点 Save 写入
  `%LOCALAPPDATA%\ChordMonitor\defaults.txt`；调式（Key/Scale）跟着工程 state 走

![新手模式](docs/chord-monitor-beginner.png)
![引擎与音阶](docs/chord-monitor-engines.png)

## LyricsPad

![LyricsPad](docs/lyrics-pad.png)

- 正文是**原生多行 EDIT 控件**，所以中文 IME、光标选区、复制粘贴、撤销全部免费
- 字号 9–48 px，状态栏 `[−] 18 [+]` 直接点，**按住 Shift 一步 4 px**
- 每敲一个字都会同步进内存，但**通知宿主变脏走 400 ms 防抖**：连续输入只 `mark_dirty`
  一次，停手后才落盘。状态栏右侧有挂起改动时会变成琥珀色并显示 `· pending`
- state 格式 `LYR2\n` + `font=<px>\n` + UTF-8 正文；旧版只有正文的 `LYR1` 仍然能读

---

## 编译

**前置**：Visual Studio 2022（含「使用 C++ 的桌面开发」工作负载）+ Windows 10/11 SDK。

```bat
git clone --recursive <this-repo>
cd plugins\chord-monitor && build.bat
cd ..\lyrics-pad && build.bat
```

`--recursive` 不能省，CLAP 头文件是以子模块引入的。忘了的话：

```bat
git submodule update --init --recursive
```

**构建脚本会自动找工具链**：如果你已经开着 VS 的 *x64 Native Tools Command Prompt*，
直接用现成环境；在普通 cmd 里跑，脚本会用 `vswhere` 定位最新 MSVC 与 Windows SDK，
不需要改任何路径。

产物默认尝试拷到 `D:\Audio\Plugins`（作者的插件目录）。想换地方：

```bat
build.bat D:\MyPlugins        :: 命令行参数
set CLAP_OUT=D:\MyPlugins     :: 或者环境变量
```

也可以用 CMake：

```bat
cd plugins\chord-monitor
cmake -B build-cmake -A x64 && cmake --build build-cmake --config Release
```

### 测试宿主

每个插件都带一个独立的测试宿主（`src/test_host.cpp` / `src/test_pad.cpp`），
它直接 `LoadLibrary` 插件、拉起 GUI、模拟输入、跑 state 往返：

```bat
cd plugins\lyrics-pad && test.bat
cd plugins\chord-monitor && test.bat
```

`theory_probe.cpp` 是四引擎对照探针，35 组用例同一批音符各跑一遍，不参与插件构建：

```bat
cl /nologo /O2 /std:c++17 /EHsc /utf-8 /I ..\..\third_party\clap\include src\theory_probe.cpp /Fe:build\probe.exe
```

## 装到 Bitwig 里

1. Bitwig → *Settings* → *Locations* → *Plugins*，把放 `.clap` 的目录加进去，点 *Scan*
2. 设备面板里搜 `Chord Monitor` / `Lyrics Pad` 拖进来，两者都是 audio-effect，音频直通
3. 扫描后仍然看不到新版本？**删掉旧设备重新拖一个**，或者在插件浏览器里右键刷新

## 已知的坑

- **`.bat` 必须保持 CRLF 换行，且只写 ASCII。** cmd.exe 按控制台代码页逐行解析批处理，
  LF 换行会让 `^` 续行符和 `rem` 注释解析失败；UTF-8 中文注释里的全角标点会被多字节
  截断，后半行直接被当成命令执行（实测报 `'P_OUT' 不是内部或外部命令`）。所以脚本里的
  说明一律是英文，中文文档在 README 里。
- **Bitwig 正在运行时拷贝 `.clap` 会失败**（`Device or resource busy`），先退出 Bitwig。
- **判断 Bitwig 到底加载了哪份二进制**：看 `~/Documents/Bitwig Studio/engine.log`，
  每个 CLAP 实例的加载路径都逐行记着，比在界面上猜快得多。
- 同一路径下别留旧副本（例如 `%LOCALAPPDATA%\Programs\Common\CLAP`），否则浏览器里会
  出现两个同名插件，很容易插到旧的那个。
- GUI 只实现了 `CLAP_WINDOW_API_WIN32`，不支持浮动窗口；缩放交给宿主的位图缩放。

## 目录

```
third_party/clap/            CLAP SDK（git submodule）
docs/                        README 用的截图
plugins/
  msvc-env.bat               公用的 MSVC / SDK 探测
  chord-monitor/
    src/main.cpp             自绘界面 + CLAP 外壳
    src/theory.cpp|.h        四个识别引擎
    src/test_host.cpp        测试宿主
    src/theory_probe.cpp     四引擎对照探针
    build.bat / test.bat / CMakeLists.txt
  lyrics-pad/
    src/main.cpp             原生 EDIT + 状态条 + state
    src/pad_layout.h         状态条布局（插件与测试共用一份）
    src/test_pad.cpp         测试宿主
    build.bat / test.bat / CMakeLists.txt
```

## 许可

[MIT](LICENSE)。拿去改、改名、闭源商用、卖钱都可以，保留版权与许可声明就行。

第三方来源与义务见 [THIRD_PARTY.md](THIRD_PARTY.md)：CLAP 是 MIT；music21 的和弦类型表
以 BSD-3 移植，保留了原文；`Weighted` / `Voicing` 两个引擎只参考了 tonal 与 Chordkit 的
设计思路、代码全部自己写，因此也没有沿用它们的名字。
