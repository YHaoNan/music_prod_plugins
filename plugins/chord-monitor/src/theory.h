#pragma once

#include <string>
#include <vector>

// 音乐理论内核：从验证过的 JS 版本逐行移植，行为保持一致。
// 纯函数、无状态，方便单独测试。
namespace th
{

struct Root
{
    int pc;
    const wchar_t* letter;
    const wchar_t* label;
};

extern const Root ROOTS[12];
extern const wchar_t* const LETTERS[7];
extern const int LETTER_PC[7];

struct Chrom
{
    const wchar_t* a; // 阿拉伯级数
    const wchar_t* r; // 罗马级数
};

extern const Chrom CHROM[12];

struct Scale
{
    const wchar_t* label;
    int iv[8];
    int count;
};

extern const Scale SCALES[12];
const int SCALE_COUNT = 12;

struct Quality
{
    const wchar_t* suf;
    int iv[8];
    int count;
    bool low; // 小三和弦类，罗马数字用小写
    const wchar_t* sym;
};

extern const Quality QUALITIES[25];
const int QUALITY_COUNT = 25;

struct Detection
{
    bool valid = false;
    int rootPc = 0;
    int bassPc = 0;
    int quality = -1;
    int score = 0;
    bool single = false;
};

Detection detect(const std::vector<int>& notes);

struct Naming
{
    bool valid = false;
    std::wstring degreeNum; // 1
    std::wstring romanNum;  // I
    std::wstring sym;       // °
    std::wstring suf;       // Maj7
    std::wstring romanSuf;  // Maj7
    std::wstring rootName;  // Eb
    std::wstring bassName;  // G
    bool isSlash = false;
    std::wstring absolute; // EbMaj7/G
    std::wstring roman;    // IMaj7
    std::wstring arabic;   // 1Maj7
};

Naming naming(const Detection& d, int keyRootPc);

std::wstring spellPc(int pc, int keyRootPc);
std::wstring keyName(int pc, int keyRootPc);

// ---------------------------------------------------------------- 命名引擎
// 三套策略并存，可在 UI 里切换：
//   Classic  —— 最早的「25 个静态品质模板 + 扣分」实现，留作对照
//   Weighted —— 根音轮转 × 骨架模板 × 张力层 × 权重排序（思路源自 tonal 的
//               Chord.detect，MIT；实现为本项目自行编写）
//   Voicing  —— 在 Weighted 之上按实际音高距离判定 2 度 / 9 度、4 度 / 11 度
//               （思路参考音区感知和弦分析，实现自行编写，未使用其代码）
//   music21  —— 直接移植 music21 (BSD-3) 的 harmony.chordSymbolFigureFromChord：
//               表驱动逐条匹配 + 允许的省略 + add/omit 修正，见 THIRD_PARTY.md
enum EngineMode
{
    ENGINE_CLASSIC = 0,
    ENGINE_WEIGHTED = 1,
    ENGINE_VOICING = 2,
    ENGINE_M21 = 3,
};

const int ENGINE_COUNT = 4;
extern const wchar_t* const ENGINE_NAMES[ENGINE_COUNT];

/** 任意引擎的统一入口：直接产出可直接展示的命名 */
Naming analyzeNotes(const std::vector<int>& notes, int engine, int keyRootPc);

} // namespace th
