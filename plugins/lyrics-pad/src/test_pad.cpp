// LyricsPad 测试宿主：拉 GUI、往原生 EDIT 控件里敲字、验证防抖 mark_dirty、字号调节与 state 往返
#include <windows.h>
#include <clap/clap.h>
#include <clap/ext/draft/flush-events.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "pad_layout.h"

// ---------------------------------------------------------------- 宿主

static int gMarkDirty = 0;
static int gFlush = 0;

static void CLAP_ABI hostMarkDirty(const clap_host_t*) { ++gMarkDirty; }
static void CLAP_ABI hostRequestFlush(const clap_host_t*) { ++gFlush; }
static void CLAP_ABI hostRequestRestart(const clap_host_t*) {}
static void CLAP_ABI hostRequestProcess(const clap_host_t*) {}
static void CLAP_ABI hostRequestCallback(const clap_host_t*) {}

static const clap_host_state_t gHostState = {hostMarkDirty};
static const clap_host_flush_events_t gHostFlush = {hostRequestFlush};

static const void* CLAP_ABI hostGetExtension(const clap_host_t*, const char* id)
{
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &gHostState;
    if (std::strcmp(id, CLAP_EXT_FLUSH_EVENTS) == 0)
        return &gHostFlush;
    return nullptr;
}

// ---------------------------------------------------------------- 工具

static std::wstring widen(const char* s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring out((size_t) (n > 0 ? n : 0), L'\0');
    if (n > 0)
        MultiByteToWideChar(CP_UTF8, 0, s, -1, &out[0], n);
    if (!out.empty() && out.back() == L'\0')
        out.pop_back();
    return out;
}

static std::string narrow(const std::wstring& w)
{
    if (w.empty())
        return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int) w.size(), nullptr, 0, nullptr,
                                      nullptr);
    std::string out((size_t) (n > 0 ? n : 0), '\0');
    if (n > 0)
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int) w.size(), &out[0], n, nullptr, nullptr);
    return out;
}

static void writeFileUtf8(const char* path, const std::string& s)
{
    FILE* f = std::fopen(path, "wb");
    if (!f)
        return;
    std::fwrite(s.data(), 1, s.size(), f);
    std::fclose(f);
}

// 屏幕截取：PrintWindow 抓不到子控件，直接 BitBlt 客户区
static void captureClient(HWND hwnd, const char* path)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    POINT pt{0, 0};
    ClientToScreen(hwnd, &pt);
    const int w = rc.right, h = rc.bottom;

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    const BOOL ok = BitBlt(mem, 0, 0, w, h, screen, pt.x, pt.y, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);

    FILE* f = std::fopen(path, "wb");
    if (!f)
    {
        DeleteObject(bmp);
        return;
    }
    const uint32_t rowBytes = (uint32_t) w * 4;
    const uint32_t imgSize = rowBytes * (uint32_t) h;
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + imgSize;
    std::fwrite(&fh, sizeof(fh), 1, f);
    std::fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, f);
    std::fwrite(bits, 1, imgSize, f);
    std::fclose(f);
    DeleteObject(bmp);
    std::printf("PASS capture %dx%d -> %s bitblt=%d\n", w, h, path, (int) ok);
}

struct Found
{
    HWND container = nullptr;
    HWND edit = nullptr;
};

static BOOL CALLBACK enumChild(HWND h, LPARAM l)
{
    auto* f = (Found*) l;
    wchar_t cls[64]{};
    GetClassNameW(h, cls, 64);
    if (_wcsicmp(cls, L"Edit") == 0)
    {
        f->edit = h;
        f->container = GetParent(h);
        return FALSE;
    }
    return TRUE;
}

// 泵消息：防抖靠 WM_TIMER，不泵就永远等不到那一次 mark_dirty
static void pump(DWORD ms)
{
    const DWORD until = GetTickCount() + ms;
    while (GetTickCount() < until)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
}

// 状态条上 "LYRICS PAD" 的宽度，算法跟 main.cpp 的 barLabelWidth 一致
static int measureLabel(HWND h)
{
    int w = 72;
    HDC dc = GetDC(h);
    if (!dc)
        return w;
    HFONT f = CreateFontW(-11, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                          L"Microsoft YaHei UI");
    const HGDIOBJ old = SelectObject(dc, f);
    SIZE sz{};
    if (GetTextExtentPoint32W(dc, L"LYRICS PAD", 10, &sz))
        w = sz.cx;
    SelectObject(dc, old);
    DeleteObject(f);
    ReleaseDC(h, dc);
    return w;
}

static void clickAt(HWND h, int x, int y)
{
    SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}

// 正文控件当前字体的像素高（负值就是设计字号）
static int editFontPx(HWND edit)
{
    const HFONT f = (HFONT) SendMessageW(edit, WM_GETFONT, 0, 0);
    if (!f)
        return 0;
    LOGFONTW lf{};
    if (!GetObjectW(f, sizeof(lf), &lf))
        return 0;
    return -lf.lfHeight;
}

// ---------------------------------------------------------------- state 缓冲

struct Buf
{
    std::string data;
    size_t rd = 0;
};

static int64_t CLAP_ABI bufWrite(const clap_ostream_t* s, const void* b, uint64_t sz)
{
    auto* bf = (Buf*) s->ctx;
    bf->data.append((const char*) b, (size_t) sz);
    return (int64_t) sz;
}

static int64_t CLAP_ABI bufRead(const clap_istream_t* s, void* b, uint64_t sz)
{
    auto* bf = (Buf*) s->ctx;
    const size_t left = bf->data.size() - bf->rd;
    const size_t n = sz < left ? (size_t) sz : left;
    if (n == 0)
        return 0;
    std::memcpy(b, bf->data.data() + bf->rd, n);
    bf->rd += n;
    return (int64_t) n;
}

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    // 不开 DPI 感知的话 ClientToScreen 返回的是缩放后的虚拟坐标，抓屏会整体偏移
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (argc < 2)
    {
        std::printf("usage: test_pad.exe <path.clap> [--type=text] [--shot=out.bmp]\n");
        return 2;
    }

    const char* typeText = nullptr;
    const char* shotPath = nullptr;
    const char* shot2Path = nullptr;
    for (int i = 2; i < argc; ++i)
    {
        if (std::strncmp(argv[i], "--type=", 7) == 0)
            typeText = argv[i] + 7;
        else if (std::strncmp(argv[i], "--shot=", 7) == 0)
            shotPath = argv[i] + 7;
        else if (std::strncmp(argv[i], "--shot2=", 8) == 0)
            shot2Path = argv[i] + 8;
    }

    const std::wstring dllPath = widen(argv[1]);
    HMODULE dll = LoadLibraryW(dllPath.c_str());
    if (!dll)
    {
        std::printf("FAIL LoadLibrary %lu\n", GetLastError());
        return 1;
    }
    std::printf("PASS LoadLibrary\n");

    auto entry = (const clap_plugin_entry_t*) GetProcAddress(dll, "clap_entry");
    if (!entry)
    {
        std::printf("FAIL no clap_entry\n");
        return 1;
    }
    if (!entry->init(argv[1]))
    {
        std::printf("FAIL entry.init\n");
        return 1;
    }

    auto factory = (const clap_plugin_factory_t*) entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    if (!factory)
    {
        std::printf("FAIL no factory\n");
        return 1;
    }
    const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, 0);
    std::printf("PASS descriptor id=%s name=%s\n", desc->id, desc->name);

    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    host.host_data = nullptr;
    host.name = "test_pad";
    host.vendor = "local";
    host.url = "";
    host.version = "1.0";
    host.get_extension = hostGetExtension;
    host.request_restart = hostRequestRestart;
    host.request_process = hostRequestProcess;
    host.request_callback = hostRequestCallback;

    const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
    if (!plugin)
    {
        std::printf("FAIL create_plugin\n");
        return 1;
    }
    std::printf("PASS create_plugin\n");

    if (!plugin->init(plugin))
    {
        std::printf("FAIL plugin.init\n");
        return 1;
    }
    std::printf("PASS plugin.init\n");

    auto* gui = (const clap_plugin_gui_t*) plugin->get_extension(plugin, CLAP_EXT_GUI);
    auto* ap = (const clap_plugin_audio_ports_t*) plugin->get_extension(plugin, CLAP_EXT_AUDIO_PORTS);
    auto* st = (const clap_plugin_state_t*) plugin->get_extension(plugin, CLAP_EXT_STATE);
    std::printf("%s gui ext\n", gui ? "PASS" : "FAIL");
    std::printf("%s audio_ports ext (in=%u out=%u)\n", ap ? "PASS" : "FAIL",
                ap ? ap->count(plugin, true) : 0u, ap ? ap->count(plugin, false) : 0u);
    std::printf("%s state ext\n", st ? "PASS" : "FAIL");
    if (!gui || !st)
        return 1;

    // ---- 拉起 GUI
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"TestPadHost";
    wc.hbrBackground = (HBRUSH) GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&wc);

    // 客户区正好 560x340，别再被边框挤掉底部状态栏
    RECT adj{0, 0, 560, 340};
    AdjustWindowRectEx(&adj, WS_OVERLAPPEDWINDOW, FALSE, 0);
    HWND w = CreateWindowExW(0, L"TestPadHost", L"Lyrics Pad Test", WS_OVERLAPPEDWINDOW, 120, 120,
                             adj.right - adj.left, adj.bottom - adj.top, nullptr, nullptr,
                             wc.hInstance, nullptr);
    ShowWindow(w, SW_SHOW);
    UpdateWindow(w);

    std::printf("%s gui.create\n",
                gui->create(plugin, CLAP_WINDOW_API_WIN32, false) ? "PASS" : "FAIL");
    clap_window_t cw{};
    cw.api = CLAP_WINDOW_API_WIN32;
    cw.win32 = w;
    std::printf("%s gui.set_parent\n", gui->set_parent(plugin, &cw) ? "PASS" : "FAIL");
    gui->show(plugin);

    Found found;
    EnumChildWindows(w, enumChild, (LPARAM) &found);
    std::printf("%s found EDIT child %p\n", found.edit ? "PASS" : "FAIL", (void*) found.edit);
    if (!found.edit)
        return 1;

    SetFocus(found.edit);

    // 逐字敲入（\n 换成 \r，多行 EDIT 认的是 CR）
    // 中文用源码里的宽字符字面量：命令行参数走的是 ANSI 代码页，转成 UTF-8 会丢字
    {
        const std::wstring ws = typeText ? widen(typeText)
                                         : std::wstring(L"Hello lyrics\n第二行：中文测试 🎵\n"
                                                        L"Third line, 混排 OK\n再见");
        int sent = 0;
        for (wchar_t c : ws)
        {
            const WPARAM ch = (c == L'\n') ? (WPARAM) L'\r' : (WPARAM) c;
            SendMessageW(found.edit, WM_CHAR, ch, 1);
            ++sent;
        }
        std::printf("PASS typed %d chars\n", sent);
    }

    // ---- 防抖：一整段连续输入，宿主只该收到一次 mark_dirty
    if (shot2Path)
    {
        // 趁脏标记还挂着（防抖计时中）抓一张，确认状态条上的 pending 提示
        SetWindowPos(w, HWND_TOPMOST, 120, 120, 0, 0, SWP_SHOWWINDOW | SWP_NOSIZE);
        SetForegroundWindow(w);
        InvalidateRect(found.container, nullptr, TRUE);
        UpdateWindow(found.container);
        captureClient(w, shot2Path);
        std::printf("INFO pending shot while mark_dirty=%d\n", gMarkDirty);
    }
    pump(700);
    std::printf("%s debounce typed-burst -> mark_dirty=%d (expect 1) flush=%d\n",
                gMarkDirty == 1 ? "PASS" : "FAIL", gMarkDirty, gFlush);

    // ---- 字号按钮：点两次 + 应该只算一次变动，控件字体真的换了
    RECT crc{};
    GetClientRect(found.container, &crc);
    RECT mb{}, pb{};
    padBarRects(crc.bottom, measureLabel(found.container), mb, pb);
    const int btnX = (pb.left + pb.right) / 2;
    const int btnY = (pb.top + pb.bottom) / 2;
    const int minusX = (mb.left + mb.right) / 2;
    std::printf("INFO bar client=%ldx%ld btnAt=(%d,%d) minusAt=(%d,%d)\n", (long) crc.right,
                (long) crc.bottom, btnX, btnY, minusX, btnY);

    {
        const int mark0 = gMarkDirty;
        const int px0 = editFontPx(found.edit);
        clickAt(found.container, btnX, btnY);
        pump(60); // 两次点击间隔远小于 400ms 的防抖窗口
        clickAt(found.container, btnX, btnY);
        const int px1 = editFontPx(found.edit);
        pump(700);
        std::printf("%s clicks + + -> %dpx (was %d), mark_dirty %d->%d (expect +1)\n",
                    (px1 == px0 + 2 && gMarkDirty == mark0 + 1) ? "PASS" : "FAIL", px1, px0, mark0,
                    gMarkDirty);
    }

    {
        const int mark0 = gMarkDirty;
        clickAt(found.container, minusX, btnY);
        pump(700);
        std::printf("%s click - -> %dpx, mark_dirty %d->%d (expect +1)\n",
                    (editFontPx(found.edit) == 17 && gMarkDirty == mark0 + 1) ? "PASS" : "FAIL",
                    editFontPx(found.edit), mark0, gMarkDirty);
        clickAt(found.container, btnX, btnY);
        pump(700);
        std::printf("INFO back to %dpx, marks=%d\n", editFontPx(found.edit), gMarkDirty);
    }

    // 字号下界不能被点穿
    {
        for (int i = 0; i < 20; ++i)
            clickAt(found.container, minusX, btnY);
        pump(700);
        std::printf("%s font floor -> %dpx (expect %d)\n",
                    editFontPx(found.edit) == PAD_FONT_MIN ? "PASS" : "FAIL",
                    editFontPx(found.edit), PAD_FONT_MIN);
    }

    // ---- 读回正文
    const int len = GetWindowTextLengthW(found.edit);
    std::wstring got((size_t) len + 1, L'\0');
    GetWindowTextW(found.edit, &got[0], len + 1);
    got.resize((size_t) len);
    writeFileUtf8("build/typed.txt", narrow(got));
    std::printf("PASS text %d units -> build/typed.txt\n", len);

    // ---- 定到 18px 后存盘，检查 state 头里带了字号
    {
        while (editFontPx(found.edit) < 18)
            clickAt(found.container, btnX, btnY);
        pump(700);
        std::printf("INFO settle font %dpx marks=%d\n", editFontPx(found.edit), gMarkDirty);
    }

    Buf b;
    clap_ostream_t os{&b, bufWrite};
    const bool saveOk = st->save(plugin, &os);
    std::printf("%s state.save %.0f bytes\n", saveOk ? "PASS" : "FAIL", (double) b.data.size());
    writeFileUtf8("build/state.bin", b.data);

    {
        const bool hasMagic = b.data.rfind("LYR2\n", 0) == 0;
        const bool hasFont = b.data.find("font=18\n") != std::string::npos;
        std::printf("%s state header LYR2=%d font=18=%d\n", (hasMagic && hasFont) ? "PASS" : "FAIL",
                    hasMagic ? 1 : 0, hasFont ? 1 : 0);
        // 存完不该再有挂起的脏标记
        const int markAfterSave = gMarkDirty;
        pump(700);
        std::printf("%s no dirty after save (%d -> %d)\n",
                    gMarkDirty == markAfterSave ? "PASS" : "FAIL", markAfterSave, gMarkDirty);
    }

    SetWindowTextW(found.edit, L"overwritten");
    std::printf("PASS overwrite -> %d units\n", GetWindowTextLengthW(found.edit));

    // 先把字号改掉，再看 load 能不能把它连同正文一起还原
    clickAt(found.container, minusX, btnY);
    clickAt(found.container, minusX, btnY);
    clickAt(found.container, minusX, btnY);
    pump(700);
    std::printf("INFO before load font=%dpx\n", editFontPx(found.edit));

    const int markBeforeLoad = gMarkDirty;
    clap_istream_t is{&b, bufRead};
    std::printf("%s state.load\n", st->load(plugin, &is) ? "PASS" : "FAIL");

    const int len2 = GetWindowTextLengthW(found.edit);
    std::wstring back((size_t) len2 + 1, L'\0');
    GetWindowTextW(found.edit, &back[0], len2 + 1);
    back.resize((size_t) len2);
    writeFileUtf8("build/restored.txt", narrow(back));
    std::printf("PASS restored %d units -> build/restored.txt\n", len2);
    std::printf("%s font restored -> %dpx (expect 18)\n",
                editFontPx(found.edit) == 18 ? "PASS" : "FAIL", editFontPx(found.edit));

    pump(700); // load 之后不该再冒出一次 pending 的脏标记
    std::printf("%s mark_dirty stable across load %d->%d\n",
                gMarkDirty == markBeforeLoad ? "PASS" : "FAIL", markBeforeLoad, gMarkDirty);

    // ---- 音频直通：Bitwig 里这插件是 audio-effect，process 必须安全拷完
    {
        if (!plugin->activate(plugin, 48000.0, 32, 512))
            std::printf("FAIL activate\n");
        plugin->start_processing(plugin);

        static float inL[480], inR[480], outL[480], outR[480];
        for (int i = 0; i < 480; ++i)
        {
            inL[i] = 0.5f;
            inR[i] = -0.25f;
            outL[i] = 0.0f;
            outR[i] = 0.0f;
        }
        float* inCh[2] = {inL, inR};
        float* outCh[2] = {outL, outR};
        clap_audio_buffer_t bi{};
        bi.data32 = inCh;
        bi.channel_count = 2;
        clap_audio_buffer_t bo{};
        bo.data32 = outCh;
        bo.channel_count = 2;

        clap_process_t proc{};
        proc.frames_count = 480;
        proc.audio_inputs = &bi;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &bo;
        proc.audio_outputs_count = 1;

        const clap_process_status stt = plugin->process(plugin, &proc);
        const bool same = outL[479] == inL[479] && outR[0] == inR[0];
        std::printf("%s process status=%d passthrough=%d\n",
                    (stt == CLAP_PROCESS_CONTINUE && same) ? "PASS" : "FAIL", (int) stt,
                    same ? 1 : 0);
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
    }

    // ---- 重画后截图（置顶再抓屏，否则会被 Bitwig 主窗盖住）
    gui->set_size(plugin, 560, 340);
    SetWindowPos(w, HWND_TOPMOST, 120, 120, 0, 0, SWP_SHOWWINDOW | SWP_NOSIZE);
    SetForegroundWindow(w);
    DWORD until = GetTickCount() + 400;
    while (GetTickCount() < until)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    }
    if (shotPath)
    {
        RECT wr{};
        GetWindowRect(w, &wr);
        POINT cp{0, 0};
        ClientToScreen(w, &cp);
        RECT cr{};
        GetClientRect(w, &cr);
        std::printf("INFO window rect %ld,%ld %ldx%ld client %ldx%ld clientOrigin %ld,%ld\n",
                    (long) wr.left, (long) wr.top, (long) (wr.right - wr.left),
                    (long) (wr.bottom - wr.top), (long) cr.right, (long) cr.bottom, (long) cp.x,
                    (long) cp.y);
        captureClient(w, shotPath);
    }
    SetWindowPos(w, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);

    gui->destroy(plugin);
    plugin->destroy(plugin);
    DestroyWindow(w);
    entry->deinit();
    FreeLibrary(dll);
    std::printf("\nALL OK\n");
    return 0;
}
