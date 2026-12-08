// 临时探针：把一组有代表性的音符丢进 detect/naming，看实际输出，
// 用来对比 tonal / Chordkit 的命名能力。不参与插件构建。
#include "theory.h"

#include <cstdio>
#include <string>
#include <vector>

static void probe(const char* label, std::vector<int> notes)
{
    std::wprintf(L"%-22hs", label);
    for (int e = 0; e < th::ENGINE_COUNT; ++e)
    {
        const th::Naming n = th::analyzeNotes(notes, e, 3); // Eb 大调，与插件默认一致
        std::wprintf(L" | %-10s %-14s", th::ENGINE_NAMES[e],
                     n.absolute.empty() ? L"-" : n.absolute.c_str());
    }
    std::wprintf(L"\n");
}

int main()
{
    // 简单三和弦 / 七和弦
    probe("C E G", {60, 64, 67});
    probe("E G C (1st inv)", {64, 67, 72});
    // 六和弦歧义
    probe("C E G A", {60, 64, 67, 69});
    // 缺五度
    probe("C E B (no5 maj7)", {60, 64, 71});
    // 属七变化
    probe("C E G Bb Db (7b9)", {60, 64, 67, 70, 73});
    probe("C E G# Bb (7#9)", {60, 64, 68, 70});
    // 扩展
    probe("C E G B D (maj9)", {60, 64, 67, 71, 74});
    probe("C E G B D F# (maj9#11)", {60, 64, 67, 71, 74, 78});
    // sus / add
    probe("C F G (sus4)", {60, 65, 67});
    probe("C D G (sus2)", {60, 62, 67});
    probe("C E G D (add9)", {60, 64, 67, 74});
    // 高叠
    probe("C E G Bb D F A (13)", {60, 64, 67, 70, 74, 77, 81});
    // 转位
    probe("G B D F (G7)", {67, 71, 74, 77});
    probe("B D F A (Bm7b5)", {71, 74, 77, 81});
    // 二音
    probe("C G (power)", {60, 67});
    // 音区感知：同一个 pc，低八度 vs 高八度
    probe("C3 D3 G3 (sus2)", {48, 50, 55});
    probe("C3 E3 D3 G3 (add2)", {48, 52, 50, 55});
    probe("C3 E3 G3 D5 (add9)", {48, 52, 55, 74});
    probe("C3 G3 D4 A4 (11)", {48, 55, 62, 69});
    // 增 / 减
    probe("C E G# (aug)", {60, 64, 68});
    probe("C Eb Gb (dim)", {60, 63, 66});
    probe("C Eb Gb Bbb (dim7)", {60, 63, 66, 69});
    // 属七变化
    probe("C E G Bb Eb (7#9)", {60, 64, 67, 70, 75});
    probe("C E G Bb Ab (7b13)", {60, 64, 67, 70, 80});
    // 六九
    probe("C E G A D (6/9)", {60, 64, 67, 69, 74});
    // 半减 / 全减转位
    probe("F# A C E (m7b5)", {66, 69, 72, 76});
    // 常见演奏声位（决定默认引擎的几组）
    probe("C E Bb D (9 no5)", {60, 64, 70, 74});
    probe("C E A (A/C)", {60, 64, 69});
    probe("F A C E (Fmaj7)", {65, 69, 72, 76});
    probe("C D E G (add9 voicing)", {60, 62, 64, 67});
    probe("C F Bb Eb (quartal)", {60, 65, 70, 75});
    probe("Eb G Bb D (Ebmaj7)", {51, 55, 58, 62});
    probe("C Eb Gb Bb (m7b5)", {60, 63, 66, 70});
    probe("A C E G (Am7)", {57, 60, 64, 67});
    probe("C G Bb Eb (7#9 rootless)", {60, 67, 70, 75});
    return 0;
}
