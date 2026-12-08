#include "theory.h"

#include <algorithm>
#include <climits>
#include <cwctype>
#include <utility>

namespace th
{

const wchar_t* const LETTERS[7] = {L"C", L"D", L"E", L"F", L"G", L"A", L"B"};
const int LETTER_PC[7] = {0, 2, 4, 5, 7, 9, 11};

const Root ROOTS[12] = {
    {0, L"C", L"C"},  {1, L"D", L"Db"}, {2, L"D", L"D"},  {3, L"E", L"Eb"},
    {4, L"E", L"E"},  {5, L"F", L"F"},  {6, L"F", L"F#"}, {7, L"G", L"G"},
    {8, L"A", L"Ab"}, {9, L"A", L"A"},  {10, L"B", L"Bb"}, {11, L"B", L"B"},
};

const Chrom CHROM[12] = {
    {L"1", L"I"},    {L"b2", L"bII"},  {L"2", L"II"},   {L"b3", L"bIII"},
    {L"3", L"III"},  {L"4", L"IV"},    {L"b5", L"bV"},  {L"5", L"V"},
    {L"b6", L"bVI"}, {L"6", L"VI"},    {L"b7", L"bVII"}, {L"7", L"VII"},
};

const Scale SCALES[12] = {
    {L"Major", {0, 2, 4, 5, 7, 9, 11}, 7},
    {L"Natural Minor", {0, 2, 3, 5, 7, 8, 10}, 7},
    {L"Harmonic Minor", {0, 2, 3, 5, 7, 8, 11}, 7},
    {L"Melodic Minor", {0, 2, 3, 5, 7, 9, 11}, 7},
    {L"Dorian", {0, 2, 3, 5, 7, 9, 10}, 7},
    {L"Phrygian", {0, 1, 3, 5, 7, 8, 10}, 7},
    {L"Lydian", {0, 2, 4, 6, 7, 9, 11}, 7},
    {L"Mixolydian", {0, 2, 4, 5, 7, 9, 10}, 7},
    {L"Locrian", {0, 1, 3, 5, 6, 8, 10}, 7},
    {L"Major Pentatonic", {0, 2, 4, 7, 9}, 5},
    {L"Minor Pentatonic", {0, 3, 5, 7, 10}, 5},
    {L"Blues", {0, 3, 5, 6, 7, 10}, 6},
};

const Quality QUALITIES[25] = {
    {L"", {0, 4, 7}, 3, false, L""},
    {L"m", {0, 3, 7}, 3, true, L""},
    {L"dim", {0, 3, 6}, 3, true, L"\u00B0"},
    {L"aug", {0, 4, 8}, 3, false, L"+"},
    {L"sus2", {0, 2, 7}, 3, false, L""},
    {L"sus4", {0, 5, 7}, 3, false, L""},
    {L"5", {0, 7}, 2, false, L""},
    {L"6", {0, 4, 7, 9}, 4, false, L""},
    {L"m6", {0, 3, 7, 9}, 4, true, L""},
    {L"7", {0, 4, 7, 10}, 4, false, L""},
    {L"Maj7", {0, 4, 7, 11}, 4, false, L""},
    {L"m7", {0, 3, 7, 10}, 4, true, L""},
    {L"m7b5", {0, 3, 6, 10}, 4, true, L"\u00F8"},
    {L"dim7", {0, 3, 6, 9}, 4, true, L"\u00B0"},
    {L"mMaj7", {0, 3, 7, 11}, 4, true, L""},
    {L"aug7", {0, 4, 8, 10}, 4, false, L"+"},
    {L"7sus4", {0, 5, 7, 10}, 4, false, L""},
    {L"add9", {0, 2, 4, 7}, 4, false, L""},
    {L"madd9", {0, 2, 3, 7}, 4, true, L""},
    {L"9", {0, 2, 4, 7, 10}, 5, false, L""},
    {L"Maj9", {0, 2, 4, 7, 11}, 5, false, L""},
    {L"m9", {0, 2, 3, 7, 10}, 5, true, L""},
    {L"6/9", {0, 2, 4, 7, 9}, 5, false, L""},
    {L"11", {0, 2, 4, 5, 7, 10}, 6, false, L""},
    {L"13", {0, 2, 4, 7, 9, 10}, 6, false, L""},
};

namespace
{

const wchar_t* SHARP_NAMES[12] = {L"C", L"C#", L"D", L"D#", L"E", L"F",
                                  L"F#", L"G", L"G#", L"A", L"A#", L"B"};
const wchar_t* FLAT_NAMES[12] = {L"C", L"Db", L"D", L"Eb", L"E", L"F",
                                 L"Gb", L"G", L"Ab", L"A", L"Bb", L"B"};
const int SHARP_KEY_PCS[7] = {1, 2, 4, 6, 7, 9, 11};
const int MAJOR_IV[7] = {0, 2, 4, 5, 7, 9, 11};

int wrap12(int v) { return ((v % 12) + 12) % 12; }

int letterIndex(wchar_t c)
{
    for (int i = 0; i < 7; ++i)
        if (LETTERS[i][0] == c)
            return i;
    return 0;
}

const wchar_t* romanSufFor(const std::wstring& suf)
{
    if (suf.empty() || suf == L"m" || suf == L"dim" || suf == L"aug")
        return L"";
    if (suf == L"sus2") return L"sus2";
    if (suf == L"sus4") return L"sus4";
    if (suf == L"5") return L"5";
    if (suf == L"6" || suf == L"m6") return L"6";
    if (suf == L"7" || suf == L"m7" || suf == L"m7b5" || suf == L"dim7" || suf == L"aug7")
        return L"7";
    if (suf == L"Maj7" || suf == L"mMaj7") return L"Maj7";
    if (suf == L"7sus4") return L"7sus4";
    if (suf == L"add9" || suf == L"madd9") return L"add9";
    if (suf == L"9" || suf == L"m9") return L"9";
    if (suf == L"Maj9") return L"Maj9";
    if (suf == L"6/9") return L"6/9";
    if (suf == L"11") return L"11";
    if (suf == L"13") return L"13";
    return suf.c_str()[0] ? suf.c_str() : L"";
}

} // namespace

std::wstring spellPc(int pc, int keyRootPc)
{
    pc = wrap12(pc);
    keyRootPc = wrap12(keyRootPc);

    // 只用「自然音 + 至多一个升降号」，避免推导出 Cb / Fb / B# / E# 这类
    // 理论上成立但没人这么写的音名（早期的 Cb m7b5、C/Fb 就是这么来的）。
    static const wchar_t* const NAT[12] = {L"C",  nullptr, L"D",  nullptr, L"E", L"F",
                                           nullptr, L"G", nullptr, L"A", nullptr, L"B"};
    static const wchar_t* const FLAT[12] = {L"C", L"Db", L"D",  L"Eb", L"E",  L"F",
                                            L"Gb", L"G", L"Ab", L"A",  L"Bb", L"B"};
    static const wchar_t* const SHARP[12] = {L"C", L"C#", L"D",  L"D#", L"E",  L"F",
                                             L"F#", L"G", L"G#", L"A",  L"A#", L"B"};

    if (NAT[pc])
        return NAT[pc];

    const std::wstring rootLabel = ROOTS[keyRootPc].label;
    const bool flatKey = rootLabel.find(L'b') != std::wstring::npos ||
                         (rootLabel.find(L'#') == std::wstring::npos && keyRootPc == 5);
    return flatKey ? FLAT[pc] : SHARP[pc];
}

std::wstring keyName(int pc, int keyRootPc)
{
    pc = wrap12(pc);
    keyRootPc = wrap12(keyRootPc);

    const int d = wrap12(pc - keyRootPc);
    for (int i = 0; i < 7; ++i)
        if (MAJOR_IV[i] == d)
            return spellPc(pc, keyRootPc);

    bool sharpKey = false;
    for (int i = 0; i < 7; ++i)
        if (SHARP_KEY_PCS[i] == keyRootPc)
            sharpKey = true;

    return sharpKey ? SHARP_NAMES[pc] : FLAT_NAMES[pc];
}

Detection detect(const std::vector<int>& notes)
{
    Detection best;
    if (notes.empty())
        return best;

    int pcs[12]{};
    int pcCount = 0;
    for (int n : notes)
    {
        const int pc = wrap12(n);
        bool found = false;
        for (int i = 0; i < pcCount; ++i)
            if (pcs[i] == pc)
                found = true;
        if (!found)
            pcs[pcCount++] = pc;
    }

    int lowest = notes[0];
    for (int n : notes)
        if (n < lowest)
            lowest = n;
    const int bassPc = wrap12(lowest);

    if (pcCount == 1)
    {
        best.valid = true;
        best.rootPc = pcs[0];
        best.bassPc = bassPc;
        best.quality = -1;
        best.single = true;
        return best;
    }

    int bestScore = INT_MIN;
    for (int ri = 0; ri < pcCount; ++ri)
    {
        const int r = pcs[ri];
        for (int qi = 0; qi < QUALITY_COUNT; ++qi)
        {
            const Quality& q = QUALITIES[qi];
            bool set[12]{};
            for (int i = 0; i < q.count; ++i)
                set[(r + q.iv[i]) % 12] = true;

            int matched = 0;
            int extra = 0;
            for (int i = 0; i < pcCount; ++i)
            {
                if (set[pcs[i]])
                    ++matched;
                else
                    ++extra;
            }
            const int missing = q.count - matched;
            if (matched < 2 || missing > 1)
                continue;

            int score = matched * 12 - missing * 8 - extra * 14;
            if (r == bassPc)
                score += 6;
            if (q.count >= 4)
                score += 1;
            if (missing == 0 && extra == 0)
                score += 10;

            if (!best.valid || score > bestScore)
            {
                best.valid = true;
                best.rootPc = r;
                best.bassPc = bassPc;
                best.quality = qi;
                best.score = score;
                best.single = false;
                bestScore = score;
            }
        }
    }
    return best;
}

Naming naming(const Detection& d, int keyRootPc)
{
    Naming n;
    if (!d.valid)
        return n;

    n.valid = true;
    n.rootName = spellPc(d.rootPc, keyRootPc);
    n.bassName = spellPc(d.bassPc, keyRootPc);

    const Chrom& deg = CHROM[wrap12(d.rootPc - keyRootPc)];
    n.degreeNum = deg.a;

    bool low = false;
    std::wstring suf;
    std::wstring sym;
    if (d.quality >= 0)
    {
        const Quality& q = QUALITIES[d.quality];
        suf = q.suf;
        sym = q.sym;
        low = q.low;
    }

    std::wstring romanNum = deg.r;
    if (low)
        for (auto& c : romanNum)
            c = (wchar_t) std::towlower(c);

    n.romanNum = romanNum;
    n.sym = sym;
    n.suf = suf;
    n.romanSuf = romanSufFor(suf);
    n.isSlash = (d.bassPc != d.rootPc) && !d.single;
    n.absolute = n.rootName + suf + (n.isSlash ? (L"/" + n.bassName) : L"");
    n.roman = romanNum + sym + n.romanSuf;
    n.arabic = deg.a + suf;
    return n;
}

// ============================================================ 命名引擎
//
// 三套策略：
//   Classic  —— 25 个静态品质模板 + 扣分，最早实现，保留作为对照
//   Weighted —— 根音轮转 × 骨架模板 × 张力层 + 权重排序
//               思路来自 tonal 的 Chord.detect（MIT），实现为本项目自行编写
//   Voicing  —— 在 Weighted 之上用实际音高距离区分 2 度 / 9 度、4 度 / 11 度
//               思路参考音区感知的和弦分析，实现自行编写，未使用其代码
//
// 之所以不直接搬第三方代码：插件准备开源，混入 GPL 代码会传染许可；这里
// 只借「权重分级 + 骨架/张力分层 + 音区感知」这三条被验证过的设计。

const wchar_t* const ENGINE_NAMES[ENGINE_COUNT] = {L"Classic", L"Weighted", L"Voicing",
                                                  L"music21"};

namespace
{

struct Skeleton
{
    const wchar_t* name;
    int iv[6];
    int n;
    bool minor;
    const wchar_t* sym;
    bool seventh;
};

// 骨架只到七度/六度：根、三音(或 sus)、五度、七度。九度以上全交给张力层，
// 这样模板表不会爆炸，还天然支持「同一个音集多种解释」。
const Skeleton SKELETONS[] = {
    {L"",        {0, 4, 7},     3, false, L"",       false},
    {L"m",       {0, 3, 7},     3, true,  L"",       false},
    {L"",        {0, 3, 6},     3, true,  L"\u00B0", false},
    {L"",        {0, 4, 8},     3, false, L"+",      false},
    {L"5",       {0, 7},        2, false, L"",       false},
    {L"sus2",    {0, 2, 7},     3, false, L"",       false},
    {L"sus4",    {0, 5, 7},     3, false, L"",       false},
    {L"6",       {0, 4, 7, 9},  4, false, L"",       false},
    {L"m6",      {0, 3, 7, 9},  4, true,  L"",       false},
    {L"7",       {0, 4, 7, 10}, 4, false, L"",       true},
    {L"Maj7",    {0, 4, 7, 11}, 4, false, L"",       true},
    {L"m7",      {0, 3, 7, 10}, 4, true,  L"",       true},
    {L"7",       {0, 3, 6, 10}, 4, true,  L"\u00F8", true},
    {L"7",       {0, 3, 6, 9},  4, true,  L"\u00B0", true},
    {L"mMaj7",   {0, 3, 7, 11}, 4, true,  L"",       true},
    {L"7sus4",   {0, 5, 7, 10}, 4, false, L"",       true},
    {L"7b5",     {0, 4, 6, 10}, 4, false, L"",       true},
    {L"7",       {0, 4, 8, 10}, 4, false, L"+",      true},
    {L"Maj7",    {0, 4, 8, 11}, 4, false, L"+",      true},
};
const int SKELETON_COUNT = (int) (sizeof(SKELETONS) / sizeof(SKELETONS[0]));

struct TensionDef
{
    int pc;
};

const TensionDef TENSIONS[] = {{1}, {2}, {3}, {5}, {6}, {8}, {9}};
const int TENSION_COUNT = (int) (sizeof(TENSIONS) / sizeof(TENSIONS[0]));

const TensionDef* tensionFor(int d)
{
    for (int i = 0; i < TENSION_COUNT; ++i)
        if (TENSIONS[i].pc == d)
            return &TENSIONS[i];
    return nullptr;
}

struct Hit
{
    const TensionDef* t;
    int dist;
};

struct Cand
{
    bool ok = false;
    int rootPc = 0;
    double weight = -1e9;
    std::wstring suffix;
    std::wstring sym;
    bool minor = false;
    bool slash = false;
};

/** 骨架名 + 符号，按 top（9/11/13）合并成最终核心名 */
std::wstring skeletonName(const Skeleton& s, int top)
{
    const std::wstring name = s.name;
    const std::wstring sym = s.sym;
    if (top <= 0)
    {
        // +7 不如 7#5 好读
        if (name == L"7" && sym == L"+") return L"7#5";
        if (name == L"Maj7" && sym == L"+") return L"Maj7#5";
        return sym + name;
    }

    const std::wstring t = std::to_wstring(top);
    if ((name == L"6" || name == L"m6") && top == 9) return name + L"/9"; // 6/9
    if (name == L"7" && sym == L"+") return t + L"#5";
    if (name == L"7")
    {
        if (sym.empty()) return t;
        if (sym == L"+") return t + L"#5";
        if (sym == L"\u00F8") return L"m" + t + L"b5";
        if (sym == L"\u00B0") return L"dim" + t;
        return t;
    }
    if (name == L"m7") return L"m" + t;
    if (name == L"Maj7")
    {
        if (sym == L"+") return L"Maj" + t + L"#5";
        return L"Maj" + t;
    }
    if (name == L"mMaj7") return L"mMaj" + t;
    if (name == L"7sus4") return t + L"sus4";
    if (name == L"7b5") return t + L"b5";
    return sym + name + L"add" + t;
}

std::wstring buildSuffix(const Skeleton& s, const Hit* hits, int nh, bool voicing)
{
    bool b9 = false, n9 = false, s9 = false, n11 = false, s11 = false, b13 = false, n13 = false;
    std::wstring early;

    for (int i = 0; i < nh; ++i)
    {
        const int pc = hits[i].t->pc;
        // 音区感知：同一个音高类，离根音不到一个八度就是 2 度 / 4 度，不是 9 度 / 11 度
        if (voicing && hits[i].dist > 0 && hits[i].dist <= 12)
        {
            if (pc == 2) { early += L"add2"; continue; }
            if (pc == 5) { early += L"add4"; continue; }
        }
        switch (pc)
        {
        case 1: b9 = true; break;
        case 2: n9 = true; break;
        case 3: s9 = true; break;
        case 5: n11 = true; break;
        case 6: s11 = true; break;
        case 8: b13 = true; break;
        case 9: n13 = true; break;
        default: break;
        }
    }

    const int top = n13 ? 13 : (n11 ? 11 : (n9 ? 9 : 0));
    const std::wstring core = skeletonName(s, top);

    std::wstring tail;
    if (b9) tail += L"b9";
    if (s9) tail += L"#9";
    if (s11) tail += L"#11";
    if (b13) tail += L"b13";

    return core + tail + early;
}

void evalRoot(int rootPc, const std::vector<int>& pcs, const std::vector<int>& notes, int bassPc,
              bool voicing, Cand& best)
{
    bool present[12] = {};
    for (int pc : pcs)
        present[wrap12(pc - rootPc)] = true;

    // 找根音的最低实例，音区感知要靠它算距离
    int rootPitch = 1000;
    int lowest = notes.empty() ? 0 : notes[0];
    for (int hp : notes)
    {
        if (hp < lowest) lowest = hp;
        if (wrap12(hp) == rootPc && hp < rootPitch) rootPitch = hp;
    }
    if (rootPitch == 1000) rootPitch = lowest;

    for (int si = 0; si < SKELETON_COUNT; ++si)
    {
        const Skeleton& s = SKELETONS[si];

        bool has[12] = {};
        for (int i = 0; i < s.n; ++i)
            has[s.iv[i]] = true;

        int matched = 0, missing = 0;
        for (int i = 0; i < s.n; ++i)
        {
            if (present[s.iv[i]]) ++matched;
            else ++missing;
        }
        if (matched < 2 || missing > 1)
            continue;

        Hit hits[8];
        int nh = 0;
        bool bad = false;
        for (int d = 0; d < 12 && !bad; ++d)
        {
            if (!present[d] || has[d])
                continue;
            const TensionDef* t = tensionFor(d);
            if (!t) { bad = true; break; }
            if (nh >= 8) { bad = true; break; }

            int dist = 0;
            if (voicing)
            {
                int pitch = 1000;
                for (int hp : notes)
                    if (wrap12(hp) == wrap12(rootPc + d) && hp < pitch) pitch = hp;
                if (pitch != 1000) dist = pitch - rootPitch;
            }
            hits[nh].t = t;
            hits[nh].dist = dist;
            ++nh;
        }
        if (bad)
            continue;

        double w = 1.0;
        w -= 0.13 * (double) nh;      // 每多一个张力降一档
        w -= 0.50 * (double) missing; // 缺音比加张力可疑得多
        w += 0.015 * (double) matched;
        if (s.n == 2) w -= 0.20;      // 纯五度只有两个音，解释力弱，别抢七和弦
        if (rootPc != bassPc) w *= 0.72; // 转位：根音不在低音，压一档但别压死

        if (w <= best.weight + 1e-9)
            continue;

        Cand c;
        c.ok = true;
        c.rootPc = rootPc;
        c.weight = w;
        c.sym = s.sym;
        c.minor = s.minor;
        c.slash = (rootPc != bassPc);
        c.suffix = buildSuffix(s, hits, nh, voicing);
        best = c;
    }
}

} // namespace

/** 骨架 + 张力引擎的共用主体；voicing=true 时按实际音高距离改写 2/4/9/11 度的名称 */
static Naming weightedCore(const std::vector<int>& notes, int keyRootPc, bool voicing)
{
    Naming n;
    if (notes.empty())
        return n;

    std::vector<int> pcs;
    int lowest = notes[0];
    for (int x : notes)
    {
        if (x < lowest) lowest = x;
        const int pc = wrap12(x);
        bool dup = false;
        for (int p : pcs)
            if (p == pc) dup = true;
        if (!dup) pcs.push_back(pc);
    }
    const int bassPc = wrap12(lowest);

    n.valid = true;
    if (pcs.size() == 1)
    {
        n.rootName = spellPc(pcs[0], keyRootPc);
        n.bassName = n.rootName;
        const Chrom& deg = CHROM[wrap12(pcs[0] - keyRootPc)];
        n.degreeNum = deg.a;
        n.romanNum = deg.r;
        n.absolute = n.rootName;
        n.arabic = n.degreeNum;
        n.roman = n.romanNum;
        return n;
    }

    Cand best;
    for (int pc : pcs)
        evalRoot(pc, pcs, notes, bassPc, voicing, best);

    if (!best.ok)
    {
        // 没有任何解释成立：退化成「根音 + 括号音程」的簇名
        n.rootName = spellPc(bassPc, keyRootPc);
        n.bassName = n.rootName;
        const Chrom& deg = CHROM[wrap12(bassPc - keyRootPc)];
        n.degreeNum = deg.a;
        n.romanNum = deg.r;
        n.absolute = n.rootName;
        n.arabic = n.degreeNum;
        n.roman = n.romanNum;
        return n;
    }

    n.rootName = spellPc(best.rootPc, keyRootPc);
    n.bassName = spellPc(bassPc, keyRootPc);

    const Chrom& deg = CHROM[wrap12(best.rootPc - keyRootPc)];
    n.degreeNum = deg.a;

    std::wstring romanNum = deg.r;
    if (best.minor)
        for (auto& ch : romanNum)
            ch = (wchar_t) std::towlower(ch);
    n.romanNum = romanNum;

    // best.suffix 里已经含有 ° / ø / + 这类符号，别再叠一次
    n.sym = L"";
    n.suf = best.suffix;
    n.romanSuf = best.suffix;
    n.isSlash = best.slash;
    n.absolute = n.rootName + best.suffix +
                 (best.slash ? (L"/" + n.bassName) : std::wstring());
    n.roman = romanNum + best.suffix;
    n.arabic = deg.a + best.suffix;
    return n;
}

// ============================================================== music21 引擎
// 移植自 music21 (BSD-3-Clause) 的 harmony.chordSymbolFigureFromChord。版权声明
// 见 THIRD_PARTY.md。流程与上游一致：
//   1. 用「叠三度」找根音（_findRoot）；7 个音（13 和弦）直接取低音
//   2. 把 3/5/7/9/11/13 度上的实际半音取出来，按 CHORD_TYPES 的顺序逐个比对；
//      9 和弦容缺五度、11 和弦容缺三度和五度、13 和弦容缺五度/九度/十一度
//   3. 一个都没命中时，退化成「命中级数最多」的那个类型
//   4. 用「根音 + 类型」重建音集：多出来的音补 add，缺的音补 omit，转位加 /bass
// 差异只有三处：拼写走本项目的 spellPc（不产出 Cb/Fb）、减和弦用 ° 而不是上游的
// 小写 o（和另外两个引擎的视觉一致）、识别不出时回退到 Weighted 而不是返回
// "Chord Symbol Cannot Be Identified"（读数不至于空着）。

namespace
{

struct TipoM21
{
    const wchar_t* kind;
    const wchar_t* fb; // 上游的 fb 记法：级数 + 升降号
    const wchar_t* abbr;
    bool minor; // 罗马数字用小写
};

// 顺序即优先级：上游是「后命中覆盖先命中」，所以越靠后越优先
const TipoM21 TIPOS[] = {
    {L"major", L"1,3,5", L"", false},
    {L"minor", L"1,-3,5", L"m", true},
    {L"augmented", L"1,3,#5", L"+", false},
    {L"diminished", L"1,-3,-5", L"\u00B0", true},
    {L"dominant-seventh", L"1,3,5,-7", L"7", false},
    {L"major-seventh", L"1,3,5,7", L"maj7", false},
    {L"minor-major-seventh", L"1,-3,5,7", L"mM7", true},
    {L"minor-seventh", L"1,-3,5,-7", L"m7", true},
    {L"augmented-major-seventh", L"1,3,#5,7", L"+M7", false},
    {L"augmented-seventh", L"1,3,#5,-7", L"7+", false},
    {L"half-diminished-seventh", L"1,-3,-5,-7", L"\u00F87", true},
    {L"diminished-seventh", L"1,-3,-5,--7", L"\u00B07", true},
    {L"seventh-flat-five", L"1,3,-5,-7", L"7b5", false},
    {L"major-sixth", L"1,3,5,6", L"6", false},
    {L"minor-sixth", L"1,-3,5,6", L"m6", true},
    {L"major-ninth", L"1,3,5,7,9", L"M9", false},
    {L"dominant-ninth", L"1,3,5,-7,9", L"9", false},
    {L"minor-major-ninth", L"1,-3,5,7,9", L"mM9", true},
    {L"minor-ninth", L"1,-3,5,-7,9", L"m9", true},
    {L"augmented-major-ninth", L"1,3,#5,7,9", L"+M9", false},
    {L"augmented-dominant-ninth", L"1,3,#5,-7,9", L"9#5", false},
    {L"half-diminished-ninth", L"1,-3,-5,-7,9", L"\u00F89", true},
    {L"half-diminished-minor-ninth", L"1,-3,-5,-7,-9", L"\u00F8b9", true},
    {L"diminished-ninth", L"1,-3,-5,--7,9", L"\u00B09", true},
    {L"diminished-minor-ninth", L"1,-3,-5,--7,-9", L"\u00B0b9", true},
    {L"dominant-11th", L"1,3,5,-7,9,11", L"11", false},
    {L"major-11th", L"1,3,5,7,9,11", L"M11", false},
    {L"minor-major-11th", L"1,-3,5,7,9,11", L"mM11", true},
    {L"minor-11th", L"1,-3,5,-7,9,11", L"m11", true},
    {L"augmented-major-11th", L"1,3,#5,7,9,11", L"+M11", false},
    {L"augmented-11th", L"1,3,#5,-7,9,11", L"+11", false},
    {L"half-diminished-11th", L"1,-3,-5,-7,9,11", L"\u00F811", true},
    {L"diminished-11th", L"1,-3,-5,--7,9,11", L"\u00B011", true},
    {L"major-13th", L"1,3,5,7,9,11,13", L"M13", false},
    {L"dominant-13th", L"1,3,5,-7,9,11,13", L"13", false},
    {L"minor-major-13th", L"1,-3,5,7,9,11,13", L"mM13", true},
    {L"minor-13th", L"1,-3,5,-7,9,11,13", L"m13", true},
    {L"augmented-major-13th", L"1,3,#5,7,9,11,13", L"+M13", false},
    {L"augmented-dominant-13th", L"1,3,#5,-7,9,11,13", L"+13", false},
    {L"half-diminished-13th", L"1,-3,-5,-7,9,11,13", L"\u00F813", true},
    {L"suspended-second", L"1,2,5", L"sus2", false},
    {L"suspended-fourth", L"1,4,5", L"sus", false},
    {L"suspended-fourth-seventh", L"1,4,5,-7", L"7sus", false},
    {L"Neapolitan", L"1,-2,3,-5", L"N6", false},
    {L"Italian", L"1,#4,-6", L"It+6", false},
    {L"French", L"1,2,#4,-6", L"Fr+6", false},
    {L"German", L"1,-3,#4,-6", L"Gr+6", false},
    {L"pedal", L"1", L"pedal", false},
    {L"power", L"1,5", L"power", false},
    {L"Tristan", L"1,#4,#6,#9", L"tristan", false},
};
const int TIPO_COUNT = (int) (sizeof(TIPOS) / sizeof(TIPOS[0]));

struct ParsedM21
{
    int deg[6];     // 半音距离（相对根音），按表里的顺序
    int n;
    int kindDeg[6]; // 级数编号，用来判断 add 要不要升成 9/11/13
    int nKind;
};

/** fb 记法里的「级数」→ 相对根音的半音数 */
int m21MapDegree(int d)
{
    switch (d)
    {
    case 3: return 4;
    case 5: return 7;
    case 7: return 11;
    case 9: return 2;
    case 11: return 5;
    case 13: return 9;
    case 2: return 2;
    case 4: return 5;
    case 6: return 9;
    default: return 0;
    }
}

/** 把 fb 字符串（1,-3,-5,-7）解析成半音表与级数表，只做一次 */
const ParsedM21* m21Table(int& count)
{
    static ParsedM21 cache[TIPO_COUNT];
    static bool built = false;

    if (!built)
    {
        built = true;
        for (int i = 0; i < TIPO_COUNT; ++i)
        {
            ParsedM21& p = cache[i];
            p.n = 0;
            p.nKind = 0;

            int num = 0, alt = 0;
            bool has = false;
            const wchar_t* s = TIPOS[i].fb;

            for (const wchar_t* q = s;; ++q)
            {
                const wchar_t c = *q;
                if (c == L',' || c == 0)
                {
                    if (has && num > 0)
                    {
                        if (num == 1)
                            p.kindDeg[p.nKind++] = 1;
                        else if (p.n < 6 && p.nKind < 6)
                        {
                            p.kindDeg[p.nKind++] = num;
                            p.deg[p.n++] = m21MapDegree(num) + alt;
                        }
                    }
                    num = 0;
                    alt = 0;
                    has = false;
                    if (c == 0)
                        break;
                    continue;
                }
                if (c == L'-') { --alt; has = true; }
                else if (c == L'#') { ++alt; has = true; }
                else if (c >= L'0' && c <= L'9') { num = num * 10 + (c - L'0'); has = true; }
            }
        }
    }

    count = TIPO_COUNT;
    return cache;
}

/** 上游 compare()：逐槽位比对，允许「整级缺掉」（且只允许表里许可的那几级） */
bool m21Compare(const int* in, int inN, const int* given, int givenN, const int* omits, int nOmits)
{
    static const int SLOT_DEG[6] = {3, 5, 7, 9, 11, 13};
    static const int SLOT_SEMI[6] = {4, 7, 11, 2, 5, 9};

    if (givenN > inN)
        return false;

    for (int i = 0; i < givenN; ++i)
    {
        if (in[i] == given[i])
            continue;

        bool ok = false;
        for (int k = 0; k < nOmits; ++k)
            if (omits[k] == SLOT_DEG[i] && given[i] == SLOT_SEMI[i] && in[i] < 0)
                ok = true;
        if (!ok)
            return false;
    }
    return true;
}

int m21Pick(const bool* present, int a, int b, int c = -1)
{
    if (present[a])
        return a;
    if (b > 0 && present[b])
        return b;
    if (c > 0 && present[c])
        return c;
    return -1;
}

/** 上游 _findRoot：先找叠三度，找不到就按「头上三/五/七/九度谁多」打分 */
int m21Root(const std::vector<int>& pcs, int bassPc)
{
    const int n = (int) pcs.size();
    if (n == 1)
        return pcs[0];
    if (n == 7) // 13 和弦：上游直接认低音
        return bassPc;

    std::vector<int> s = pcs;
    std::sort(s.begin(), s.end());

    for (int start = 0; start < n; ++start)
    {
        bool all = true;
        for (int k = 1; k < n; ++k)
        {
            const int a = s[(start + k - 1) % n];
            const int b = s[(start + k) % n];
            int leap = b - a;
            if (leap <= 0)
                leap += 12;
            if (leap != 3 && leap != 4)
            {
                all = false;
                break;
            }
        }
        if (all)
            return s[start];
    }

    static const int OFF[6][3] = {{4, 3, 2}, {7, 6, 8}, {10, 11, 9}, {2, 1, 3}, {5, 6, 4}, {9, 8, 10}};

    int bestPc = s[0];
    double bestScore = -1.0;
    for (int i = 0; i < n; ++i)
    {
        bool rel[12] = {};
        for (int k = 0; k < n; ++k)
            rel[wrap12(s[k] - s[i])] = true;

        double score = 0.0;
        for (int t = 0; t < 6; ++t)
        {
            bool has = false;
            for (int j = 0; j < 3; ++j)
                if (OFF[t][j] > 0 && rel[OFF[t][j]])
                {
                    has = true;
                    break;
                }
            if (has)
                score += 1.0 / (double) (t + 6);
        }
        if (score > bestScore + 1e-9)
        {
            bestScore = score;
            bestPc = s[i];
        }
    }
    return bestPc;
}

/** 半音距离 → (级数, 升降)；2/4/6 级在类型里本来没有的话升成 9/11/13 */
std::pair<int, int> m21DegreeAlter(int off, const ParsedM21& p)
{
    static const int NUM[12] = {1, 2, 2, 3, 3, 4, 5, 5, 6, 6, 7, 7};
    static const int ALT[12] = {0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0};

    int deg = NUM[off];
    const int alt = ALT[off];

    if (deg == 2 || deg == 4 || deg == 6)
    {
        bool inKind = false;
        for (int i = 0; i < p.nKind; ++i)
            if (p.kindDeg[i] == deg)
                inKind = true;
        if (!inKind)
            deg += 7;
    }
    return std::make_pair(deg, alt);
}

/** 根音 + 低音 + 后缀 → 可直接展示的命名，三个引擎共用同一套填法 */
Naming packNaming(int rootPc, int bassPc, int keyRootPc, const std::wstring& suffix, bool minor,
                  bool slash)
{
    Naming n;
    n.valid = true;
    n.rootName = spellPc(rootPc, keyRootPc);
    n.bassName = spellPc(bassPc, keyRootPc);

    const Chrom& deg = CHROM[wrap12(rootPc - keyRootPc)];
    n.degreeNum = deg.a;

    std::wstring roman = deg.r;
    if (minor)
        for (auto& ch : roman)
            ch = (wchar_t) std::towlower(ch);
    n.romanNum = roman;

    n.sym = L"";
    n.suf = suffix;
    n.romanSuf = suffix;
    n.isSlash = slash;
    n.absolute = n.rootName + suffix + (slash ? (L"/" + n.bassName) : std::wstring());
    n.roman = roman + suffix;
    n.arabic = deg.a + suffix;
    return n;
}

Naming academicCore(const std::vector<int>& notes, int keyRootPc)
{
    Naming n;
    if (notes.empty())
        return n;

    std::vector<int> pcs;
    int lowest = notes[0];
    for (int x : notes)
    {
        if (x < lowest)
            lowest = x;
        const int pc = wrap12(x);
        if (std::find(pcs.begin(), pcs.end(), pc) == pcs.end())
            pcs.push_back(pc);
    }
    const int bassPc = wrap12(lowest);

    if (pcs.size() == 1)
        return packNaming(pcs[0], pcs[0], keyRootPc, L"", false, false);

    const int rootPc = m21Root(pcs, bassPc);

    bool present[12] = {};
    for (int pc : pcs)
        present[wrap12(pc - rootPc)] = true;

    const int d3 = m21Pick(present, 4, 3);
    const int d5 = m21Pick(present, 7, 6, 8);
    const int d7 = m21Pick(present, 10, 11, 9);
    const int d9 = m21Pick(present, 2, 1, 3);
    const int d11 = m21Pick(present, 5, 6);
    const int d13 = m21Pick(present, 9, 8, 10);

    const int nPc = (int) pcs.size();
    const bool isTriad = (nPc == 3);
    const bool isSeventh = (nPc == 4 && d3 > 0 && d5 > 0 && d7 > 0);

    int tblCount = 0;
    const ParsedM21* tbl = m21Table(tblCount);

    int hit = -1;
    for (int ti = 0; ti < tblCount; ++ti)
    {
        const ParsedM21& p = tbl[ti];
        bool ok = false;

        if (p.n == 2 && isTriad)
        {
            const int in[2] = {d3, d5};
            ok = m21Compare(in, 2, p.deg, 2, nullptr, 0);
        }
        else if (p.n == 3 && isSeventh)
        {
            const int in[3] = {d3, d5, d7};
            ok = m21Compare(in, 3, p.deg, 3, nullptr, 0);
        }
        else if (p.n == 4 && d9 > 0 && d11 < 0 && d13 < 0)
        {
            const int in[4] = {d3, d5, d7, d9};
            const int om[1] = {5};
            ok = m21Compare(in, 4, p.deg, 4, om, 1);
        }
        else if (p.n == 5 && d11 > 0 && d13 < 0)
        {
            const int in[5] = {d3, d5, d7, d9, d11};
            const int om[2] = {3, 5};
            ok = m21Compare(in, 5, p.deg, 5, om, 2);
        }
        else if (p.n == 6 && d13 > 0)
        {
            const int in[6] = {d3, d5, d7, d9, d11, d13};
            const int om[3] = {5, 11, 9};
            ok = m21Compare(in, 6, p.deg, 6, om, 3);
        }

        if (ok)
            hit = ti;
    }

    if (hit < 0)
    {
        // 退化：按「命中级数最多」再试一遍（sus、power、变化和弦靠这条）
        int bestN = 0;
        for (int ti = 0; ti < tblCount; ++ti)
        {
            const ParsedM21& p = tbl[ti];
            if (p.nKind < 2)
                continue;

            int order[6];
            for (int i = 0; i < p.nKind; ++i)
                order[i] = p.kindDeg[i];
            std::sort(order, order + p.nKind);

            int toCompare[6];
            int cnt = 0;
            bool bad = false;
            for (int i = 0; i < p.nKind; ++i)
            {
                int v = -1;
                switch (order[i])
                {
                case 1: continue;
                case 2: v = d9; break;
                case 3: v = d3; break;
                case 4: v = d11; break;
                case 5: v = d5; break;
                case 6: v = d13; break;
                case 7: v = d7; break;
                case 9: v = d9; break;
                case 11: v = d11; break;
                case 13: v = d13; break;
                default: bad = true; break;
                }
                if (bad || cnt >= 6)
                {
                    bad = true;
                    break;
                }
                toCompare[cnt++] = v;
            }
            if (bad)
                continue;

            if (m21Compare(toCompare, cnt, p.deg, p.n, nullptr, 0) && bestN < p.n)
            {
                bestN = p.n;
                hit = ti;
            }
        }
    }

    if (hit < 0)
        return weightedCore(notes, keyRootPc, false); // 上游这里返回“无法识别”，我们退回 Weighted

    const TipoM21& kind = TIPOS[hit];
    const ParsedM21* useP = &tbl[hit];
    int outRoot = rootPc;
    std::wstring suffix = kind.abbr;
    bool slash = false;

    if (bassPc != rootPc)
    {
        if (std::wstring(kind.abbr) == L"sus2")
        {
            // 上游：sus2 一转位就当成 sus4 —— 根音换成低音，音级表也换成 sus4 的，
            // 否则会拿 sus2 的 [2,7] 去和 sus4 的名字比，算出 add11/omit2 这种鬼东西
            outRoot = bassPc;
            suffix = L"sus";
            for (int i = 0; i < tblCount; ++i)
                if (std::wstring(TIPOS[i].kind) == L"suspended-fourth")
                {
                    useP = &tbl[i];
                    break;
                }
        }
        else
            slash = true;
    }
    const ParsedM21& p = *useP;

    bool pres[12] = {};
    for (int pc : pcs)
        pres[wrap12(pc - outRoot)] = true;

    bool perfect[12] = {};
    perfect[0] = true;
    for (int i = 0; i < p.n; ++i)
        perfect[wrap12(p.deg[i])] = true;

    std::vector<std::pair<int, int>> adds, subs;
    for (int off = 0; off < 12; ++off)
    {
        if (pres[off] && !perfect[off])
            adds.push_back(m21DegreeAlter(off, p));
        else if (!pres[off] && perfect[off])
            subs.push_back(m21DegreeAlter(off, p));
    }
    std::sort(adds.begin(), adds.end());
    std::sort(subs.begin(), subs.end());

    for (const auto& a : adds)
    {
        suffix += L"add";
        if (a.second < 0)
            suffix.append((size_t) (-a.second), L'b');
        else if (a.second > 0)
            suffix.append((size_t) a.second, L'#');
        suffix += std::to_wstring(a.first);
    }
    for (const auto& s : subs)
        suffix += L"omit" + std::to_wstring(s.first);

    return packNaming(outRoot, bassPc, keyRootPc, suffix, kind.minor, slash);
}

} // namespace

// ---------------------------------------------------------------- 引擎分派
// 想加自己的策略：写一个 Naming xxxEngine(notes, keyRootPc)，在这里挂一行，
// 再把名字和数量同步到 ENGINE_NAMES / ENGINE_COUNT（theory.h）即可。

Naming analyzeNotes(const std::vector<int>& notes, int engine, int keyRootPc)
{
    switch (engine)
    {
    case ENGINE_CLASSIC:
        return naming(detect(notes), keyRootPc);
    case ENGINE_VOICING:
        return weightedCore(notes, keyRootPc, true);
    case ENGINE_M21:
        return academicCore(notes, keyRootPc);
    case ENGINE_WEIGHTED:
    default:
        return weightedCore(notes, keyRootPc, false);
    }
}

} // namespace th
