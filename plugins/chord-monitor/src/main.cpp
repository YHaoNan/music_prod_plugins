#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <clap/clap.h>

#include "theory.h"

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

static const wchar_t* kContainerClass = L"ChordMonitorNative";

// 设计坐标系，绘制时按窗口实际大小整体缩放
static const float DW = 980.0f;
static const float DH = 250.0f;

namespace palette
{
// 平面化配色：冷灰底 + 单一琥珀强调色，不用渐变和拟物质感
inline Color bg() { return Color(0x1B, 0x1B, 0x1E); }
inline Color well() { return Color(0x13, 0x13, 0x16); }        // 键盘底槽
inline Color panel() { return Color(0x24, 0x24, 0x28); }
inline Color panelLine() { return Color(0x33, 0x33, 0x3A); }
inline Color ctl() { return Color(0x2E, 0x2E, 0x34); }
inline Color ctlHover() { return Color(0x3A, 0x3A, 0x43); }
inline Color field() { return Color(0x1D, 0x1D, 0x22); }
inline Color line() { return Color(0x15, 0x15, 0x18); }
inline Color text() { return Color(0xE6, 0xE6, 0xE9); }
inline Color dim() { return Color(0x9B, 0x9B, 0xA4); }
inline Color dim2() { return Color(0x6C, 0x6C, 0x76); }
inline Color accent() { return Color(0xE9, 0xA1, 0x3B); }
inline Color accentSoft() { return Color(0xC8, 0x96, 0x5E); }
inline Color accentDim() { return Color(0x8A, 0x66, 0x3A); }
inline Color green() { return Color(0x2F, 0xBF, 0x6B); }
inline Color greenDeep() { return Color(0x16, 0x6E, 0x3E); } // 黑键用深一档，否则和绿白键糊成一片
inline Color red() { return Color(0xF0, 0x52, 0x4B); }
inline Color keyGray() { return Color(0xE2, 0xE2, 0xE6); }
inline Color keyBlack() { return Color(0x1F, 0x1F, 0x24); }
inline Color keyEdge() { return Color(0x12, 0x12, 0x16); }
inline Color labelDark() { return Color(0x4A, 0x4A, 0x52); }
inline Color labelOnGreen() { return Color(0x08, 0x2E, 0x19); }
inline Color labelOnDeep() { return Color(0xDC, 0xF7, 0xE4); }
// 主音（tonic）单独一档：调内音是绿，主音是琥珀，远看就能定位根音
inline Color rootFill() { return Color(0xF0, 0xA6, 0x3A); }      // 白键主音
inline Color rootFillDeep() { return Color(0xB8, 0x7C, 0x1E); }  // 黑键主音，压深但保持亮度
inline Color rootLine() { return Color(0xFF, 0xDA, 0x9C); }      // 主音键亮描边，按下变红后仍能认出根音
inline Color labelOnRoot() { return Color(0x2E, 0x1D, 0x04); }
inline Color labelOnRootDeep() { return Color(0xFF, 0xED, 0xD2); }
inline Color rootSub() { return Color(0x6A, 0x44, 0x10); }
inline Color ctlOn() { return Color(0x4A, 0x38, 0x23); }
} // namespace palette

// 控件标号（琴键用 midi 值，其余用大数）
enum
{
    CTRL_KEY_ROOT = 1002,
    CTRL_SCALE = 1003,
    CTRL_BEGINNER = 1004,
    CTRL_SHOW_ARABIC = 1005,
    CTRL_SHOW_ROMAN = 1006,
    CTRL_SHOW_ABSOLUTE = 1007,
    CTRL_LO_DEC = 1008,
    CTRL_LO_INC = 1009,
    CTRL_HI_DEC = 1010,
    CTRL_HI_INC = 1011,
    CTRL_SAVE_DEFAULT = 1012,
    CTRL_RESTORE_DEFAULT = 1013,
    CTRL_LO_VAL = 1014,
    CTRL_HI_VAL = 1015,
    CTRL_ENGINE = 1016,
};

// 出厂默认值：新实例第一次启动时用这套；点 Save 之后以用户存的默认值为准
static const int DEF_LO = 36;  // C2
static const int DEF_HI = 84;  // C6
static const int RANGE_SPAN_MIN = 12; // 至少一个八度
static const int RANGE_LO_LIMIT = 12; // C0
static const int RANGE_HI_LIMIT = 108; // C8

struct Plugin
{
    clap_plugin_t clap{};
    clap_host_t* host = nullptr;

    HWND container = nullptr;
    uint32_t width = (uint32_t) DW;
    uint32_t height = (uint32_t) DH;

    // 来自 DAW 的按键
    mutable std::mutex mtx;
    std::set<int> keys;
    std::atomic<bool> dirty{true};

    // 界面状态，只在 UI 线程读写
    int keyRoot = 3; // Eb
    int scaleIdx = 0;
    int engine = th::ENGINE_WEIGHTED; // 命名引擎
    bool beginner = false;
    bool showArabic = true;
    bool showRoman = true;
    bool showAbsolute = true;
    int lo = DEF_LO; // 键盘左边界（midi）
    int hi = DEF_HI; // 键盘右边界（midi）

    // 0=关闭，1=调式下拉，2=音阶下拉
    int dropdown = 0;
    int mouseKey = -1;

    int hoverId = 0; // 鼠标悬停的控件，用于 hover 反馈

    // 边界拖动状态：0=无，1=左边界，2=右边界
    int dragEdge = 0;
    float dragX0 = 0.0f;
    int dragVal0 = 0;

    // 顶栏一闪而过的提示（Save / Reset 的反馈）
    std::wstring toast;
    ULONGLONG toastUntil = 0;

    void setKey(int key, bool on)
    {
        std::lock_guard<std::mutex> lk(mtx);
        if (on)
            keys.insert(key);
        else
            keys.erase(key);
    }

    std::vector<int> snapshot() const
    {
        std::lock_guard<std::mutex> lk(mtx);
        return std::vector<int>(keys.begin(), keys.end());
    }
};

static inline Plugin* S(const clap_plugin_t* p) { return (Plugin*) p->plugin_data; }

// ---------------------------------------------------------------- gdiplus

static ULONG_PTR g_gdiToken = 0;

static void ensureGdiplus()
{
    static bool done = false;
    if (done)
        return;
    GdiplusStartupInput in;
    GdiplusStartup(&g_gdiToken, &in, nullptr);
    done = true;
}

// ---------------------------------------------------------------- geometry

static bool isWhitePc(int pc)
{
    return pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
}

struct KeyBox
{
    int midi;
    bool black;
    RectF r;
};

struct ChipBox
{
    int id;
    RectF r;
    std::wstring label;
    bool active;
    int style = 0; // 0=按钮 1=数值字段 2=纯文字
};

struct View
{
    float scale = 1.0f;
    float ox = 0.0f;
};

static View viewOf(int W, int H)
{
    View v;
    const float sx = (float) W / DW;
    const float sy = (float) H / DH;
    v.scale = sx < sy ? sx : sy;
    v.ox = ((float) W - DW * v.scale) * 0.5f;
    return v;
}

static const float KB_X = 6.0f;
static const float KB_Y = 24.0f;
static const float KB_H = 118.0f;
static const float KB_W = DW - 12.0f;

// 键与键之间留出的空隙：高亮时也靠这条缝把边界撑出来
static const float KEY_GAP = 2.0f;

static int pc12(int midi) { return ((midi % 12) + 12) % 12; }

// 音名 + 八度，例如 C2 / Eb3（八度按 midi 48 = C3）
static std::wstring noteLabel(int midi, int keyRoot)
{
    return th::keyName(pc12(midi), keyRoot) + std::to_wstring(midi / 12 - 1);
}

// 把左右边界夹回合法区间，并保证至少一个八度
static void clampRange(Plugin* s)
{
    if (s->lo < RANGE_LO_LIMIT)
        s->lo = RANGE_LO_LIMIT;
    if (s->hi > RANGE_HI_LIMIT)
        s->hi = RANGE_HI_LIMIT;
    if (s->hi - s->lo < RANGE_SPAN_MIN)
    {
        if (s->hi + RANGE_SPAN_MIN <= RANGE_HI_LIMIT)
            s->hi = s->lo + RANGE_SPAN_MIN;
        else
        {
            s->hi = s->lo + RANGE_SPAN_MIN;
            s->lo = s->hi - RANGE_SPAN_MIN;
        }
    }
    if (s->lo < RANGE_LO_LIMIT)
        s->lo = RANGE_LO_LIMIT;
}

static void layoutKeys(const Plugin* s, std::vector<KeyBox>& out)
{
    out.clear();

    const int startMidi = s->lo;
    const int endMidi = s->hi;

    std::vector<int> whites;
    for (int m = startMidi; m <= endMidi; ++m)
        if (isWhitePc(pc12(m)))
            whites.push_back(m);
    if (whites.size() < 2)
        return;

    const float ww = KB_W / (float) whites.size();
    const float bw = ww * 0.58f;
    const float bh = KB_H * 0.62f;

    for (size_t i = 0; i < whites.size(); ++i)
    {
        KeyBox k;
        k.midi = whites[i];
        k.black = false;
        k.r.X = KB_X + (float) i * ww;
        k.r.Y = KB_Y;
        k.r.Width = ww - KEY_GAP;
        k.r.Height = KB_H;
        out.push_back(k);
    }

    for (int m = startMidi; m <= endMidi; ++m)
    {
        if (isWhitePc(pc12(m)))
            continue;
        int idx = -1;
        for (size_t i = 0; i < whites.size(); ++i)
            if (whites[i] < m)
                idx = (int) i;
        if (idx < 0)
            continue;

        const float cx = KB_X + (float) (idx + 1) * ww;
        KeyBox k;
        k.midi = m;
        k.black = true;
        k.r.X = cx - bw * 0.5f;
        k.r.Y = KB_Y;
        k.r.Width = bw;
        k.r.Height = bh;
        out.push_back(k);
    }
}

static const float ROW1_Y = 157.0f;
static const float ROW2_Y = 185.0f;
static const float ROW3_Y = 213.0f;
static const float CHIP_H = 22.0f;

static void layoutChips(const Plugin* s, std::vector<ChipBox>& out)
{
    out.clear();

    auto chip = [&](int id, float x, float y, float w, const std::wstring& label, bool active) {
        ChipBox c;
        c.id = id;
        c.r = RectF(x, y, w, CHIP_H);
        c.label = label;
        c.active = active;
        out.push_back(c);
    };
    auto field = [&](int id, float x, float y, float w, const std::wstring& label) {
        ChipBox c;
        c.id = id;
        c.r = RectF(x, y, w, CHIP_H);
        c.label = label;
        c.active = true;
        c.style = 1;
        out.push_back(c);
    };
    auto sep = [&](float x, float y, float w, const std::wstring& label) {
        ChipBox c;
        c.id = 0;
        c.r = RectF(x, y, w, CHIP_H);
        c.label = label;
        c.active = false;
        c.style = 2;
        out.push_back(c);
    };

    // 第一行：调式 + 音阶 + 命名引擎（行末对齐面板右边界）
    chip(CTRL_KEY_ROOT, 634.0f, ROW1_Y, 54.0f, th::ROOTS[pc12(s->keyRoot)].label, true);
    chip(CTRL_SCALE, 696.0f, ROW1_Y, 178.0f, th::SCALES[s->scaleIdx].label, true);
    chip(CTRL_ENGINE, 882.0f, ROW1_Y, 84.0f, th::ENGINE_NAMES[s->engine], true);

    // 第二行：新手模式 + 三行读数开关，右侧两个动作按钮
    chip(CTRL_BEGINNER, 634.0f, ROW2_Y, 66.0f, L"Beginner", s->beginner);
    chip(CTRL_SHOW_ARABIC, 706.0f, ROW2_Y, 26.0f, L"1", s->showArabic);
    chip(CTRL_SHOW_ROMAN, 738.0f, ROW2_Y, 26.0f, L"I", s->showRoman);
    chip(CTRL_SHOW_ABSOLUTE, 770.0f, ROW2_Y, 32.0f, L"Eb", s->showAbsolute);

    ChipBox act1;
    act1.id = CTRL_SAVE_DEFAULT;
    act1.r = RectF(866.0f, ROW2_Y, 46.0f, CHIP_H);
    act1.label = L"Save";
    act1.active = false;
    act1.style = 3;
    out.push_back(act1);

    ChipBox act2;
    act2.id = CTRL_RESTORE_DEFAULT;
    act2.r = RectF(918.0f, ROW2_Y, 48.0f, CHIP_H);
    act2.label = L"Reset";
    act2.active = false;
    act2.style = 3;
    out.push_back(act2);

    // 第三行：键盘左右边界（可拖动、可滚轮）
    chip(CTRL_LO_DEC, 634.0f, ROW3_Y, 18.0f, L"", false);
    field(CTRL_LO_VAL, 656.0f, ROW3_Y, 44.0f, noteLabel(s->lo, s->keyRoot));
    chip(CTRL_LO_INC, 704.0f, ROW3_Y, 18.0f, L"", false);

    sep(726.0f, ROW3_Y, 8.0f, L"–");

    chip(CTRL_HI_DEC, 738.0f, ROW3_Y, 18.0f, L"", false);
    field(CTRL_HI_VAL, 760.0f, ROW3_Y, 44.0f, noteLabel(s->hi, s->keyRoot));
    chip(CTRL_HI_INC, 808.0f, ROW3_Y, 18.0f, L"", false);
}

struct DropItem
{
    int idx;
    RectF r;
    std::wstring label;
    bool sel;
};

static const float DD_ITEM_H = 12.0f;

// 向上展开：下方没有空间，列表底边贴住 chip 顶部
static void layoutDropdown(const Plugin* s, std::vector<DropItem>& out, RectF& box)
{
    out.clear();
    if (s->dropdown == 0)
        return;

    const int dd = s->dropdown;
    int n = 12;
    float x = 634.0f;
    float w = 54.0f;
    if (dd == 2)
    {
        n = th::SCALE_COUNT;
        x = 696.0f;
        w = 178.0f;
    }
    else if (dd == 3)
    {
        n = th::ENGINE_COUNT;
        x = 882.0f;
        w = 84.0f;
    }

    const float bottom = ROW1_Y - 2.0f;
    const float top = bottom - (float) n * DD_ITEM_H;

    for (int i = 0; i < n; ++i)
    {
        DropItem d;
        d.idx = i;
        d.r = RectF(x, top + (float) i * DD_ITEM_H, w, DD_ITEM_H);
        if (dd == 1)
            d.label = th::ROOTS[i].label;
        else if (dd == 2)
            d.label = th::SCALES[i].label;
        else
            d.label = th::ENGINE_NAMES[i];

        if (dd == 1)
            d.sel = (s->keyRoot == i);
        else if (dd == 2)
            d.sel = (s->scaleIdx == i);
        else
            d.sel = (s->engine == i);
        out.push_back(d);
    }
    box = RectF(x, top, w, (float) n * DD_ITEM_H);
}

// ---------------------------------------------------------------- drawing

static void fillRect(Graphics& g, Color c, const RectF& r)
{
    SolidBrush b(c);
    g.FillRectangle(&b, r);
}

static void strokeRect(Graphics& g, Color c, const RectF& r)
{
    Pen p(c, 1.0f);
    g.DrawRectangle(&p, r.X, r.Y, r.Width, r.Height);
}

// ---- 圆角：平面化风格靠圆角和留白，而不是阴影和渐变

static void roundPath(GraphicsPath& p, const RectF& r, float rad)
{
    const float d = rad * 2.0f;
    p.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

static void fillRound(Graphics& g, Color c, const RectF& r, float rad)
{
    GraphicsPath p;
    roundPath(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}

static void strokeRound(Graphics& g, Color c, const RectF& r, float rad, float w = 1.0f)
{
    GraphicsPath p;
    roundPath(p, r, rad);
    Pen pen(c, w);
    g.DrawPath(&pen, &p);
}

// 琴键：只有底部圆角，像真的键子落在槽里
static void keyPath(GraphicsPath& p, const RectF& r, float rad)
{
    const float d = rad * 2.0f;
    p.StartFigure();
    p.AddLine(r.X, r.Y, r.X + r.Width, r.Y);
    p.AddLine(r.X + r.Width, r.Y, r.X + r.Width, r.Y + r.Height - rad);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

static void fillKey(Graphics& g, Color c, const RectF& r, float rad)
{
    GraphicsPath p;
    keyPath(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}

static void strokeKey(Graphics& g, Color c, const RectF& r, float rad)
{
    GraphicsPath p;
    keyPath(p, r, rad);
    Pen pen(c, 1.0f);
    g.DrawPath(&pen, &p);
}

static void triCaret(Graphics& g, Color c, const RectF& r)
{
    const float cx = r.X + r.Width * 0.5f;
    const float cy = r.Y + r.Height * 0.5f;
    PointF pts[3] = {{cx - 3.2f, cy - 1.6f}, {cx + 3.2f, cy - 1.6f}, {cx, cy + 2.4f}};
    SolidBrush b(c);
    g.FillPolygon(&b, pts, 3);
}

// 左右箭头用三角形画，比字符 "<" 稳
static void triArrow(Graphics& g, Color c, const RectF& r, bool pointLeft)
{
    const float cy = r.Y + r.Height * 0.5f;
    const float hw = 3.4f;
    const float hh = 4.6f;
    const float cx = r.X + r.Width * 0.5f;
    PointF pts[3];
    if (pointLeft)
    {
        pts[0] = PointF(cx + hw, cy - hh);
        pts[1] = PointF(cx + hw, cy + hh);
        pts[2] = PointF(cx - hw, cy);
    }
    else
    {
        pts[0] = PointF(cx - hw, cy - hh);
        pts[1] = PointF(cx - hw, cy + hh);
        pts[2] = PointF(cx + hw, cy);
    }
    SolidBrush b(c);
    g.FillPolygon(&b, pts, 3);
}

static void textAt(Graphics& g, const std::wstring& s, Font& f, Color c, const RectF& r,
                   StringAlignment hAlign, StringAlignment vAlign)
{
    SolidBrush b(c);
    StringFormat fmt;
    fmt.SetAlignment(hAlign);
    fmt.SetLineAlignment(vAlign);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
    g.DrawString(s.c_str(), (INT) s.size(), &f, r, &fmt, &b);
}

static void textCenter(Graphics& g, const std::wstring& s, Font& f, Color c, const RectF& r)
{
    textAt(g, s, f, c, r, StringAlignmentCenter, StringAlignmentCenter);
}

/** 量宽度时去掉 GDI+ 默认的 fit box 边距，居中才准 */
static float measureW(Graphics& g, const std::wstring& s, Font& f)
{
    if (s.empty())
        return 0.0f;
    StringFormat fmt;
    fmt.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoFitBlackBox |
                       StringFormatFlagsNoClip);
    RectF bounds;
    g.MeasureString(s.c_str(), (INT) s.size(), &f, RectF(0, 0, 4000.0f, 400.0f), &fmt, &bounds);
    return bounds.Width;
}

/** 一张读数卡片：stacked=false 时「大字 + 后缀」横排；true 时上下两行 */
static void chCard(Graphics& g, const std::wstring& big, const std::wstring& sub, float bigPx,
                   float subPx, Color cb, Color cs, const RectF& r, bool stacked)
{
    Font fb(L"Consolas", bigPx, FontStyleBold, UnitPixel);
    Font fs(L"Consolas", subPx, FontStyleBold, UnitPixel);
    const float wb = measureW(g, big, fb);
    const float ws = measureW(g, sub, fs);

    if (!stacked)
    {
        const float gap = (wb > 0 && ws > 0) ? 5.0f : 0.0f;
        const float x = r.X + (r.Width - (wb + gap + ws)) * 0.5f;
        if (!big.empty())
            textAt(g, big, fb, cb, RectF(x, r.Y, wb + 120.0f, r.Height), StringAlignmentNear,
                   StringAlignmentCenter);
        if (!sub.empty())
            textAt(g, sub, fs, cs,
                   RectF(x + wb + gap - 1.0f, r.Y + (bigPx - subPx) * 0.30f, ws + 120.0f, r.Height),
                   StringAlignmentNear, StringAlignmentCenter);
        return;
    }

    const float bh = bigPx * 1.18f;
    const float sh = subPx * 1.18f;
    const float y0 = r.Y + (r.Height - (bh + sh + 1.0f)) * 0.5f;
    if (!big.empty())
        textAt(g, big, fb, cb, RectF(r.X, y0, r.Width, bh), StringAlignmentCenter,
               StringAlignmentCenter);
    if (!sub.empty())
        textAt(g, sub, fs, cs, RectF(r.X, y0 + bh + 1.0f, r.Width, sh), StringAlignmentCenter,
               StringAlignmentCenter);
}

/** 两段不同颜色的文字左对齐连排 */

static float textPair(Graphics& g, const std::wstring& a, const std::wstring& b, Font& fa,
                      Font& fb, Color ca, Color cb, float x, float y, float h)
{
    float cursor = x;
    if (!a.empty())
    {
        textAt(g, a, fa, ca, RectF(cursor, y, 600.0f, h), StringAlignmentNear,
               StringAlignmentCenter);
        RectF bounds;
        g.MeasureString(a.c_str(), (INT) a.size(), &fa, RectF(0, 0, 2000.0f, 200.0f), &bounds);
        cursor += bounds.Width;
    }
    if (!b.empty())
        textAt(g, b, fb, cb, RectF(cursor, y, 600.0f, h), StringAlignmentNear,
               StringAlignmentCenter);
    return cursor - x;
}

static void paintLog(const char* fmt, ...)
{
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH))
        return;
    const std::wstring dir = std::wstring(base) + L"\\ChordMonitor";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\paint.log";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a") != 0 || !f)
        return;
    char line[512]{};
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf_s(line, _TRUNCATE, fmt, ap);
    va_end(ap);
    fprintf(f, "%s\n", line);
    fclose(f);
}

static void paint(Plugin* s, HDC hdc, int W, int H)
{
    if (W <= 0 || H <= 0)
        return;

    Bitmap buf(W, H, PixelFormat32bppPARGB);
    Graphics g(&buf);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    fillRect(g, palette::bg(), RectF(0, 0, (float) W, (float) H));

    const View view = viewOf(W, H);
    g.ScaleTransform(view.scale, view.scale);
    g.TranslateTransform(view.ox / view.scale, 0.0f);

    fillRect(g, palette::bg(), RectF(0, 0, DW, DH));

    std::vector<int> active = s->snapshot();

    auto isHeld = [&](int midi) {
        for (int k : active)
            if (k == midi)
                return true;
        return s->mouseKey == midi;
    };
    auto inScale = [&](int midi) {
        const int d = ((midi - s->keyRoot) % 12 + 12) % 12;
        const th::Scale& sc = th::SCALES[s->scaleIdx];
        for (int i = 0; i < sc.count; ++i)
            if (sc.iv[i] == d)
                return true;
        return false;
    };
    // 主音 = 调内音里度数 0 的那个（每个八度都标，方便跳位）
    auto isRoot = [&](int midi) {
        return ((midi - s->keyRoot) % 12 + 12) % 12 == 0;
    };

    // ---------- 顶栏 ----------
    {
        const bool live = !active.empty();
        fillRound(g, live ? Color(0x2A, 0x3A, 0x2C) : Color(0x25, 0x25, 0x2A),
                  RectF(8, 5, 74, 15), 7.5f);
        SolidBrush dot(live ? palette::green() : palette::dim2());
        g.FillEllipse(&dot, RectF(15, 10, 5, 5));
        Font fUi(L"Segoe UI", 10.0f, FontStyleRegular, UnitPixel);
        textAt(g, live ? L"PLAYING" : L"IDLE", fUi, live ? palette::green() : palette::dim2(),
               RectF(24, 5, 56, 15), StringAlignmentNear, StringAlignmentCenter);

        fillRect(g, Color(0x2A, 0x2A, 0x30), RectF(0, 22, DW, 1));
    }

    // ---------- 键盘 ----------
    std::vector<KeyBox> boxes;
    layoutKeys(s, boxes);

    fillRound(g, palette::well(), RectF(KB_X - 3, KB_Y - 2, KB_W + 6, KB_H + 5), 5.0f);

    for (const auto& k : boxes)
    {
        if (k.black)
            continue;
        Color c = palette::keyGray();
        if (s->beginner && inScale(k.midi))
            c = isRoot(k.midi) ? palette::rootFill() : palette::green();
        if (isHeld(k.midi))
            c = palette::red();
        fillKey(g, c, k.r, 3.0f);
        strokeKey(g, Color(0x1A, 0x1A, 0x1F), k.r, 3.0f);
    }

    for (const auto& k : boxes)
    {
        if (!k.black)
            continue;
        Color c = palette::keyBlack();
        if (s->beginner && inScale(k.midi))
            c = isRoot(k.midi) ? palette::rootFillDeep() : palette::greenDeep();
        if (isHeld(k.midi))
            c = palette::red();
        // 黑键下面垫一条淡阴影缝，让它"浮"在白键上，但不用真阴影
        fillKey(g, Color(0x0B, 0x0B, 0x0E), RectF(k.r.X - 1, k.r.Y - 1, k.r.Width + 2, k.r.Height + 2), 3.0f);
        fillKey(g, c, k.r, 2.5f);
        strokeKey(g, Color(0x14, 0x14, 0x19), k.r, 2.5f);
    }

    // 主音描边：最后统一补一圈亮边，按下变红时根音位置依然可辨
    if (s->beginner)
    {
        for (const auto& k : boxes)
        {
            if (!isRoot(k.midi))
                continue;
            const float inset = k.black ? 1.6f : 1.8f;
            RectF r(k.r.X + inset, k.r.Y + inset,
                    k.r.Width - inset * 2, k.r.Height - inset * 2);
            if (r.Width <= 1 || r.Height <= 1)
                continue;
            Pen pn(palette::rootLine(), k.black ? 1.6f : 1.8f);
            GraphicsPath gp;
            keyPath(gp, r, k.black ? 2.0f : 2.6f);
            g.DrawPath(&pn, &gp);
        }
    }

    // ---------- 键帽文字：只有新手模式才标，且只标调内键 ----------
    if (s->beginner)
    {
        Font fNote(L"Consolas", 8.0f, FontStyleBold, UnitPixel);
        Font fDeg(L"Consolas", 13.5f, FontStyleBold, UnitPixel);
        Font fRom(L"Consolas", 8.5f, FontStyleBold, UnitPixel);
        Font fBlackDeg(L"Consolas", 10.0f, FontStyleBold, UnitPixel);
        Font fBlackRom(L"Consolas", 7.0f, FontStyleBold, UnitPixel);
        Font fBlackNote(L"Consolas", 6.6f, FontStyleBold, UnitPixel);

        for (const auto& k : boxes)
        {
            if (!inScale(k.midi))
                continue;

            const int pc = pc12(k.midi);
            const std::wstring nm = th::keyName(pc, s->keyRoot);
            const bool held = isHeld(k.midi);
            const bool root = isRoot(k.midi);
            const int deg = ((k.midi - s->keyRoot) % 12 + 12) % 12;

            if (k.black)
            {
                const Color ca = held ? Color(0xFF, 0xFF, 0xFF)
                                      : (root ? palette::labelOnRootDeep() : palette::labelOnDeep());
                const Color cb = held ? Color(0xF0, 0xF0, 0xF0)
                                      : (root ? Color(0xFF, 0xD9, 0xA8) : Color(0xB6, 0xDF, 0xC4));
                textCenter(g, th::CHROM[deg].a, fBlackDeg, ca,
                           RectF(k.r.X, k.r.Y + k.r.Height - 39, k.r.Width, 14));
                textCenter(g, th::CHROM[deg].r, fBlackRom, cb,
                           RectF(k.r.X, k.r.Y + k.r.Height - 26, k.r.Width, 10));
                textCenter(g, nm, fBlackNote, cb,
                           RectF(k.r.X, k.r.Y + k.r.Height - 13, k.r.Width, 10));
            }
            else
            {
                const Color ca = held ? Color(0xFF, 0xFF, 0xFF)
                                      : (root ? palette::labelOnRoot() : palette::labelOnGreen());
                const Color cb = held ? Color(0xF2, 0xF2, 0xF2)
                                      : (root ? palette::rootSub() : Color(0x12, 0x4E, 0x2D));
                textCenter(g, th::CHROM[deg].a, fDeg, ca,
                           RectF(k.r.X, k.r.Y + k.r.Height - 46, k.r.Width, 18));
                textCenter(g, th::CHROM[deg].r, fRom, cb,
                           RectF(k.r.X, k.r.Y + k.r.Height - 27, k.r.Width, 11));
                textCenter(g, nm, fNote, cb,
                           RectF(k.r.X, k.r.Y + k.r.Height - 13, k.r.Width, 12));
            }
        }
    }

    // ---------- 和弦面板：三块读数卡片横向平铺 ----------
    const RectF chordPanel(6, 148, 612, 96);
    fillRound(g, palette::panel(), chordPanel, 5.0f);
    strokeRound(g, palette::panelLine(), chordPanel, 5.0f);

    {
        std::vector<int> all = active;
        if (s->mouseKey >= 0)
            all.push_back(s->mouseKey);

        th::Naming nm;
        if (!all.empty())
            nm = th::analyzeNotes(all, s->engine, s->keyRoot);

        struct Readout
        {
            std::wstring big;
            std::wstring sub;
            Color bigC;
            Color subC;
            Color bar;
        };
        std::vector<Readout> cards;

        if (nm.valid)
        {
            if (s->showArabic)
                cards.push_back({nm.degreeNum, nm.suf, palette::accent(), Color(0xF7, 0xC9, 0x85),
                                 palette::accent()});
            if (s->showRoman)
                cards.push_back({nm.romanNum, nm.sym + nm.romanSuf, palette::text(),
                                 Color(0xC2, 0xC2, 0xCE), Color(0x8C, 0x8C, 0x98)});
            if (s->showAbsolute)
                cards.push_back({nm.rootName,
                                 nm.suf + (nm.isSlash ? L"/" + nm.bassName : L""),
                                 Color(0xFF, 0xFF, 0xFF), Color(0xF3, 0xC4, 0x86),
                                 Color(0xD8, 0xD8, 0xE0)});
        }

        if (cards.empty())
        {
            Font fPh(L"Consolas", 10.0f, FontStyleRegular, UnitPixel);
            textAt(g, nm.valid ? L"all readouts hidden" : L"no notes", fPh, Color(0x51, 0x51, 0x5C),
                   RectF(chordPanel.X, chordPanel.Y, chordPanel.Width, chordPanel.Height),
                   StringAlignmentCenter, StringAlignmentCenter);
        }
        else
        {
            const float pad = 8.0f;
            const float gap = 8.0f;
            const int n = (int) cards.size();
            const RectF area(chordPanel.X + pad, chordPanel.Y + pad,
                             chordPanel.Width - pad * 2, chordPanel.Height - pad * 2);
            const float cw = (area.Width - gap * (float) (n - 1)) / (float) n;
            const float innerW = cw - 28.0f;

            // 三张卡片共用一套字号和排法：只要有一张横排放不下，就整排改成上下两行，
            // 否则会出现「左边横排、中间两行」的参差。
            // 先在不明显缩字的前提（≥48px）下试着横排；实在挤不下才换两行。
            float bigPx = 64.0f;
            float subPx = bigPx * 0.55f;
            bool fitSide = false;
            for (; bigPx >= 48.0f; bigPx *= 0.94f, subPx *= 0.94f)
            {
                Font fb(L"Consolas", bigPx, FontStyleBold, UnitPixel);
                Font fs(L"Consolas", subPx, FontStyleBold, UnitPixel);
                float need = 0.0f;
                for (const auto& ro : cards)
                {
                    const float w = measureW(g, ro.big, fb) + measureW(g, ro.sub, fs) + 5.0f;
                    if (w > need) need = w;
                }
                if (need <= innerW + 2.0f)
                {
                    fitSide = true;
                    break;
                }
            }

            if (!fitSide)
            {
                bigPx = 64.0f;
                subPx = bigPx * 0.55f;
                for (int it = 0; it < 24; ++it)
                {
                    Font fb(L"Consolas", bigPx, FontStyleBold, UnitPixel);
                    Font fs(L"Consolas", subPx, FontStyleBold, UnitPixel);
                    bool ok = bigPx * 1.18f + subPx * 1.18f + 1.0f <= area.Height;
                    if (ok)
                    {
                        for (const auto& ro : cards)
                        {
                            if (measureW(g, ro.big, fb) > innerW ||
                                measureW(g, ro.sub, fs) > innerW)
                            {
                                ok = false;
                                break;
                            }
                        }
                    }
                    if (ok)
                        break;
                    bigPx *= 0.92f;
                    subPx *= 0.92f;
                    if (bigPx < 13.0f)
                        break;
                }
            }

            for (int i = 0; i < n; ++i)
            {
                const Readout& ro = cards[i];
                const RectF r(area.X + (float) i * (cw + gap), area.Y, cw, area.Height);
                fillRound(g, palette::field(), r, 4.0f);
                strokeRound(g, Color(0x30, 0x30, 0x39), r, 4.0f);
                fillRound(g, ro.bar, RectF(r.X + 7, r.Y + 12, 2.5f, r.Height - 24), 1.25f);

                const RectF box(r.X + 18.0f, r.Y, innerW, r.Height);
                chCard(g, ro.big, ro.sub, bigPx, subPx, ro.bigC, ro.subC, box, !fitSide);
            }
        }
    }

    // ---------- 控件面板 ----------
    const RectF ctlPanel(626, 148, 348, 96);
    fillRound(g, palette::panel(), ctlPanel, 5.0f);
    strokeRound(g, palette::panelLine(), ctlPanel, 5.0f);

    std::vector<ChipBox> chips;
    layoutChips(s, chips);

    Font fChip(L"Segoe UI", 10.0f, FontStyleRegular, UnitPixel);
    Font fField(L"Consolas", 12.0f, FontStyleBold, UnitPixel);

    for (const auto& c : chips)
    {
        if (c.style == 2) // 分隔符
        {
            Font fv(L"Consolas", 10.0f, FontStyleRegular, UnitPixel);
            textCenter(g, c.label, fv, palette::dim2(), c.r);
            continue;
        }

        const bool hov = (s->hoverId == c.id && c.id != 0);

        if (c.style == 1) // 数值字段：可拖动
        {
            fillRound(g, palette::field(), c.r, 3.0f);
            strokeRound(g, hov ? palette::accentDim() : Color(0x38, 0x38, 0x40), c.r, 3.0f);
            textCenter(g, c.label, fField, palette::accent(), c.r);
            continue;
        }

        // 箭头用三角形
        if (c.id == CTRL_LO_DEC || c.id == CTRL_HI_DEC || c.id == CTRL_LO_INC || c.id == CTRL_HI_INC)
        {
            fillRound(g, hov ? palette::ctlHover() : palette::ctl(), c.r, 3.0f);
            const bool left = (c.id == CTRL_LO_DEC || c.id == CTRL_HI_DEC);
            triArrow(g, hov ? palette::text() : palette::dim(), c.r, left);
            continue;
        }

        if (c.id == CTRL_KEY_ROOT || c.id == CTRL_SCALE || c.id == CTRL_ENGINE) // 下拉框：左对齐 + 箭头
        {
            fillRound(g, Color(0x33, 0xE9, 0xA1, 0x3B), c.r, 3.0f);
            strokeRound(g, hov ? palette::accent() : Color(0x88, 0xE9, 0xA1, 0x3B), c.r, 3.0f);
            textAt(g, c.label, fChip, palette::accent(),
                   RectF(c.r.X + 10, c.r.Y, c.r.Width - 28, c.r.Height), StringAlignmentNear,
                   StringAlignmentCenter);
            triCaret(g, palette::accent(),
                     RectF(c.r.X + c.r.Width - 18, c.r.Y, 12, c.r.Height));
            continue;
        }

        if (c.style == 3) // 动作按钮：一直是亮字
        {
            fillRound(g, hov ? palette::ctlHover() : palette::ctl(), c.r, 3.0f);
            strokeRound(g, Color(0x3C, 0x3C, 0x45), c.r, 3.0f);
            textCenter(g, c.label, fChip, hov ? palette::accent() : palette::text(), c.r);
            continue;
        }

        if (c.active)
        {
            fillRound(g, Color(0x33, 0xE9, 0xA1, 0x3B), c.r, 3.0f);
            strokeRound(g, Color(0x88, 0xE9, 0xA1, 0x3B), c.r, 3.0f);
            textCenter(g, c.label, fChip, palette::accent(), c.r);
        }
        else
        {
            fillRound(g, hov ? palette::ctlHover() : palette::ctl(), c.r, 3.0f);
            textCenter(g, c.label, fChip, hov ? palette::text() : palette::dim(), c.r);
        }
    }

    {
        const int span = s->hi - s->lo;
        wchar_t txt[32];
        if (span % 12 == 0)
            _snwprintf_s(txt, 32, _TRUNCATE, L"%d Oct", span / 12);
        else
            _snwprintf_s(txt, 32, _TRUNCATE, L"%.1f Oct", (double) span / 12.0);
        Font fHint(L"Consolas", 9.5f, FontStyleRegular, UnitPixel);
        textAt(g, txt, fHint, palette::dim(), RectF(834, ROW3_Y, 132, CHIP_H),
               StringAlignmentFar, StringAlignmentCenter);
    }

    // ---------- 下拉列表（最后画，盖住其它元素） ----------
    if (s->dropdown != 0)
    {
        std::vector<DropItem> items;
        RectF box;
        layoutDropdown(s, items, box);
        if (!items.empty())
        {
            fillRound(g, Color(0x2A, 0x2A, 0x30), box, 5.0f);
            strokeRound(g, palette::panelLine(), box, 5.0f);
            Font fItem(L"Segoe UI", 9.0f, FontStyleRegular, UnitPixel);
            for (const auto& it : items)
            {
                if (it.sel)
                {
                    fillRound(g, Color(0x33, 0xE9, 0xA1, 0x3B),
                              RectF(it.r.X + 2, it.r.Y + 0.5f, it.r.Width - 4, it.r.Height - 1), 2.5f);
                    fillRound(g, palette::accent(),
                              RectF(it.r.X + 2, it.r.Y + 3.0f, 1.8f, it.r.Height - 6), 0.9f);
                }
                textAt(g, it.label, fItem, it.sel ? palette::accent() : palette::text(),
                       RectF(it.r.X + 8, it.r.Y, it.r.Width - 10, it.r.Height),
                       StringAlignmentNear, StringAlignmentCenter);
            }
        }
    }

    // ---------- 一闪而过的提示（Save / Reset 的反馈） ----------
    if (!s->toast.empty())
    {
        Font fTip(L"Segoe UI", 9.5f, FontStyleRegular, UnitPixel);
        const float tw = measureW(g, s->toast, fTip) + 20.0f;
        const RectF tr(DW - 8.0f - tw, 5, tw, 15);
        fillRound(g, Color(0x2F, 0x2F, 0x36), tr, 7.5f);
        strokeRound(g, Color(0x4A, 0x4A, 0x54), tr, 7.5f);
        textAt(g, s->toast, fTip, palette::accent(), tr, StringAlignmentCenter,
               StringAlignmentCenter);
    }

    Graphics gd(hdc);
    gd.DrawImage(&buf, 0, 0);
}

// ---------------------------------------------------------------- user defaults

// 用户级默认值（跨工程）。存在 %LOCALAPPDATA%\ChordMonitor\defaults.txt
// 存的是「界面怎么显示」，不存调式：Key / Scale 属于具体工程，跟着插件 state 走。
struct UserDefaults
{
    int engine = th::ENGINE_WEIGHTED;
    bool beginner = false;
    bool showArabic = true;
    bool showRoman = true;
    bool showAbsolute = true;
    int lo = DEF_LO;
    int hi = DEF_HI;
};

static std::wstring defaultsPath()
{
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH))
        return std::wstring();
    return std::wstring(base) + L"\\ChordMonitor\\defaults.txt";
}

static void saveDefaults(const Plugin* s)
{
    const std::wstring path = defaultsPath();
    if (path.empty())
        return;
    const size_t cut = path.find_last_of(L'\\');
    if (cut != std::wstring::npos)
        CreateDirectoryW(path.substr(0, cut).c_str(), nullptr);

    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"w") != 0 || !f)
        return;
    std::fprintf(f, "# ChordMonitor defaults -- key/scale are per project, not stored here\n");
    std::fprintf(f, "engine=%d\n", s->engine);
    std::fprintf(f, "beginner=%d\n", s->beginner ? 1 : 0);
    std::fprintf(f, "arabic=%d\n", s->showArabic ? 1 : 0);
    std::fprintf(f, "roman=%d\n", s->showRoman ? 1 : 0);
    std::fprintf(f, "absolute=%d\n", s->showAbsolute ? 1 : 0);
    std::fprintf(f, "range=%d,%d\n", s->lo, s->hi);
    std::fclose(f);

    paintLog("defaults saved engine=%d beginner=%d ar=%d rm=%d ab=%d rng=%d,%d", s->engine,
             s->beginner ? 1 : 0, s->showArabic ? 1 : 0, s->showRoman ? 1 : 0,
             s->showAbsolute ? 1 : 0, s->lo, s->hi);
}

// 逐行读，认得的键才覆盖；文件里没写的键保留出厂值（老版本只有 rng= 也照样能读）
static bool loadDefaults(UserDefaults& d)
{
    const std::wstring path = defaultsPath();
    if (path.empty())
        return false;
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f)
        return false;

    bool any = false;
    char line[256];
    while (std::fgets(line, sizeof line, f))
    {
        int a = 0, b = 0;
        if (std::sscanf(line, " range=%d,%d", &a, &b) == 2 ||
            std::sscanf(line, " rng=%d,%d", &a, &b) == 2)
        {
            if (b - a >= RANGE_SPAN_MIN && a >= RANGE_LO_LIMIT && b <= RANGE_HI_LIMIT)
            {
                d.lo = a;
                d.hi = b;
                any = true;
            }
        }
        else if (std::sscanf(line, " engine=%d", &a) == 1)
        {
            d.engine = a < 0 ? 0 : (a >= th::ENGINE_COUNT ? th::ENGINE_COUNT - 1 : a);
            any = true;
        }
        else if (std::sscanf(line, " beginner=%d", &a) == 1)
        {
            d.beginner = a != 0;
            any = true;
        }
        else if (std::sscanf(line, " arabic=%d", &a) == 1)
        {
            d.showArabic = a != 0;
            any = true;
        }
        else if (std::sscanf(line, " roman=%d", &a) == 1)
        {
            d.showRoman = a != 0;
            any = true;
        }
        else if (std::sscanf(line, " absolute=%d", &a) == 1)
        {
            d.showAbsolute = a != 0;
            any = true;
        }
    }
    std::fclose(f);
    return any;
}

// 把默认值套到实例上（调式与音阶不动）
static void applyDefaults(Plugin* s, const UserDefaults& d)
{
    s->engine = d.engine;
    s->beginner = d.beginner;
    s->showArabic = d.showArabic;
    s->showRoman = d.showRoman;
    s->showAbsolute = d.showAbsolute;
    s->lo = d.lo;
    s->hi = d.hi;
    clampRange(s);
}

// ---------------------------------------------------------------- window

static LRESULT CALLBACK containerProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    auto* s = reinterpret_cast<Plugin*>(GetWindowLongPtrW(h, GWLP_USERDATA));

    switch (msg)
    {
    case WM_CREATE:
    {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR) cs->lpCreateParams);
        SetTimer(h, 1, 33, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (s)
        {
            bool repaint = s->dirty.exchange(false);
            if (s->toastUntil)
            {
                if (GetTickCount64() >= s->toastUntil)
                {
                    s->toast.clear();
                    s->toastUntil = 0;
                }
                repaint = true; // 提示还在（或刚到期要擦掉）都得重画
            }
            if (repaint)
                InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_SIZE:
        if (s)
        {
            RECT rc{};
            GetClientRect(h, &rc);
            if (rc.right > 0)
            {
                s->width = (uint32_t) rc.right;
                s->height = (uint32_t) rc.bottom;
            }
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(h, &ps);
        RECT rc{};
        GetClientRect(h, &rc);
        if (s && rc.right > 0 && rc.bottom > 0)
            paint(s, hdc, rc.right, rc.bottom);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDOWN:
    {
        if (!s)
            return 0;
        RECT rc{};
        GetClientRect(h, &rc);
        const View view = viewOf(rc.right, rc.bottom);
        const float ptX = ((float) (short) LOWORD(l) - view.ox) / view.scale;
        const float ptY = (float) (short) HIWORD(l) / view.scale;
        const PointF pt(ptX, ptY);

        if (s->dropdown != 0)
        {
            std::vector<DropItem> items;
            RectF box;
            layoutDropdown(s, items, box);
            for (const auto& it : items)
            {
                if (!it.r.Contains(pt))
                    continue;
                if (s->dropdown == 1)
                    s->keyRoot = it.idx;
                else if (s->dropdown == 2)
                    s->scaleIdx = it.idx;
                else
                    s->engine = it.idx;
                s->dropdown = 0;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            // 点在列表外就收起
            s->dropdown = 0;
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }

        std::vector<KeyBox> boxes;
        layoutKeys(s, boxes);
        for (auto it = boxes.rbegin(); it != boxes.rend(); ++it)
        {
            if (!it->r.Contains(pt))
                continue;
            s->mouseKey = it->midi;
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }

        std::vector<ChipBox> chips;
        layoutChips(s, chips);
        for (const auto& c : chips)
        {
            if (!c.r.Contains(pt))
                continue;

            switch (c.id)
            {
            case CTRL_LO_DEC:
                s->lo -= 1;
                clampRange(s);
                break;
            case CTRL_LO_INC:
                s->lo += 1;
                clampRange(s);
                break;
            case CTRL_HI_DEC:
                s->hi -= 1;
                clampRange(s);
                break;
            case CTRL_HI_INC:
                s->hi += 1;
                clampRange(s);
                break;
            case CTRL_LO_VAL: // 左边界：按住左右拖
                s->dragEdge = 1;
                s->dragX0 = ptX;
                s->dragVal0 = s->lo;
                SetCapture(h);
                break;
            case CTRL_HI_VAL:
                s->dragEdge = 2;
                s->dragX0 = ptX;
                s->dragVal0 = s->hi;
                SetCapture(h);
                break;
            case CTRL_SAVE_DEFAULT:
                saveDefaults(s);
                s->toast = L"Saved";
                s->toastUntil = GetTickCount64() + 1500;
                break;
            case CTRL_RESTORE_DEFAULT:
            {
                UserDefaults d;
                loadDefaults(d);
                applyDefaults(s, d);
                s->toast = L"Defaults restored";
                s->toastUntil = GetTickCount64() + 1500;
                break;
            }
            case CTRL_KEY_ROOT:
                s->dropdown = (s->dropdown == 1) ? 0 : 1;
                break;
            case CTRL_SCALE:
                s->dropdown = (s->dropdown == 2) ? 0 : 2;
                break;
            case CTRL_ENGINE:
                s->dropdown = (s->dropdown == 3) ? 0 : 3;
                break;
            case CTRL_BEGINNER:
                s->beginner = !s->beginner;
                break;
            case CTRL_SHOW_ARABIC:
                s->showArabic = !s->showArabic;
                break;
            case CTRL_SHOW_ROMAN:
                s->showRoman = !s->showRoman;
                break;
            case CTRL_SHOW_ABSOLUTE:
                s->showAbsolute = !s->showAbsolute;
                break;
            default:
                break;
            }
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (s)
        {
            s->mouseKey = -1;
            s->dragEdge = 0;
            ReleaseCapture();
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (s && s->dragEdge)
        {
            RECT rc{};
            GetClientRect(h, &rc);
            const View view = viewOf(rc.right, rc.bottom);
            const float ptX = ((float) (short) LOWORD(l) - view.ox) / view.scale;
            // 往左拖降低音高、往右拖升高音高；5 个像素一个半音
            const int dv = (int) ((ptX - s->dragX0) / 5.0f);
            if (s->dragEdge == 1)
                s->lo = s->dragVal0 + dv;
            else
                s->hi = s->dragVal0 + dv;
            clampRange(s);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        if (s) // 悬停反馈
        {
            TRACKMOUSEEVENT tme{sizeof(TRACKMOUSEEVENT), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            RECT rc{};
            GetClientRect(h, &rc);
            const View view = viewOf(rc.right, rc.bottom);
            const PointF pt(((float) (short) LOWORD(l) - view.ox) / view.scale,
                            (float) (short) HIWORD(l) / view.scale);
            int hv = 0;
            std::vector<ChipBox> chips;
            layoutChips(s, chips);
            for (const auto& c : chips)
            {
                if (c.id != 0 && c.r.Contains(pt))
                {
                    hv = c.id;
                    break;
                }
            }
            if (hv != s->hoverId)
            {
                s->hoverId = hv;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (s)
        {
            POINT sp{(short) LOWORD(l), (short) HIWORD(l)};
            ScreenToClient(h, &sp);
            RECT rc{};
            GetClientRect(h, &rc);
            const View view = viewOf(rc.right, rc.bottom);
            const float ptX = ((float) sp.x - view.ox) / view.scale;
            const float ptY = (float) sp.y / view.scale;
            const int dz = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 1 : -1;

            if (ptY >= ROW3_Y && ptY <= ROW3_Y + CHIP_H)
            {
                if (ptX >= 634.0f && ptX <= 724.0f)
                {
                    s->lo += dz;
                    clampRange(s);
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (ptX >= 738.0f && ptX <= 828.0f)
                {
                    s->hi += dz;
                    clampRange(s);
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (s)
        {
            s->hoverId = 0;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
    {
        if (s && LOWORD(l) == HTCLIENT)
        {
            POINT sp{};
            GetCursorPos(&sp);
            ScreenToClient(h, &sp);
            RECT rc{};
            GetClientRect(h, &rc);
            const View view = viewOf(rc.right, rc.bottom);
            const float ptX = ((float) sp.x - view.ox) / view.scale;
            const float ptY = (float) sp.y / view.scale;
            const bool onEdge = ptY >= ROW3_Y && ptY <= ROW3_Y + CHIP_H &&
                                ((ptX >= 634.0f && ptX <= 724.0f) ||
                                 (ptX >= 738.0f && ptX <= 828.0f));
            SetCursor(LoadCursorW(nullptr, onEdge ? IDC_SIZEWE : IDC_ARROW));
            return TRUE;
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(h, msg, w, l);
}

static void ensureClass()
{
    static bool done = false;
    if (done)
        return;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = containerProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kContainerClass;
    wc.hbrBackground = nullptr;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassExW(&wc);
    done = true;
}

// ---------------------------------------------------------------- gui ext

static bool CLAP_ABI gui_isApiSupported(const clap_plugin_t*, const char* api, bool isFloating)
{
    return !isFloating && api && std::strcmp(api, CLAP_WINDOW_API_WIN32) == 0;
}

static bool CLAP_ABI gui_getPreferredApi(const clap_plugin_t*, const char** api,
                                         bool* isFloating)
{
    if (!api)
        return false;
    *api = CLAP_WINDOW_API_WIN32;
    if (isFloating)
        *isFloating = false;
    return true;
}

static bool CLAP_ABI gui_create(const clap_plugin_t*, const char* api, bool floating)
{
    if (floating || !api || std::strcmp(api, CLAP_WINDOW_API_WIN32) != 0)
        return false;
    ensureGdiplus();
    ensureClass();
    return true;
}

static void CLAP_ABI gui_destroy(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (s->container)
    {
        KillTimer(s->container, 1);
        DestroyWindow(s->container);
        s->container = nullptr;
    }
}

static bool CLAP_ABI gui_setScale(const clap_plugin_t*, double) { return true; }

static bool CLAP_ABI gui_getSize(const clap_plugin_t* p, uint32_t* w, uint32_t* h)
{
    Plugin* s = S(p);
    *w = s->width;
    *h = s->height;
    return true;
}

static bool CLAP_ABI gui_canResize(const clap_plugin_t*) { return true; }

static bool CLAP_ABI gui_getResizeHints(const clap_plugin_t*, clap_gui_resize_hints_t* hints)
{
    hints->can_resize_horizontally = true;
    hints->can_resize_vertically = true;
    hints->preserve_aspect_ratio = false;
    hints->aspect_ratio_width = 0;
    hints->aspect_ratio_height = 0;
    return true;
}

static bool CLAP_ABI gui_adjustSize(const clap_plugin_t*, uint32_t* w, uint32_t* h)
{
    if (*w < 640)
        *w = 640;
    if (*h < 150)
        *h = 150;
    return true;
}

static bool CLAP_ABI gui_setSize(const clap_plugin_t* p, uint32_t w, uint32_t h)
{
    Plugin* s = S(p);
    s->width = w;
    s->height = h;
    if (s->container)
        SetWindowPos(s->container, nullptr, 0, 0, (int) w, (int) h, SWP_NOMOVE | SWP_NOZORDER);
    return true;
}

static bool CLAP_ABI gui_setParent(const clap_plugin_t* p, const clap_window_t* window)
{
    Plugin* s = S(p);
    if (!window || !window->win32)
        return false;

    ensureGdiplus();

    s->container = CreateWindowExW(
        0, kContainerClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
        0, (int) s->width, (int) s->height, (HWND) window->win32, nullptr,
        GetModuleHandleW(nullptr), s);
    return s->container != nullptr;
}

static bool CLAP_ABI gui_setTransient(const clap_plugin_t*, const clap_window_t*) { return true; }
static void CLAP_ABI gui_suggestTitle(const clap_plugin_t*, const char*) {}

static bool CLAP_ABI gui_show(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (!s->container)
        return false;
    ShowWindow(s->container, SW_SHOW);
    InvalidateRect(s->container, nullptr, FALSE);
    return true;
}

static bool CLAP_ABI gui_hide(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (!s->container)
        return false;
    ShowWindow(s->container, SW_HIDE);
    return true;
}

static const clap_plugin_gui_t g_gui = {
    gui_isApiSupported, gui_getPreferredApi,  gui_create,      gui_destroy,   gui_setScale,
    gui_getSize,        gui_canResize,          gui_getResizeHints, gui_adjustSize, gui_setSize,
    gui_setParent,      gui_setTransient,       gui_suggestTitle, gui_show,      gui_hide,
};

// ---------------------------------------------------------------- note ports

static uint32_t CLAP_ABI np_count(const clap_plugin_t*, bool) { return 1; }

static bool CLAP_ABI np_get(const clap_plugin_t*, uint32_t index, bool isInput,
                            clap_note_port_info_t* info)
{
    if (index != 0)
        return false;
    info->id = isInput ? 0 : 1;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf(info->name, sizeof(info->name), "%s", isInput ? "Notes In" : "Notes Out");
    return true;
}

static const clap_plugin_note_ports_t g_notePorts = {np_count, np_get};

// ---------------------------------------------------------------- audio ports

// 虽然是 note-effect，但声明一路立体声直通：部分宿主（含 Bitwig）没有音频端口的插件
// 不会被排进处理图，process() 根本不会被调用，音符自然收不到。
static uint32_t CLAP_ABI ap_count(const clap_plugin_t*, bool) { return 1; }

static bool CLAP_ABI ap_get(const clap_plugin_t*, uint32_t index, bool isInput,
                            clap_audio_port_info_t* info)
{
    if (index != 0)
        return false;
    info->id = isInput ? 0 : 1;
    info->channel_count = 2;
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    std::snprintf(info->name, sizeof(info->name), "%s", isInput ? "Input" : "Output");
    return true;
}

static const clap_plugin_audio_ports_t g_audioPorts = {ap_count, ap_get};

// ---------------------------------------------------------------- plugin core

static void evLog(const char* fmt, ...); // 定义见下方

static bool CLAP_ABI p_init(const clap_plugin_t*)
{
    evLog("lifecycle init");
    return true;
}

static void CLAP_ABI p_destroy(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (!s)
        return;
    if (s->container)
    {
        KillTimer(s->container, 1);
        DestroyWindow(s->container);
        s->container = nullptr;
    }
    delete s;
}

static bool CLAP_ABI p_activate(const clap_plugin_t*, double sr, uint32_t minF, uint32_t maxF)
{
    evLog("lifecycle activate sr=%.0f min=%u max=%u", sr, minF, maxF);
    return true;
}
static void CLAP_ABI p_deactivate(const clap_plugin_t*) { evLog("lifecycle deactivate"); }
static bool CLAP_ABI p_startProcessing(const clap_plugin_t*)
{
    evLog("lifecycle start_processing");
    return true;
}
static void CLAP_ABI p_stopProcessing(const clap_plugin_t*) { evLog("lifecycle stop_processing"); }

static void CLAP_ABI p_reset(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    {
        std::lock_guard<std::mutex> lk(s->mtx);
        s->keys.clear();
    }
    s->dirty = true;
}

// 诊断日志：确认 Bitwig 到底有没有把 process() 和音符事件送进来
static void evLog(const char* fmt, ...)
{
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH))
        return;
    const std::wstring dir = std::wstring(base) + L"\\ChordMonitor";
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\events.log";
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a") != 0 || !f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static clap_process_status CLAP_ABI p_process(const clap_plugin_t* p, const clap_process_t* proc)
{
    Plugin* s = S(p);
    if (!proc)
        return CLAP_PROCESS_CONTINUE;

    // 心跳放在最前面：只要宿主调用了 process()，哪怕事件/音频都是空的也会留痕
    static uint64_t calls = 0;
    static uint64_t lastBeat = 0;
    ++calls;
    if (calls <= 3 || calls - lastBeat >= 200)
    {
        lastBeat = calls;
        evLog("alive calls=%llu frames=%u ain=%u aout=%u in_ev=%d out_ev=%d",
              (unsigned long long) calls, proc->frames_count, proc->audio_inputs_count,
              proc->audio_outputs_count, proc->in_events ? 1 : 0, proc->out_events ? 1 : 0);
    }

    // 音频直通
    if (proc->audio_outputs_count > 0 && proc->audio_outputs)
    {
        const clap_audio_buffer_t& out = proc->audio_outputs[0];
        const bool hasIn = proc->audio_inputs_count > 0 && proc->audio_inputs;
        for (uint32_t c = 0; c < out.channel_count; ++c)
        {
            float* dst = out.data32 ? out.data32[c] : nullptr;
            if (!dst)
                continue;
            const float* src = hasIn && proc->audio_inputs[0].data32
                                   ? proc->audio_inputs[0].data32[c]
                                   : nullptr;
            if (src && src != dst)
                std::memcpy(dst, src, sizeof(float) * proc->frames_count);
            else if (!src)
                std::memset(dst, 0, sizeof(float) * proc->frames_count);
        }
    }

    if (!proc->in_events)
        return CLAP_PROCESS_CONTINUE;

    const clap_input_events_t* in = proc->in_events;
    const clap_output_events_t* out = proc->out_events;
    const uint32_t n = in->size(in);

    for (uint32_t i = 0; i < n; ++i)
    {
        const clap_event_header_t* h = in->get(in, i);
        if (!h)
            continue;

        if (calls <= 3) // 前几帧把所有事件类型打出来，便于判断宿主用的是哪种通道
            evLog("ev type=%u space=%u size=%u", h->type, h->space_id, h->size);

        if (h->space_id != CLAP_CORE_EVENT_SPACE_ID)
        {
            if (out) out->try_push(out, h);
            continue;
        }

        if (h->type == CLAP_EVENT_NOTE_ON)
        {
            const auto* e = reinterpret_cast<const clap_event_note_t*>(h);
            s->setKey(e->key, e->velocity > 0.0);
            s->dirty = true;
            evLog("note_on key=%d vel=%.3f port=%d ch=%d", (int) e->key, e->velocity,
                  (int) e->port_index, (int) e->channel);
        }
        else if (h->type == CLAP_EVENT_NOTE_OFF || h->type == CLAP_EVENT_NOTE_CHOKE)
        {
            const auto* e = reinterpret_cast<const clap_event_note_t*>(h);
            s->setKey(e->key, false);
            s->dirty = true;
            evLog("note_off key=%d", (int) e->key);
        }
        else if (h->type == CLAP_EVENT_MIDI)
        {
            // 宿主可能按 MIDI 方言发送，而不是 NOTE_ON
            const auto* e = reinterpret_cast<const clap_event_midi_t*>(h);
            const uint8_t st = e->data[0] & 0xF0;
            if (st == 0x90 && e->data[2] > 0)
            {
                s->setKey(e->data[1], true);
                s->dirty = true;
                evLog("midi note_on key=%d", (int) e->data[1]);
            }
            else if (st == 0x80 || (st == 0x90 && e->data[2] == 0))
            {
                s->setKey(e->data[1], false);
                s->dirty = true;
                evLog("midi note_off key=%d", (int) e->data[1]);
            }
        }

        // 作为 note effect，输入必须原样转发，否则会把音符吞掉
        if (out) out->try_push(out, h);
    }

    return CLAP_PROCESS_CONTINUE;
}

// ---------------------------------------------------------------- state

// 插件有一堆纯界面状态（调式/音阶/新手模式/音域），Bitwig 存项目时会要求保存。
// 不实现 clap.state 就会弹「Plug-in does not support saving its state」。
static bool CLAP_ABI state_save(const clap_plugin_t* p, const clap_ostream_t* stream)
{
    const Plugin* s = S(p);
    if (!stream || !stream->write)
        return false;

    char buf[192];
    const int n = _snprintf_s(buf, sizeof(buf), _TRUNCATE,
                              "CM2 key=%d scale=%d kid=%d ar=%d rm=%d ab=%d r0=%d r1=%d eng=%d\n",
                              s->keyRoot, s->scaleIdx, s->beginner ? 1 : 0,
                              s->showArabic ? 1 : 0, s->showRoman ? 1 : 0, s->showAbsolute ? 1 : 0,
                              s->lo, s->hi, s->engine);
    if (n <= 0)
        return false;

    int64_t sent = 0;
    while (sent < (int64_t) n)
    {
        const int64_t w = stream->write(stream, buf + sent, (uint64_t) ((int64_t) n - sent));
        if (w <= 0)
            return false;
        sent += w;
    }
    return true;
}

static int stateInt(const std::string& t, const char* key, int fallback)
{
    const std::string k = std::string(key) + "=";
    const size_t pos = t.find(k);
    if (pos == std::string::npos)
        return fallback;
    return std::atoi(t.c_str() + pos + k.size());
}

static int stateClamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool CLAP_ABI state_load(const clap_plugin_t* p, const clap_istream_t* stream)
{
    Plugin* s = S(p);
    if (!stream || !stream->read)
        return false;

    std::string all;
    char buf[128];
    for (;;)
    {
        const int64_t r = stream->read(stream, buf, sizeof(buf));
        if (r < 0)
            return false;
        if (r == 0)
            break;
        all.append(buf, (size_t) r);
        if (all.size() > 4096)
            break;
    }

    const bool v1 = all.rfind("CM1", 0) == 0;
    if (!v1 && all.rfind("CM2", 0) != 0) // 不是本插件的格式，保留当前设置
        return false;

    s->keyRoot = stateClamp(stateInt(all, "key", s->keyRoot), 0, 11);
    s->scaleIdx = stateClamp(stateInt(all, "scale", s->scaleIdx), 0, th::SCALE_COUNT - 1);
    s->engine = stateClamp(stateInt(all, "eng", s->engine), 0, th::ENGINE_COUNT - 1);
    s->beginner = stateInt(all, "kid", 0) != 0;
    s->showArabic = stateInt(all, "ar", 1) != 0;
    s->showRoman = stateInt(all, "rm", 1) != 0;
    s->showAbsolute = stateInt(all, "ab", 1) != 0;
    if (v1)
    {
        // 旧格式存的是「起始八度 + 八度数」，换算成首尾音高
        const int oct = stateClamp(stateInt(all, "oct", 3), 0, 8);
        const int cnt = stateClamp(stateInt(all, "cnt", 3), 1, 5);
        s->lo = (oct + 1) * 12;
        s->hi = s->lo + cnt * 12;
    }
    else
    {
        s->lo = stateInt(all, "r0", s->lo);
        s->hi = stateInt(all, "r1", s->hi);
    }
    clampRange(s);
    s->dirty = true;
    return true;
}

static const clap_plugin_state_t g_state = {state_save, state_load};

static const void* CLAP_ABI p_getExtension(const clap_plugin_t*, const char* id)
{
    evLog("get_extension %s", id ? id : "(null)");
    if (!id)
        return nullptr;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0)
        return &g_gui;
    if (std::strcmp(id, CLAP_EXT_NOTE_PORTS) == 0)
        return &g_notePorts;
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0)
        return &g_audioPorts;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &g_state;
    return nullptr;
}

static void CLAP_ABI p_onMainThread(const clap_plugin_t*) {}

// ---------------------------------------------------------------- factory

static const char* const kFeatures[] = {"note-effect", nullptr};

static const clap_plugin_descriptor_t kDesc = {
    CLAP_VERSION_INIT,
    "com.chordmonitor.monitor",
    "Chord Monitor",
    "chord-monitor",
    "",
    "",
    "",
    "1.1.0",
    "和弦探测与钢琴可视化",
    kFeatures,
};

static const clap_plugin_t* CLAP_ABI createPlugin(const clap_plugin_factory_t*,
                                                  const clap_host_t* host, const char* id)
{
    if (!id || std::strcmp(id, kDesc.id) != 0)
        return nullptr;

    evLog("factory create_plugin %s", id);
    auto* s = new Plugin();
    {
        // 新实例套用户默认；没有存档就保留出厂值
        UserDefaults d;
        loadDefaults(d);
        applyDefaults(s, d);
    }
    s->host = const_cast<clap_host_t*>(host);
    s->clap.desc = &kDesc;
    s->clap.plugin_data = s;
    s->clap.init = p_init;
    s->clap.destroy = p_destroy;
    s->clap.activate = p_activate;
    s->clap.deactivate = p_deactivate;
    s->clap.start_processing = p_startProcessing;
    s->clap.stop_processing = p_stopProcessing;
    s->clap.reset = p_reset;
    s->clap.process = p_process;
    s->clap.get_extension = p_getExtension;
    s->clap.on_main_thread = p_onMainThread;
    return &s->clap;
}

static uint32_t CLAP_ABI factoryCount(const clap_plugin_factory_t*) { return 1; }

static const clap_plugin_descriptor_t* CLAP_ABI factoryDesc(const clap_plugin_factory_t*,
                                                            uint32_t index)
{
    return index == 0 ? &kDesc : nullptr;
}

static const clap_plugin_factory_t kFactory = {factoryCount, factoryDesc, createPlugin};

// ---------------------------------------------------------------- entry

static bool CLAP_ABI entryInit(const char*) { return true; }
static void CLAP_ABI entryDeinit() {}

static const void* CLAP_ABI entryFactory(const char* id)
{
    if (std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) == 0)
        return &kFactory;
    return nullptr;
}

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT, entryInit, entryDeinit, entryFactory,
};
