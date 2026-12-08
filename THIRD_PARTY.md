# Third-party notices

本项目（ChordMonitor、LyricsPad）以 MIT 许可发布，见 `LICENSE`。下面列出所有第三方
代码与思路的来源，以及各自对本项目施加的义务。

每一节都标注了**用了什么**（代码移植 / 只参考思路）。

---

## CLAP —— 插件 ABI 与头文件

- 项目：https://github.com/free-audio/clap
- 许可：MIT
- 使用方式：**头文件依赖**。通过 `third_party/clap` 子模块引入，只使用
  `clap/clap.h` 及其扩展头，不修改上游代码。
- 说明：头文件里的 MIT 许可要求保留版权声明。以子模块方式引入时上游 `LICENSE`
  随代码一起分发；若打包源码压缩包请一并带上。

```
MIT License

Copyright (c) 2021 Alexandre BIQUE

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## music21

- 项目：https://github.com/cuthbertLab/music21
- 许可：BSD-3-Clause
- 使用方式：**代码移植**。`plugins/chord-monitor/src/theory.cpp` 里 `M21` 引擎
  （`TIPOS` 表、`m21Table` / `m21Compare` / `m21Root` / `academicCore`）移植自
  `music21/harmony.py` 的 `chordSymbolFigureFromChord`（含 `CHORD_TYPES` 表）与
  `music21/chord/__init__.py` 的 `Chord._findRoot`，匹配顺序、允许的省略规则、
  add/omit 修正逻辑均与上游一致。
- 与上游的差异：拼写走本项目的 `spellPc()`（不产出 Cb/Fb）；减和弦用 `°` 而不是
  上游的小写 `o`；识别不出时回退到 Weighted 引擎而不是返回
  `Chord Symbol Cannot Be Identified`；输入是 MIDI 音高集合而不是 `Chord` 对象，
  因此“按字母拼写判断三度”改成了等价的半音判定。
- BSD-3 与本项目的 MIT 兼容（保留声明即可），不会把本项目“传染”成 BSD。
- 上游许可原文：

```
Copyright (c) 2006-2026 Michael Scott Asato Cuthbert

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

---

## tonal

- 项目：https://github.com/tonaljs/tonal（MIT）
- 使用方式：**只参考思路，没有移植代码**。`Weighted` / `Voicing` 两个引擎的权重
  分级（根音 1.0 / 单张力 0.6 / 转位 0.5 / 多张力 0.45 / 缺五度 0.4）借鉴了它的
  `Chord.detect`，实现为本项目自行编写。
- 因此本文件不附 MIT 声明，引擎也不叫 `tonal`（叫了就是冒名）。

## Chordkit

- 项目：GPL-3.0
- 使用方式：**只读过 README 与 ARCHITECTURE 文档里的设计思路**（音区感知：2 度
  还是 9 度、4 度还是 11 度由实际音高距离决定），`Voicing` 引擎是按这条思路自行
  实现的，没有复制任何代码、数据结构或命名。
- 有意避免：不引用其代码、不使用其名称，否则一旦被比对出结构相似，会被主张为
  衍生作品，届时整个插件必须按 GPL-3.0 开源并提供完整源码。

---

## 字体

界面文字使用系统字体 `Microsoft YaHei UI`（微软雅黑），由 Windows 提供，不随本项目
分发字体文件。LyricsPad 依赖 `DEFAULT_CHARSET` 的字体链接来显示中文，未内置任何
字体资源。
