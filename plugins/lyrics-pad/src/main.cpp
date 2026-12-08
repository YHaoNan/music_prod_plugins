// LyricsPad —— 极简 CLAP 插件：记录并显示歌词
//
// 设计取向：能用就行。不做排版，正文直接交给系统原生多行 EDIT 控件，换来三件
// 免费的东西：中文 IME 组合输入、光标/选区、复制粘贴与撤销。字号只能用状态条
// 上的一对按钮调，不做字体族选择。
// 逐字改动会 read 回内存（内存里的正文永远是最新的），但通知宿主变脏走防抖：
// 连续敲字只算一次，停手 400ms 后才 mark_dirty 一次。

#include <windows.h>
#include <imm.h>
#include <uxtheme.h>
#include <clap/clap.h>
#include <clap/ext/draft/flush-events.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "pad_layout.h"

// ---------------------------------------------------------------- 常量

static const wchar_t* kClassName = L"LyricsPadContainer";
static const int ID_EDIT = 1001;

static const uint32_t DW = 560; // 默认尺寸
static const uint32_t DH = 340;

static const int PAD = 8;             // 正文四周留白
static const int BAR_H = PAD_BAR_H;   // 底部状态条高度
static const int BAR_GAP = 4;         // 正文与状态条之间的距离

static const int FONT_DEFAULT = 16;
static const int FONT_MIN = PAD_FONT_MIN;
static const int FONT_MAX = PAD_FONT_MAX;

static const UINT_PTR TIMER_DIRTY = 1;
static const UINT DIRTY_DELAY_MS = 400; // 停手多久后算"最后一次变动"

static const COLORREF COL_BG = RGB(0x1B, 0x1B, 0x1E);
static const COLORREF COL_EDIT_BG = RGB(0x20, 0x20, 0x24);
static const COLORREF COL_LINE = RGB(0x2C, 0x2C, 0x33);
static const COLORREF COL_BTN = RGB(0x32, 0x32, 0x3B);
static const COLORREF COL_TEXT = RGB(0xE6, 0xE6, 0xEC);
static const COLORREF COL_DIM = RGB(0x84, 0x84, 0x90);
static const COLORREF COL_ACCENT = RGB(0xE9, 0xA1, 0x3B);

// ---------------------------------------------------------------- 插件状态

struct Plugin
{
    clap_plugin_t clap{};
    clap_host_t* host = nullptr;
    const clap_host_state_t* hostState = nullptr;
    const clap_host_flush_events_t* hostFlush = nullptr;
    bool extProbed = false;

    HWND container = nullptr;
    HWND edit = nullptr;

    HFONT fontBody = nullptr;
    HFONT fontBar = nullptr;
    HBRUSH brushBg = nullptr;
    HBRUSH brushLine = nullptr;
    HBRUSH brushEdit = nullptr;
    HBRUSH brushBtn = nullptr;

    uint32_t width = DW;
    uint32_t height = DH;

    int fontSize = FONT_DEFAULT; // 正文字号，px

    std::wstring text;   // 正文的镜像，state 保存时读它，不碰窗口
    bool loading = false; // set_text 期间屏蔽 EN_CHANGE，避免自己把自己标脏
    bool dirtyPending = false;  // 有改动还没通知宿主（防抖计时中）
    uint64_t dirtyCalls = 0;    // 真正调用 mark_dirty 的次数，状态条上显示，方便确认防抖生效
};

static inline Plugin* S(const clap_plugin_t* p) { return (Plugin*) p->plugin_data; }

// ---------------------------------------------------------------- utf 转换

static std::string toUtf8(const std::wstring& w)
{
    if (w.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int) w.size(), nullptr, 0, nullptr,
                                      nullptr);
    if (n <= 0)
        return std::string();
    std::string out((size_t) n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int) w.size(), &out[0], n, nullptr, nullptr);
    return out;
}

static std::wstring fromUtf8(const std::string& s)
{
    if (s.empty())
        return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int) s.size(), nullptr, 0);
    if (n <= 0)
        return std::wstring();
    std::wstring out((size_t) n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int) s.size(), &out[0], n);
    return out;
}

// ---------------------------------------------------------------- 宿主通知

// 真正打一次 mark_dirty。mark_dirty 让宿主把项目标成"已修改"，后面存盘时才会来要
// state；request_flush 属于 clap.flush-events 草稿扩展，宿主支持时顺手推一把。
static void notifyDirty(Plugin* s)
{
    if (!s->host)
        return;

    if (!s->extProbed && s->host->get_extension)
    {
        s->hostState = (const clap_host_state_t*) s->host->get_extension(s->host, CLAP_EXT_STATE);
        s->hostFlush = (const clap_host_flush_events_t*) s->host->get_extension(
            s->host, CLAP_EXT_FLUSH_EVENTS);
        s->extProbed = true;
    }

    if (s->hostState && s->hostState->mark_dirty)
    {
        s->hostState->mark_dirty(s->host);
        ++s->dirtyCalls;
    }
    if (s->hostFlush && s->hostFlush->request_flush)
        s->hostFlush->request_flush(s->host);
}

// 防抖：每次变动只是把计时器重置一下，停手 DIRTY_DELAY_MS 后才落到 mark_dirty。
// 连续敲一百个字 → 宿主只被通知一次，Bitwig 的撤销/存盘提示不会跟着每个字跳。
static void scheduleDirty(Plugin* s)
{
    if (!s->container)
    {
        notifyDirty(s); // 没有窗口（比如还没开 GUI）就没法计时，直接报
        return;
    }
    s->dirtyPending = true;
    SetTimer(s->container, TIMER_DIRTY, DIRTY_DELAY_MS, nullptr); // 同 ID 会重置计时
}

// 立刻兑现挂起的改动：存盘前、销毁前都要走一遍，免得最后那一下改动丢失
static void flushDirty(Plugin* s)
{
    if (s->container)
        KillTimer(s->container, TIMER_DIRTY);
    if (!s->dirtyPending)
        return;
    s->dirtyPending = false;
    notifyDirty(s);
}

// ---------------------------------------------------------------- 窗口

static HFONT makeFont(int px, int weight);
static void applyFontSize(Plugin* s, int px, bool markDirty);

// 状态条上 "LYRICS PAD" 的实际宽度，字号按钮就排在它后面
static int barLabelWidth(Plugin* s)
{
    static const wchar_t kLabel[] = L"LYRICS PAD";
    int w = 72;
    if (!s->container)
        return w;
    HDC dc = GetDC(s->container);
    if (!dc)
        return w;
    const HGDIOBJ old = SelectObject(dc, s->fontBar ? s->fontBar : GetStockObject(DEFAULT_GUI_FONT));
    SIZE sz{};
    if (GetTextExtentPoint32W(dc, kLabel, (int) (sizeof(kLabel) / sizeof(kLabel[0])) - 1, &sz))
        w = sz.cx;
    SelectObject(dc, old);
    ReleaseDC(s->container, dc);
    return w;
}

// 两个字号按钮的位置，绘制和点击共用一套算法，免得画在这里点在那里
static void barRects(Plugin* s, const RECT& rc, RECT& minus, RECT& plus)
{
    padBarRects(rc.bottom, barLabelWidth(s), minus, plus);
}

static void layoutChildren(Plugin* s)
{
    if (!s->container || !s->edit)
        return;

    RECT rc{};
    GetClientRect(s->container, &rc);
    const int cw = rc.right > 0 ? rc.right : (int) DW;
    const int ch = rc.bottom > 0 ? rc.bottom : (int) DH;

    int w = cw - PAD * 2;
    int h = ch - PAD - BAR_H - BAR_GAP - PAD;
    if (w < 40)
        w = 40;
    if (h < 30)
        h = 30;

    MoveWindow(s->edit, PAD, PAD, w, h, TRUE);
}

// 从控件读回正文；顺便把 \r\n 归一成 \n，state 里存的内容干净一些
static void syncFromEdit(Plugin* s)
{
    if (!s->edit)
        return;

    const int n = GetWindowTextLengthW(s->edit);
    std::wstring buf((size_t) n + 1, L'\0');
    const int got = GetWindowTextW(s->edit, &buf[0], n + 1);
    buf.resize(got > 0 ? (size_t) got : 0);

    std::wstring norm;
    norm.reserve(buf.size());
    for (size_t i = 0; i < buf.size(); ++i)
    {
        if (buf[i] == L'\r')
        {
            if (i + 1 < buf.size() && buf[i + 1] == L'\n')
                continue; // \r\n -> 留给后面的 \n
            norm.push_back(L'\n');
            continue;
        }
        norm.push_back(buf[i]);
    }
    s->text.swap(norm);
}

static void setEditText(Plugin* s, const std::wstring& t)
{
    if (!s->edit)
        return;
    s->loading = true;
    // EDIT 控件要 \r\n 才能正确断行
    std::wstring crlf;
    crlf.reserve(t.size() + 8);
    for (wchar_t c : t)
    {
        if (c == L'\n')
            crlf.push_back(L'\r');
        crlf.push_back(c);
    }
    SetWindowTextW(s->edit, crlf.c_str());
    s->loading = false;
}

static void setStatusText(Plugin* s)
{
    if (!s->container)
        return;
    RECT rc{};
    GetClientRect(s->container, &rc);
    RECT bar{0, rc.bottom - BAR_H, rc.right, rc.bottom};
    InvalidateRect(s->container, &bar, FALSE);
}

static LRESULT CALLBACK containerProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    auto* s = (Plugin*) GetWindowLongPtrW(h, GWLP_USERDATA);

    switch (msg)
    {
    case WM_CREATE:
    {
        auto* cs = (CREATESTRUCTW*) l;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR) cs->lpCreateParams);
        return 0;
    }
    case WM_SIZE:
        if (s)
        {
            RECT rc{};
            GetClientRect(h, &rc);
            s->width = (uint32_t) (rc.right > 0 ? rc.right : 0);
            s->height = (uint32_t) (rc.bottom > 0 ? rc.bottom : 0);
            layoutChildren(s);
        }
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1; // 全部在 WM_PAINT 里画，省一次闪烁
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(h, &ps);

        RECT rc{};
        GetClientRect(h, &rc);
        FillRect(dc, &rc, s && s->brushBg ? s->brushBg : (HBRUSH) GetStockObject(BLACK_BRUSH));

        if (s)
        {
            // 状态条顶部那条分隔线
            RECT line{0, rc.bottom - BAR_H, rc.right, rc.bottom - BAR_H + 1};
            FillRect(dc, &line, s->brushLine ? s->brushLine : (HBRUSH) GetStockObject(GRAY_BRUSH));

            int lines = 0;
            int chars = 0;
            for (wchar_t c : s->text)
            {
                ++chars;
                if (c == L'\n')
                    ++lines;
            }
            if (!s->text.empty())
                ++lines;

            wchar_t left[64];
            _snwprintf_s(left, _TRUNCATE, L"LYRICS PAD");
            wchar_t right[160];
            if (s->dirtyPending)
                _snwprintf_s(right, _TRUNCATE, L"%d lines   %d chars   saves %llu   \u00B7 pending",
                             lines, chars, (unsigned long long) s->dirtyCalls);
            else
                _snwprintf_s(right, _TRUNCATE, L"%d lines   %d chars   saves %llu", lines, chars,
                             (unsigned long long) s->dirtyCalls);

            const HGDIOBJ old = SelectObject(dc, s->fontBar ? s->fontBar : GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(dc, TRANSPARENT);

            RECT lr{10, rc.bottom - BAR_H + 1, rc.right / 2, rc.bottom};
            SetTextColor(dc, COL_ACCENT);
            DrawTextW(dc, left, -1, &lr, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);

            // 字号调节：[−] 16 [+]
            RECT mb, pb;
            barRects(s, rc, mb, pb);
            const HBRUSH btn = s->brushBtn ? s->brushBtn : (HBRUSH) GetStockObject(DKGRAY_BRUSH);
            FillRect(dc, &mb, btn);
            FillRect(dc, &pb, btn);

            SetTextColor(dc, COL_TEXT);
            DrawTextW(dc, L"\x2212", -1, &mb, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
            DrawTextW(dc, L"+", -1, &pb, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

            wchar_t px[16];
            _snwprintf_s(px, _TRUNCATE, L"%d", s->fontSize);
            RECT nr{mb.right, mb.top, pb.left, pb.bottom};
            SetTextColor(dc, COL_ACCENT);
            DrawTextW(dc, px, -1, &nr, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);

            RECT rr{pb.right + 12, rc.bottom - BAR_H + 1, rc.right - 10, rc.bottom};
            SetTextColor(dc, s->dirtyPending ? COL_ACCENT : COL_DIM);
            DrawTextW(dc, right, -1, &rr,
                      DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX | DT_END_ELLIPSIS);

            SelectObject(dc, old);
        }

        EndPaint(h, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    {
        HDC dc = (HDC) w;
        SetTextColor(dc, COL_TEXT);
        SetBkColor(dc, COL_EDIT_BG);
        return (LRESULT) (s && s->brushEdit ? s->brushEdit : (HBRUSH) GetStockObject(BLACK_BRUSH));
    }
    case WM_SETFOCUS:
        if (s && s->edit)
            SetFocus(s->edit);
        return 0;
    case WM_LBUTTONDOWN:
        if (s)
        {
            RECT rc{};
            GetClientRect(h, &rc);
            RECT mb{}, pb{};
            barRects(s, rc, mb, pb);
            POINT pt{(short) LOWORD(l), (short) HIWORD(l)};
            const int step = (w & MK_SHIFT) ? 4 : 1; // 按住 Shift 一步 4px，省得点二十下
            if (PtInRect(&mb, pt))
            {
                applyFontSize(s, s->fontSize - step, true);
                return 0;
            }
            if (PtInRect(&pb, pt))
            {
                applyFontSize(s, s->fontSize + step, true);
                return 0;
            }
            if (s->edit)
                SetFocus(s->edit);
        }
        return 0;
    case WM_TIMER:
        if (s && w == TIMER_DIRTY)
        {
            flushDirty(s); // 停手了，把这一串改动一次性报给宿主
            setStatusText(s);
            return 0;
        }
        break;
    case WM_COMMAND:
        if (s && LOWORD(w) == ID_EDIT && HIWORD(w) == EN_CHANGE && !s->loading)
        {
            syncFromEdit(s);    // 内存镜像立刻跟上，宿主随时来存盘都是最新的
            scheduleDirty(s);   // 但通知宿主走防抖
            setStatusText(s);
        }
        return 0;
    case WM_DESTROY:
        if (s)
            flushDirty(s); // 最后一个改动还没报就被关掉窗口的话，这里补上
        return 0;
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
    wc.lpszClassName = kClassName;
    wc.hbrBackground = nullptr;
    wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    RegisterClassExW(&wc);
    done = true;
}

static HFONT makeFont(int px, int weight)
{
    // 中英混排交给雅黑，DEFAULT_CHARSET 让系统按字符做字体链接，不会出现方框
    return CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       L"Microsoft YaHei UI");
}

// 换字号：先建新字体再换上去，最后才删旧的，避免控件还挂在已释放的字体上
static void applyFontSize(Plugin* s, int px, bool markDirty)
{
    if (px < FONT_MIN)
        px = FONT_MIN;
    if (px > FONT_MAX)
        px = FONT_MAX;
    const bool changed = px != s->fontSize;
    s->fontSize = px;

    HFONT nf = makeFont(px, FW_NORMAL);
    if (nf)
    {
        if (s->edit)
            SendMessageW(s->edit, WM_SETFONT, (WPARAM) nf, TRUE);
        if (s->fontBody)
            DeleteObject(s->fontBody);
        s->fontBody = nf;
    }

    if (changed && markDirty)
        scheduleDirty(s); // 字号也算配置，跟正文一起进 state
    setStatusText(s);
}

static void createEdit(Plugin* s)
{
    if (!s->fontBody)
        s->fontBody = makeFont(s->fontSize, FW_NORMAL);
    s->fontBar = makeFont(11, FW_NORMAL);
    s->brushBg = CreateSolidBrush(COL_BG);
    s->brushLine = CreateSolidBrush(COL_LINE);
    s->brushEdit = CreateSolidBrush(COL_EDIT_BG);
    s->brushBtn = CreateSolidBrush(COL_BTN);

    s->edit = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE | ES_AUTOVSCROLL |
            ES_WANTRETURN | ES_NOHIDESEL,
        0, 0, 10, 10, s->container, (HMENU) (INT_PTR) ID_EDIT, GetModuleHandleW(nullptr), nullptr);
    if (!s->edit)
        return;

    if (s->fontBody)
        SendMessageW(s->edit, WM_SETFONT, (WPARAM) s->fontBody, TRUE);
    SendMessageW(s->edit, EM_SETLIMITTEXT, (WPARAM) (1024 * 1024), 0);

    // 显式挂上默认输入法上下文：宿主窗口有时不带 IME，中文就打不出来
    ImmAssociateContextEx(s->edit, nullptr, IACE_DEFAULT);

    // 让滚动条跟着深色走，否则一条亮白边在深底上很扎眼
    SetWindowTheme(s->edit, L"DarkMode_Explorer", nullptr);

    setEditText(s, s->text);
    layoutChildren(s);
}

// ---------------------------------------------------------------- gui ext

static bool CLAP_ABI gui_isApiSupported(const clap_plugin_t*, const char* api, bool isFloating)
{
    return !isFloating && api && std::strcmp(api, CLAP_WINDOW_API_WIN32) == 0;
}

static bool CLAP_ABI gui_getPreferredApi(const clap_plugin_t*, const char** api, bool* isFloating)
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
    ensureClass();
    return true;
}

static void CLAP_ABI gui_destroy(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (s->container)
    {
        DestroyWindow(s->container);
        s->container = nullptr;
        s->edit = nullptr;
    }
}

static bool CLAP_ABI gui_setScale(const clap_plugin_t*, double) { return true; }

static bool CLAP_ABI gui_getSize(const clap_plugin_t* p, uint32_t* w, uint32_t* h)
{
    Plugin* s = S(p);
    if (w)
        *w = s->width;
    if (h)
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
    if (w && *w < 320)
        *w = 320;
    if (h && *h < 160)
        *h = 160;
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

    ensureClass();

    s->container =
        CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                        0, 0, (int) s->width, (int) s->height, (HWND) window->win32, nullptr,
                        GetModuleHandleW(nullptr), s);
    if (!s->container)
        return false;

    createEdit(s);
    return s->edit != nullptr;
}

static bool CLAP_ABI gui_setTransient(const clap_plugin_t*, const clap_window_t*) { return true; }
static void CLAP_ABI gui_suggestTitle(const clap_plugin_t*, const char*) {}

static bool CLAP_ABI gui_show(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (!s->container)
        return false;
    ShowWindow(s->container, SW_SHOW);
    if (s->edit)
        SetFocus(s->edit);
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
    gui_isApiSupported, gui_getPreferredApi,  gui_create,          gui_destroy,   gui_setScale,
    gui_getSize,        gui_canResize,         gui_getResizeHints, gui_adjustSize, gui_setSize,
    gui_setParent,      gui_setTransient,      gui_suggestTitle,   gui_show,      gui_hide,
};

// ---------------------------------------------------------------- audio ports

// 只是歌词便签，但照样声明一路立体声直通：没有音频端口的插件在 Bitwig 里
// 不会被排进处理图，设备面板也可能不给开 GUI。
static uint32_t CLAP_ABI ap_count(const clap_plugin_t*, bool) { return 1; }

static bool CLAP_ABI ap_get(const clap_plugin_t*, uint32_t index, bool isInput,
                            clap_audio_port_info_t* info)
{
    if (index != 0 || !info)
        return false;
    info->id = isInput ? 10 : 11;
    info->channel_count = 2;
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    std::snprintf(info->name, sizeof(info->name), "%s", isInput ? "Input" : "Output");
    return true;
}

static const clap_plugin_audio_ports_t g_audioPorts = {ap_count, ap_get};

// ---------------------------------------------------------------- 插件核心

static bool CLAP_ABI p_init(const clap_plugin_t*) { return true; }

static void CLAP_ABI p_destroy(const clap_plugin_t* p)
{
    Plugin* s = S(p);
    if (!s)
        return;
    if (s->container)
    {
        DestroyWindow(s->container);
        s->container = nullptr;
        s->edit = nullptr;
    }
    if (s->fontBody)
        DeleteObject(s->fontBody);
    if (s->fontBar)
        DeleteObject(s->fontBar);
    if (s->brushBg)
        DeleteObject(s->brushBg);
    if (s->brushLine)
        DeleteObject(s->brushLine);
    if (s->brushEdit)
        DeleteObject(s->brushEdit);
    if (s->brushBtn)
        DeleteObject(s->brushBtn);
    delete s;
}

static bool CLAP_ABI p_activate(const clap_plugin_t*, double, uint32_t, uint32_t) { return true; }
static void CLAP_ABI p_deactivate(const clap_plugin_t*) {}
static bool CLAP_ABI p_startProcessing(const clap_plugin_t*) { return true; }
static void CLAP_ABI p_stopProcessing(const clap_plugin_t*) {}
static void CLAP_ABI p_reset(const clap_plugin_t*) {}

static clap_process_status CLAP_ABI p_process(const clap_plugin_t*, const clap_process_t* proc)
{
    if (!proc)
        return CLAP_PROCESS_ERROR;

    for (uint32_t i = 0; i < proc->audio_outputs_count; ++i)
    {
        clap_audio_buffer_t& out = proc->audio_outputs[i];
        const clap_audio_buffer_t* in = i < proc->audio_inputs_count ? &proc->audio_inputs[i] : nullptr;
        for (uint32_t c = 0; c < out.channel_count; ++c)
        {
            float* dst = out.data32 ? out.data32[c] : nullptr;
            if (!dst)
                continue;
            const float* src =
                (in && in->data32 && c < in->channel_count) ? in->data32[c] : nullptr;
            if (src == dst)
                continue; // 原位处理，什么都不用做
            if (src)
                std::memcpy(dst, src, (size_t) proc->frames_count * sizeof(float));
            else
                std::memset(dst, 0, (size_t) proc->frames_count * sizeof(float));
        }
    }
    return CLAP_PROCESS_CONTINUE;
}

// ---------------------------------------------------------------- state
//
// LYR2 格式：魔数行 + 一行 "font=<px>" + 正文（UTF-8）
// LYR1 是上一版只有正文的格式，读的时候还要认，否则老工程里的歌词会丢。

static bool CLAP_ABI state_save(const clap_plugin_t* p, const clap_ostream_t* stream)
{
    Plugin* s = S(p);
    if (!stream || !stream->write)
        return false;

    // 宿主既然来要 state 了，挂起的"待报脏"就没意义了：正文镜像已经是最新的，
    // 顺手把计时器停掉，免得存完盘又标一次脏。
    if (s->container)
        KillTimer(s->container, TIMER_DIRTY);
    s->dirtyPending = false;

    std::string payload = "LYR2\n";
    char head[32];
    std::snprintf(head, sizeof(head), "font=%d\n", s->fontSize);
    payload += head;
    payload += toUtf8(s->text);

    int64_t sent = 0;
    const int64_t total = (int64_t) payload.size();
    while (sent < total)
    {
        const int64_t n = stream->write(stream, payload.data() + sent, (uint64_t) (total - sent));
        if (n <= 0)
            return false;
        sent += n;
    }
    return true;
}

static bool CLAP_ABI state_load(const clap_plugin_t* p, const clap_istream_t* stream)
{
    Plugin* s = S(p);
    if (!stream || !stream->read)
        return false;

    std::string all;
    char buf[1024];
    for (;;)
    {
        const int64_t n = stream->read(stream, buf, sizeof(buf));
        if (n < 0)
            return false;
        if (n == 0)
            break;
        all.append(buf, (size_t) n);
        if (all.size() > (size_t) (4 << 20))
            break;
    }

    const bool prevLoading = s->loading;
    s->loading = true; // 下面会动控件，别让它反过来标脏

    static const char kMagic2[] = "LYR2\n";
    static const char kMagic1[] = "LYR1\n";
    const size_t m2 = sizeof(kMagic2) - 1;
    const size_t m1 = sizeof(kMagic1) - 1;

    bool ok = false;
    if (all.rfind(kMagic2, 0) == 0)
    {
        size_t pos = m2;
        const size_t nl = all.find('\n', pos);
        std::string header = (nl == std::string::npos) ? std::string() : all.substr(pos, nl - pos);
        if (header.rfind("font=", 0) == 0)
            applyFontSize(s, std::atoi(header.c_str() + 5), false);
        s->text = (nl == std::string::npos) ? std::wstring() : fromUtf8(all.substr(nl + 1));
        ok = true;
    }
    else if (all.rfind(kMagic1, 0) == 0)
    {
        s->text = fromUtf8(all.substr(m1)); // 老格式没有字号，用当前值
        ok = true;
    }

    if (!ok)
    {
        s->loading = prevLoading; // 不是本插件的格式，保留当前内容
        return false;
    }

    setEditText(s, s->text);
    s->loading = prevLoading;

    // 宿主刚把 state 灌进来，挂起的待报脏已经过时了（内容就是宿主给的），
    // 停掉计时器，否则加载完还会莫名其妙标一次脏
    if (s->container)
        KillTimer(s->container, TIMER_DIRTY);
    s->dirtyPending = false;

    setStatusText(s);
    return true;
}

static const clap_plugin_state_t g_state = {state_save, state_load};

static const void* CLAP_ABI p_getExtension(const clap_plugin_t*, const char* id)
{
    if (!id)
        return nullptr;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0)
        return &g_gui;
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0)
        return &g_audioPorts;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &g_state;
    return nullptr;
}

static void CLAP_ABI p_onMainThread(const clap_plugin_t*) {}

// ---------------------------------------------------------------- factory

static const char* const kFeatures[] = {"audio-effect", nullptr};

static const clap_plugin_descriptor_t kDesc = {
    CLAP_VERSION_INIT,
    "com.chordmonitor.lyricspad",
    "Lyrics Pad",
    "chord-monitor",
    "",
    "",
    "",
    "1.0.0",
    "歌词便签：记录并显示歌词",
    kFeatures,
};

static const clap_plugin_t* CLAP_ABI createPlugin(const clap_plugin_factory_t*,
                                                  const clap_host_t* host, const char* id)
{
    if (!id || std::strcmp(id, kDesc.id) != 0)
        return nullptr;

    auto* s = new Plugin();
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
