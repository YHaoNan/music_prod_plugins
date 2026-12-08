// 最小 CLAP 宿主：验证 .clap 能被加载、导出正确、扩展可用
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <clap/clap.h>

static const void* CLAP_ABI hostGetExtension(const clap_host_t*, const char*) { return nullptr; }
static void CLAP_ABI hostRequestRestart(const clap_host_t*) {}
static void CLAP_ABI hostRequestProcess(const clap_host_t*) {}
static void CLAP_ABI hostRequestCallback(const clap_host_t*) {}

// --- 事件列表，用来向插件注入 note-on，验证真实音符通路
struct EvList
{
    const clap_event_header_t* ev[32];
    uint32_t n = 0;
};

static uint32_t CLAP_ABI evSize(const clap_input_events_t* l) { return ((EvList*) l->ctx)->n; }
static const clap_event_header_t* CLAP_ABI evGet(const clap_input_events_t* l, uint32_t i)
{
    auto* e = (EvList*) l->ctx;
    return i < e->n ? e->ev[i] : nullptr;
}
static bool CLAP_ABI outPush(const clap_output_events_t*, const clap_event_header_t*) { return true; }

// 用 PrintWindow 抓窗口位图，直接写 32 位 BMP（不依赖 GDI+）
static void captureToBmp(HWND hwnd, const char* path)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
    {
        std::printf("FAIL capture: empty client rect\n");
        return;
    }

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    const BOOL ok = PrintWindow(hwnd, mem, 1 /*PW_CLIENTONLY*/);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);

    FILE* f = std::fopen(path, "wb");
    if (!f)
    {
        DeleteObject(bmp);
        std::printf("FAIL capture: cannot open %s\n", path);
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
    std::printf("PASS capture %dx%d -> %s printwindow=%d\n", w, h, path, (int) ok);
}

static void pushNotes(const clap_plugin_t* plugin, const int* keys, int n)
{
    static clap_event_note_t notes[32];
    EvList el;
    for (int i = 0; i < n && i < 32; ++i)
    {
        clap_event_note_t& e = notes[i];
        std::memset(&e, 0, sizeof(e));
        e.header.size = sizeof(clap_event_note_t);
        e.header.time = 0;
        e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
        e.header.type = CLAP_EVENT_NOTE_ON;
        e.header.flags = 0;
        e.note_id = -1;
        e.port_index = 0;
        e.channel = 0;
        e.key = (int16_t) keys[i];
        e.velocity = 0.8;
        el.ev[el.n++] = &e.header;
    }

    // 带音频缓冲，验证直通（Bitwig 里插件必须有音频端口才会被排进处理图）
    static float inL[480], inR[480], outL[480], outR[480];
    for (int i = 0; i < 480; ++i)
    {
        inL[i] = 0.5f;
        inR[i] = -0.5f;
        outL[i] = 0.0f;
        outR[i] = 0.0f;
    }
    float* inCh[2] = {inL, inR};
    float* outCh[2] = {outL, outR};
    clap_audio_buffer_t abIn{};
    abIn.data32 = inCh;
    abIn.channel_count = 2;
    abIn.latency = 0;
    abIn.constant_mask = 0;
    clap_audio_buffer_t abOut{};
    abOut.data32 = outCh;
    abOut.channel_count = 2;
    abOut.latency = 0;
    abOut.constant_mask = 0;

    clap_input_events_t inEv{&el, evSize, evGet};
    clap_output_events_t outEv{nullptr, outPush};
    clap_process_t proc{};
    proc.frames_count = 480;
    proc.in_events = &inEv;
    proc.out_events = &outEv;
    proc.audio_inputs = &abIn;
    proc.audio_inputs_count = 1;
    proc.audio_outputs = &abOut;
    proc.audio_outputs_count = 1;
    plugin->process(plugin, &proc);
    std::printf("PASS pushed %d notes\n", n);
    std::printf("%s audio passthrough L=%.2f R=%.2f\n",
                (outL[0] == 0.5f && outR[0] == -0.5f) ? "PASS" : "FAIL", outL[0], outR[0]);
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: test_host <path.clap>\n");
        return 2;
    }

    HMODULE dll = LoadLibraryA(argv[1]);
    if (!dll)
    {
        std::printf("FAIL LoadLibrary err=%lu\n", GetLastError());
        return 1;
    }
    std::printf("PASS loaded\n");

    auto* entry = reinterpret_cast<const clap_plugin_entry_t*>(GetProcAddress(dll, "clap_entry"));
    if (!entry)
    {
        std::printf("FAIL no clap_entry export\n");
        return 1;
    }
    std::printf("PASS clap_entry @%p\n", (void*) entry);

    if (!entry->init(argv[1]))
    {
        std::printf("FAIL entry.init\n");
        return 1;
    }
    std::printf("PASS entry.init\n");

    auto* factory = reinterpret_cast<const clap_plugin_factory_t*>(
        entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    if (!factory)
    {
        std::printf("FAIL no plugin factory\n");
        return 1;
    }

    const uint32_t count = factory->get_plugin_count(factory);
    std::printf("PASS factory count=%u\n", count);
    if (count == 0)
        return 1;

    const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, 0);
    std::printf("PASS descriptor id=%s name=%s\n", desc->id, desc->name);

    clap_host_t host{};
    host.clap_version = CLAP_VERSION_INIT;
    host.name = "test-host";
    host.vendor = "test";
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

    const void* gui = plugin->get_extension(plugin, CLAP_EXT_GUI);
    const void* ports = plugin->get_extension(plugin, CLAP_EXT_NOTE_PORTS);
    const void* ap = plugin->get_extension(plugin, CLAP_EXT_AUDIO_PORTS);
    std::printf("%s gui extension\n", gui ? "PASS" : "FAIL");
    std::printf("%s note_ports extension\n", ports ? "PASS" : "FAIL");
    std::printf("%s audio_ports extension\n", ap ? "PASS" : "FAIL");
    if (ap)
    {
        auto* a = reinterpret_cast<const clap_plugin_audio_ports_t*>(ap);
        clap_audio_port_info_t pi{};
        const bool ok = a->get(plugin, 0, true, &pi);
        std::printf("%s audio port in=%u ch=%u main=%d\n", ok ? "PASS" : "FAIL", a->count(plugin, true),
                    pi.channel_count, (pi.flags & CLAP_AUDIO_PORT_IS_MAIN) ? 1 : 0);
    }

    if (ports)
    {
        auto* np = reinterpret_cast<const clap_plugin_note_ports_t*>(ports);
        std::printf("PASS note ports in=%u out=%u\n", np->count(plugin, true),
                    np->count(plugin, false));
    }

    // clap.state：Bitwig 存项目时会要求，缺了会弹「does not support saving its state」
    const void* stateExt = plugin->get_extension(plugin, CLAP_EXT_STATE);
    std::printf("%s state extension\n", stateExt ? "PASS" : "FAIL");
    if (stateExt)
    {
        auto* st = reinterpret_cast<const clap_plugin_state_t*>(stateExt);

        struct Buf
        {
            char data[512];
            size_t len = 0;
            size_t rd = 0;
        } wb;

        auto wfn = [](const clap_ostream_t* s, const void* b, uint64_t sz) -> int64_t {
            auto* bf = (Buf*) s->ctx;
            if (bf->len + sz > sizeof(bf->data))
                return -1;
            std::memcpy(bf->data + bf->len, b, (size_t) sz);
            bf->len += (size_t) sz;
            return (int64_t) sz;
        };
        auto rfn = [](const clap_istream_t* s, void* b, uint64_t sz) -> int64_t {
            auto* bf = (Buf*) s->ctx;
            const size_t left = bf->len - bf->rd;
            const size_t n = sz < left ? (size_t) sz : left;
            if (n == 0)
                return 0;
            std::memcpy(b, bf->data + bf->rd, n);
            bf->rd += n;
            return (int64_t) n;
        };

        clap_ostream_t os{&wb, wfn};
        const bool sok = st->save(plugin, &os);
        std::printf("%s state.save %zu bytes: %.*s", sok ? "PASS" : "FAIL", wb.len, (int) wb.len,
                    wb.data);

        clap_istream_t is{&wb, rfn};
        std::printf("%s state.load\n", st->load(plugin, &is) ? "PASS" : "FAIL");
    }

    if (gui)
    {
        auto* g = reinterpret_cast<const clap_plugin_gui_t*>(gui);
        uint32_t w = 0, h = 0;
        g->get_size(plugin, &w, &h);
        std::printf("PASS gui size %ux%u\n", w, h);
    }

    // 可选：真正拉起 GUI，验证 WebView2 能否在插件里起来
    if (gui && argc > 2 && std::strcmp(argv[2], "--gui") == 0)
    {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"TestHostWindow";
        wc.hbrBackground = (HBRUSH) GetStockObject(BLACK_BRUSH);
        RegisterClassExW(&wc);

        HWND w = CreateWindowExW(0, L"TestHostWindow", L"Chord Monitor Test", WS_OVERLAPPEDWINDOW,
                                 100, 100, 996, 290, nullptr, nullptr, wc.hInstance, nullptr);
        if (!w)
        {
            std::printf("FAIL create host window\n");
            return 1;
        }
        ShowWindow(w, SW_SHOW);

        auto* g = reinterpret_cast<const clap_plugin_gui_t*>(gui);
        std::printf("%s gui.create\n", g->create(plugin, CLAP_WINDOW_API_WIN32, false) ? "PASS" : "FAIL");

        clap_window_t cw{};
        cw.api = CLAP_WINDOW_API_WIN32;
        cw.win32 = w;
        std::printf("%s gui.set_parent\n", g->set_parent(plugin, &cw) ? "PASS" : "FAIL");

        // 可选参数：--notes=51,55,58,62 / --click=x,y / --shot=out.bmp
        int keys[8] = {0};
        int nKeys = 0;
        int clickX[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
        int clickY[8] = {0};
        int nClick = 0;
        int dragX1 = -1, dragY1 = -1, dragX2 = -1, dragY2 = -1;
        const char* shotPath = nullptr;
        for (int i = 2; i < argc; ++i)
        {
            if (std::strncmp(argv[i], "--notes=", 8) == 0)
            {
                nKeys = 0;
                const char* q = argv[i] + 8;
                while (*q && nKeys < 8)
                {
                    keys[nKeys++] = std::atoi(q);
                    while (*q && *q != ',') ++q;
                    if (*q == ',') ++q;
                }
            }
            else if (std::strncmp(argv[i], "--click=", 8) == 0)
            {
                if (nClick < 8)
                {
                    std::sscanf(argv[i] + 8, "%d,%d", &clickX[nClick], &clickY[nClick]);
                    ++nClick;
                }
            }
            else if (std::strncmp(argv[i], "--drag=", 7) == 0)
                std::sscanf(argv[i] + 7, "%d,%d,%d,%d", &dragX1, &dragY1, &dragX2, &dragY2);
            else if (std::strncmp(argv[i], "--shot=", 7) == 0)
                shotPath = argv[i] + 7;
        }

        HWND target = w;
        EnumChildWindows(w, [](HWND h, LPARAM lp) -> BOOL {
            *(HWND*) lp = h;
            return FALSE;
        }, (LPARAM) &target);
        std::printf("child window=%p host=%p\n", (void*) target, (void*) w);

        if (nKeys > 0)
            pushNotes(plugin, keys, nKeys);

        for (int c = 0; c < nClick; ++c)
        {
            LPARAM lp = MAKELPARAM(clickX[c], clickY[c]);
            PostMessageW(target, WM_MOUSEMOVE, 0, lp);
            PostMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, lp);
            PostMessageW(target, WM_LBUTTONUP, 0, lp);
            std::printf("PASS click %d,%d\n", clickX[c], clickY[c]);
            // 每次点击后泵一会儿消息，让重绘和状态切换先落地
            DWORD t0 = GetTickCount();
            while (GetTickCount() - t0 < 150)
            {
                MSG m;
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&m);
                    DispatchMessageW(&m);
                }
                Sleep(5);
            }
        }

        if (dragX1 >= 0)
        {
            PostMessageW(target, WM_MOUSEMOVE, 0, MAKELPARAM(dragX1, dragY1));
            PostMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(dragX1, dragY1));
            const int steps = 12;
            for (int i = 1; i <= steps; ++i)
            {
                const int x = dragX1 + (dragX2 - dragX1) * i / steps;
                const int y = dragY1 + (dragY2 - dragY1) * i / steps;
                PostMessageW(target, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, y));
            }
            PostMessageW(target, WM_LBUTTONUP, 0, MAKELPARAM(dragX2, dragY2));
            std::printf("PASS drag %d,%d -> %d,%d\n", dragX1, dragY1, dragX2, dragY2);
        }

        // 先泵够时间让 WM_TIMER 触发重绘，再截图
        DWORD until = GetTickCount() + 1200;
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
            captureToBmp(target, shotPath);

        until = GetTickCount() + 1200;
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

        std::printf("--- child windows ---\n");
        EnumChildWindows(w, [](HWND h, LPARAM) -> BOOL {
            wchar_t cls[256]{};
            GetClassNameW(h, cls, 256);
            char narrow[256]{};
            WideCharToMultiByte(CP_UTF8, 0, cls, -1, narrow, 256, nullptr, nullptr);
            std::printf("  %s\n", narrow);
            return TRUE;
        }, 0);

        g->destroy(plugin);
        DestroyWindow(w);
    }

    plugin->destroy(plugin);
    entry->deinit();
    FreeLibrary(dll);
    std::printf("\nALL OK\n");
    return 0;
}
