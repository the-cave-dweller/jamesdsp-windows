#include "App.h"
#include "ApoSetup.h"
#include "resource.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <algorithm>
#include <thread>


namespace {

constexpr UINT kTask = WM_APP + 1, kTray = WM_APP + 2;
constexpr UINT_PTR kPoll = 1, kSave = 2, kCloseView = 3, kDevices = 4;
constexpr UINT kOpen = 1, kPower = 2, kQuit = 3;
const wchar_t kRun[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

std::wstring soundPath() { return dataFolder() + L"\\" + kSettingsFile; }
std::wstring appPath() { return configFolder() + L"\\settings.conf"; }

bool knownKey(const std::string& k)
{
    return !k.empty() && k.size() < 64 && std::all_of(k.begin(), k.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}
std::vector<std::wstring> texts(const Json& list)
{
    std::vector<std::wstring> all;
    for (auto& i : list.items())
        all.push_back(toWide(i.text()));
    return all;
}
Json asJson(const jdsp::Settings& s)
{
    Json j = Json::object();
    for (auto& v : s.values())
        if (v.first != "version")
            j.set(v.first, v.second);
    return j;
}
std::string windowsVersion()
{
    auto read = [](const wchar_t* name) {
        wchar_t v[128] = L"";
        DWORD size = sizeof v;
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_SZ, nullptr, v, &size);
        return toUtf8(v);
    };
    std::string build = read(L"CurrentBuild");
    return std::string(atoi(build.c_str()) >= 22000 ? "Windows 11 " : "Windows 10 ") + read(L"DisplayVersion") + " (" + build + ")";
}
void openInShell(HWND owner, const std::wstring& what) { ShellExecuteW(owner, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

Json curve(const Json& p)
{
    auto numbers = [](const Json& j) { std::vector<double> v; for (auto& i : j.items()) v.push_back(i.number()); return v; };
    auto r = jdsp::response(p["kind"].text(), (int)p["type"].number(), numbers(p["freqs"]), numbers(p["gains"]), numbers(p["at"]));
    if (r.empty())
        throw UserError("Bad curve");
    Json out = Json::array();
    for (float v : r)
        out.add((double)v);
    return out;
}

const char* eventName(jdsp::EventKind k)
{
    switch (k) {
    case jdsp::EventKind::LiveprogOutput: return "liveprogOutput";
    case jdsp::EventKind::LiveprogResult: return "liveprogResult";
    case jdsp::EventKind::ConvolverInfo: return "convolverInfo";
    case jdsp::EventKind::ConvolverError: return "convolverError";
    case jdsp::EventKind::DdcError: return "ddcError";
    case jdsp::EventKind::FileMissing: return "fileMissing";
    default: return "log";
    }
}

} // namespace

App::App(HINSTANCE instance, bool hidden) : instance_(instance)
{
    writeLog(std::string("start ") + JDSP_VERSION + ", " + windowsVersion());
    try {
        installAssets(false);
    } catch (const std::exception& e) {
        writeLog(std::string("data folder: ") + e.what());
    }
    app_ = loadSettings(appPath());
    sound_ = loadSettings(soundPath());
    version_ = sound_.integer("version", 0);

    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = windowProc;
    c.hInstance = instance;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    c.lpszClassName = kWindowClass;
    RegisterClassExW(&c);
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    window_ = CreateWindowExW(0, kWindowClass, L"JamesDSP", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 480, 860, nullptr, nullptr, instance, this);
    // Size in the pixels of its screen, or where it was the last time.
    int at[5];
    if (sscanf_s(app_.text("window").c_str(), "%d,%d,%d,%d,%d", &at[0], &at[1], &at[2], &at[3], &at[4]) == 5) {
        WINDOWPLACEMENT p{sizeof p};
        p.showCmd = SW_HIDE;
        p.rcNormalPosition = {at[0], at[1], at[2], at[3]};
        p.flags = at[4] ? WPF_RESTORETOMAXIMIZED : 0;
        SetWindowPlacement(window_, &p);
    } else {
        MONITORINFO m{sizeof m};
        GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY), &m);
        const int dpi = (int)GetDpiForWindow(window_), high = m.rcWork.bottom - m.rcWork.top, wide = m.rcWork.right - m.rcWork.left;
        const int w = std::min(MulDiv(500, dpi, 96), wide), h = std::min(MulDiv(880, dpi, 96), high * 9 / 10);
        SetWindowPos(window_, nullptr, m.rcWork.left + (wide - w) / 2, m.rcWork.top + (high - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    paintFrame();
    trayIcon(true);

    audio_ = std::make_unique<AudioControl>([this] { post([this] { SetTimer(window_, kDevices, 300, nullptr); }); },
                                            [this](const jdsp::Event& e) { post([this, e] { engineEvent(e); }); });
    audio_->rememberDefault = [this](const std::wstring& id) {
        app_.set("previous_default", toUtf8(id));
        saveApp();
    };
    // It ended badly while another output was the default one.
    if (std::string before = app_.text("previous_default"); !before.empty()) {
        audio_->system().setDefaultOutput(toWide(before));
        app_.erase("previous_default");
        saveApp();
    }
    audio_->readDevices();
    // In this order: the capture starts with the settings, and the output that
    // is heard depends on the mode.
    audio_->apply(sound_);
    applyChoices();
    profile_ = audio_->heardOutput().first;
    if (app_.flag("profiles", false) && toUtf8(profile_) != app_.text("active_profile")) {
        profile_ = toWide(app_.text("active_profile"));
        followProfile();
    }
    SetTimer(window_, kPoll, 125, nullptr);
    if (!hidden)
        show();
}

App::~App() { trayIcon(false); }

int App::run()
{
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

void App::post(std::function<void()> task)
{
    {
        std::lock_guard<std::mutex> g(tasksLock_);
        tasks_.push_back(std::move(task));
    }
    PostMessageW(window_, kTask, 0, 0);
}

// ---------------------------------------------------------------- window
LRESULT CALLBACK App::windowProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCCREATE) {
        auto self = (App*)((CREATESTRUCTW*)l)->lpCreateParams;
        self->window_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
    }
    auto self = (App*)GetWindowLongPtrW(h, GWLP_USERDATA);
    return self ? self->handle(m, w, l) : DefWindowProcW(h, m, w, l);
}

LRESULT App::handle(UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case kTask: {
        std::deque<std::function<void()>> now;
        {
            std::lock_guard<std::mutex> g(tasksLock_);
            now.swap(tasks_);
        }
        for (auto& t : now)
            t();
        return 0;
    }
    case kShowWindow: show(); return 0;
    case kQuitProgram: quit(); return 0;
    case kTray:
        if (LOWORD(l) == NIN_SELECT || LOWORD(l) == NIN_KEYSELECT)
            IsWindowVisible(window_) && GetForegroundWindow() == window_ ? hide() : show();
        else if (LOWORD(l) == WM_CONTEXTMENU)
            trayMenu();
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) == kOpen) show();
        if (LOWORD(w) == kQuit) quit();
        if (LOWORD(w) == kPower) {
            changeSound(Json::object().set("powered_on", sound_.flag("powered_on", true) ? "false" : "true"));
            send("dsp", asJson(sound_));
        }
        return 0;
    case WM_TIMER:
        if (w == kPoll && audio_) {
            if (audio_->poll()) {
                send("audio", audio_->state());
                trayIcon(true);
            }
            if (viewReady_ && IsWindowVisible(window_) && !IsIconic(window_)) {
                auto v = audio_->level();
                send("level", Json::object().set("peak", (double)v.peak).set("load", (double)v.load).set("skipped", v.skipped));
            }
        } else if (w == kSave) {
            KillTimer(window_, kSave);
            saveSound();
        } else if (w == kCloseView) {
            KillTimer(window_, kCloseView);
            view_.close(); // about 150 MB that nobody is looking at
            viewReady_ = false;
        } else if (w == kDevices) {
            KillTimer(window_, kDevices);
            devicesChanged();
        }
        return 0;
    case WM_SIZE:
        view_.resize();
        return 0;
    case WM_MOVE:
        view_.moved();
        return 0;
    case WM_SETFOCUS:
        view_.focus();
        return 0;
    case WM_GETMINMAXINFO: {
        const int dpi = (int)GetDpiForWindow(window_);
        ((MINMAXINFO*)l)->ptMinTrackSize = {MulDiv(380, dpi, 96), MulDiv(480, dpi, 96)};
        return 0;
    }
    case WM_DPICHANGED: {
        auto r = (RECT*)l;
        SetWindowPos(window_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT r;
        GetClientRect(window_, &r);
        HBRUSH b = CreateSolidBrush((COLORREF)app_.integer("window_colour", 0x1F1B1C));
        FillRect((HDC)w, &r, b);
        DeleteObject(b);
        return 1;
    }
    case WM_SETTINGCHANGE:
        if (l && !wcscmp((const wchar_t*)l, L"ImmersiveColorSet"))
            send("theme", Json::object().set("dark", systemDark()));
        return 0;
    case WM_CLOSE:
        app_.flag("close_to_tray", true) ? hide() : quit();
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (w) {
            installing_ = false;
            quit();
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    if (m == taskbarCreated_ && taskbarCreated_) { // the Explorer started again
        trayIcon(true);
        return 0;
    }
    return DefWindowProcW(window_, m, w, l);
}

void App::show()
{
    KillTimer(window_, kCloseView);
    if (!view_.alive())
        openView();
    WINDOWPLACEMENT p{sizeof p};
    GetWindowPlacement(window_, &p);
    ShowWindow(window_, p.flags & WPF_RESTORETOMAXIMIZED ? SW_MAXIMIZE : SW_SHOWNORMAL);
    SetForegroundWindow(window_);
}
void App::hide()
{
    savePlacement();
    ShowWindow(window_, SW_HIDE);
    SetTimer(window_, kCloseView, 60000, nullptr);
}
void App::savePlacement()
{
    WINDOWPLACEMENT p{sizeof p};
    if (!IsWindowVisible(window_) || !GetWindowPlacement(window_, &p))
        return;
    char s[80];
    const RECT& r = p.rcNormalPosition;
    sprintf_s(s, "%ld,%ld,%ld,%ld,%d", r.left, r.top, r.right, r.bottom, p.showCmd == SW_SHOWMAXIMIZED);
    app_.set("window", s);
    saveApp();
}
void App::quit()
{
    if (quitting_ || installing_) // the administrator part has not answered yet
        return;
    quitting_ = true;
    savePlacement();
    saveSound();
    view_.close();
    audio_->release();
    audio_.reset();
    writeLog("quit");
    DestroyWindow(window_);
}

void App::openView()
{
    viewReady_ = false;
    WebView::Events e;
    e.message = [this](const std::string& json) { received(json); };
    e.link = [this](const std::wstring& url) {
        if (url.compare(0, 8, L"https://") == 0)
            openInShell(window_, url);
    };
    e.failed = [this](HRESULT r) {
        writeLog("web view: " + windowsMessage((DWORD)r));
        post([this, r] {
            view_.close();
            viewReady_ = false;
            if (viewFailures_++ < 2 && r == E_ABORT) { // its process died: once more
                if (IsWindowVisible(window_))
                    openView();
                return;
            }
            std::wstring m = toWide(text("win_view_failed")) + L"\n\n" + toWide(windowsMessage((DWORD)r));
            if (MessageBoxW(window_, m.c_str(), L"JamesDSP", MB_ICONWARNING | (WebView::installedVersion().empty() ? MB_OKCANCEL : MB_OK)) == IDOK && WebView::installedVersion().empty())
                openInShell(window_, L"https://developer.microsoft.com/microsoft-edge/webview2/consumer/");
            hide();
        });
    };
    view_.create(window_, programDirectory() + L"\\ui", localFolder() + L"\\WebView2", (COLORREF)app_.integer("window_colour", 0x1F1B1C), std::move(e));
}

void App::paintFrame()
{
    const COLORREF c = (COLORREF)app_.integer("window_colour", 0x1F1B1C);
    const BOOL dark = GetRValue(c) * 3 + GetGValue(c) * 6 + GetBValue(c) < 1280;
    DwmSetWindowAttribute(window_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    DwmSetWindowAttribute(window_, 35 /* DWMWA_CAPTION_COLOR, Windows 11 */, &c, sizeof c);
    InvalidateRect(window_, nullptr, TRUE);
}

// ------------------------------------------------------------------ tray
void App::trayIcon(bool add)
{
    NOTIFYICONDATAW d{sizeof d};
    d.hWnd = window_;
    d.uID = 1;
    if (!add) {
        Shell_NotifyIconW(NIM_DELETE, &d);
        return;
    }
    const bool on = audio_ && audio_->state()["active"].boolean();
    HICON icon = nullptr;
    LoadIconMetric(instance_, MAKEINTRESOURCEW(on || !audio_ || sound_.flag("powered_on", true) ? IDI_APP : IDI_OFF), LIM_SMALL, &icon);
    d.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    d.uCallbackMessage = kTray;
    d.hIcon = icon;
    std::string tip = "JamesDSP";
    if (audio_ && !audio_->state()["code"].text().empty())
        tip += "\n" + text(("win_state_" + audio_->state()["code"].text()).c_str());
    wcsncpy_s(d.szTip, toWide(tip).c_str(), _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_MODIFY, &d) && Shell_NotifyIconW(NIM_ADD, &d)) {
        d.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &d);
    }
    if (icon_)
        DestroyIcon(icon_);
    icon_ = icon;
}
void App::trayMenu()
{
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, kOpen, toWide(text("open")).c_str());
    SetMenuDefaultItem(m, kOpen, FALSE);
    AppendMenuW(m, MF_STRING | (sound_.flag("powered_on", true) ? MF_CHECKED : 0), kPower, toWide(text("win_processing")).c_str());
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, kQuit, toWide(text("win_quit")).c_str());
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(window_); // so that a click elsewhere closes it
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, window_, nullptr);
    DestroyMenu(m);
}

// ------------------------------------------------------ what Windows says
std::string App::systemLanguage() const
{
    wchar_t list[512];
    ULONG n = 0, size = 512;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &n, list, &size) && n)
        return toUtf8(list);
    return "en";
}
bool App::systemDark() const
{
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return !light;
}
// Same words as the interface.
std::string App::text(const char* key)
{
    std::string language = app_.text("language", "system");
    if (language == "system")
        language = systemLanguage();
    if (wordsLanguage_ != language) {
        wordsLanguage_ = language;
        words_ = Json::object();
        for (std::string name : {std::string("en"), language.substr(0, language.find('-')), language}) {
            std::string data;
            Json j;
            if (name.find_first_of("/\\.:") == std::string::npos && readFile(programDirectory() + L"\\ui\\lang\\" + toWide(name) + L".json", data) && Json::parse(data, j))
                for (auto& w : j.members())
                    words_.set(w.first, w.second);
        }
    }
    const std::string& s = words_[key].text();
    return s.empty() ? key : s;
}

void App::setAutostart(bool on)
{
    if (on) {
        wchar_t self[MAX_PATH];
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring v = std::wstring(L"\"") + self + L"\"" + (app_.flag("start_hidden", true) ? L" --hidden" : L"");
        RegSetKeyValueW(HKEY_CURRENT_USER, kRun, L"JamesDSP", REG_SZ, v.c_str(), (DWORD)(v.size() + 1) * 2);
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, L"JamesDSP");
    }
}

// -------------------------------------------------------------- settings
void App::saveApp()
{
    try {
        writeFile(appPath(), app_.serialize());
    } catch (const std::exception& e) {
        writeLog(std::string("settings: ") + e.what());
    }
}
std::wstring App::profilePath(const std::wstring& guid) const
{
    std::wstring folder = configFolder() + L"\\Profiles";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\" + guid + L".conf";
}
void App::saveSound()
{
    sound_.set("version", std::to_string(++version_));
    try {
        writeFile(soundPath(), sound_.serialize());
        if (app_.flag("profiles", false) && !profile_.empty()) {
            jdsp::Settings p = sound_;
            p.erase("version");
            p.erase("powered_on");
            for (auto& d : audio_ ? audio_->devices() : std::vector<OutputDevice>())
                if (endpointGuid(d.id) == profile_)
                    p.set("profile_name", toUtf8(d.name));
            if (!p.has("profile_name"))
                p.set("profile_name", loadSettings(profilePath(profile_)).text("profile_name", toUtf8(profile_)));
            writeFile(profilePath(profile_), p.serialize());
        }
    } catch (const std::exception& e) {
        writeLog(std::string("sound settings: ") + e.what());
        send("problem", Json::object().set("text", e.what()));
    }
}
void App::changeSound(const Json& values)
{
    for (auto& v : values.members())
        if (knownKey(v.first) && v.first != "version")
            sound_.set(v.first, v.second.text());
    audio_->apply(sound_);
    if (values.members().count("powered_on")) {
        saveSound();
        trayIcon(true);
    } else {
        SetTimer(window_, kSave, 30, nullptr);
    }
}
void App::followProfile()
{
    std::wstring now = audio_->heardOutput().first;
    if (!app_.flag("profiles", false) || now.empty() || now == profile_)
        return;
    KillTimer(window_, kSave);
    if (!profile_.empty())
        saveSound();
    writeLog("profile " + toUtf8(now));
    jdsp::Settings next = loadSettings(profilePath(now));
    next.set("powered_on", sound_.flag("powered_on", true) ? "true" : "false");
    next.erase("profile_name");
    sound_ = next;
    profile_ = now;
    app_.set("active_profile", toUtf8(now));
    saveApp();
    saveSound();
    audio_->apply(sound_);
    send("dsp", asJson(sound_));
}
void App::devicesChanged()
{
    audio_->readDevices();
    if (app_.flag("profiles", false))
        followProfile();
    else
        profile_ = audio_->heardOutput().first;
    if (audio_->poll())
        send("audio", audio_->state());
}
void App::applyChoices()
{
    AudioControl::Choices c;
    c.mode = app_.text("mode");
    c.source = toWide(app_.text("capture_source"));
    c.output = toWide(app_.text("capture_output"));
    c.delay = std::clamp(app_.number("capture_delay", 20), 5.0, 200.0) / 1000;
    c.switchDefault = app_.flag("capture_switch_default", true);
    c.suspend = app_.flag("capture_suspend", true);
    audio_->choose(c);
}
void App::changeApp(const Json& values)
{
    auto changes = [&](const char* k) { return values.members().count(k) != 0; };
    for (auto& v : values.members())
        if (knownKey(v.first))
            app_.set(v.first, v.second.text());
    if (changes("start_with_windows") || changes("start_hidden"))
        setAutostart(app_.flag("start_with_windows", false));
    if (changes("profiles") && app_.flag("profiles", false)) {
        // The settings in use belong from now on to this output.
        profile_ = audio_->heardOutput().first;
        app_.set("active_profile", toUtf8(profile_));
        saveSound();
    }
    saveApp();
    if (std::any_of(values.members().begin(), values.members().end(), [](auto& v) { return v.first == "mode" || v.first.compare(0, 8, "capture_") == 0; })) {
        applyChoices();
        followProfile();
        audio_->poll();
        send("audio", audio_->state());
    }
    trayIcon(true);
}
// The files of the libraries changed: both ways of processing look again.
void App::reloadLibraries()
{
    audio_->apply(sound_);
    SetTimer(window_, kSave, 30, nullptr);
}

// ------------------------------------------------- talk with the interface
void App::send(const char* event, Json data)
{
    if (viewReady_)
        view_.send(Json::object().set("event", event).set("data", std::move(data)).dump());
}
void App::engineEvent(const jdsp::Event& e)
{
    if (e.kind != jdsp::EventKind::LiveprogOutput)
        writeLog(std::string("engine ") + eventName(e.kind) + " " + std::to_string(e.code) + " " + e.file + " " + e.text);
    send("engine", Json::object().set("kind", eventName(e.kind)).set("code", e.code).set("value", e.value).set("text", e.text).set("file", e.file));
}

void App::received(const std::string& json)
{
    Json m;
    if (!Json::parse(json, m))
        return;
    const double id = m["id"].number();
    Reply reply = [this, id](Json result, std::string error) {
        Json a = Json::object();
        a.set("id", id);
        if (error.empty())
            a.set("result", std::move(result));
        else
            a.set("error", error);
        view_.send(a.dump());
    };
    const std::string& method = m["method"].text();
    const Json& p = m["params"];
    // Dialogs and long waits must not run inside of the call of the web view.
    if (method == "apo.install" || method == "apo.remove") {
        setApo(method == "apo.install", toWide(p["id"].text()), reply);
        return;
    }
    auto answer = [this, method, p, reply] {
        try {
            reply(request(method, p), "");
        } catch (const std::exception& e) {
            writeLog(method + ": " + e.what());
            reply(Json(), e.what()[0] ? e.what() : "Error");
        }
    };
    if (method == "fs.import" || method == "file.open" || method == "file.save" || method == "quit")
        post(answer);
    else
        answer();
}

void App::setApo(bool install, const std::wstring& device, Reply reply)
{
    std::wstring guid = endpointGuid(device);
    bool known = false;
    for (auto& d : audio_->devices())
        known = known || d.id == device;
    if (!known || installing_)
        return reply(Json(), windowsMessage(installing_ ? ERROR_BUSY : ERROR_NOT_FOUND));
    installing_ = true;
    HWND owner = window_;
    std::thread([this, install, guid, owner, reply] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        DWORD e = runElevated(owner, std::wstring(install ? L"--apo-install " : L"--apo-remove ") + guid);
        CoUninitialize();
        post([this, install, e, reply] {
            installing_ = false;
            writeLog(std::string(install ? "install" : "remove") + " effect: " + std::to_string(e));
            audio_->readDevices();
            audio_->poll();
            send("audio", audio_->state());
            if (e == ERROR_CANCELLED)
                reply(Json::object().set("cancelled", true), "");
            else
                reply(Json::object(), e ? windowsMessage(e) : "");
        });
    }).detach();
}

Json App::files(const std::string& method, const Json& p)
{
    const std::string folder = p["folder"].text(), name = p["name"].text();
    Library l(folder);
    auto changed = [&] {
        send("files", Json::object().set("folder", folder));
        if (folder != "Presets")
            reloadLibraries();
        return Json(true);
    };
    if (method == "fs.list") {
        Json all = Json::array();
        for (auto& f : l.list())
            all.add(Json::object().set("name", f.name).set("size", f.size));
        return all;
    }
    if (method == "fs.read") {
        std::string data;
        if (!readFile(l.file(name), data))
            failWith(ERROR_FILE_NOT_FOUND);
        if (p["binary"].boolean())
            return Json::object().set("base64", toBase64(data));
        if (!data.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), (int)data.size(), nullptr, 0)) {
            // Old scripts: the code page of the system.
            std::wstring w(data.size(), L'\0');
            w.resize((size_t)MultiByteToWideChar(CP_ACP, 0, data.data(), (int)data.size(), &w[0], (int)w.size()));
            data = toUtf8(w);
        }
        return Json::object().set("text", data);
    }
    if (method == "fs.write") {
        std::string data = p["text"].text();
        if (p["base64"].type() == Json::Type::String && !fromBase64(p["base64"].text(), data))
            failWith(ERROR_INVALID_DATA);
        l.write(name, data, p["overwrite"].boolean());
        return changed();
    }
    if (method == "fs.rename") { l.rename(name, p["to"].text()); return changed(); }
    if (method == "fs.copy") { l.copy(name, p["to"].text()); return changed(); }
    if (method == "fs.delete") { l.remove(name); return changed(); }
    if (method == "fs.openFolder") { openInShell(window_, l.path()); return true; }
    if (method == "fs.export") {
        std::wstring from = l.file(name), to = askSave(window_, toWide(name), {toWide(name.substr(name.find_last_of('.')))});
        if (!to.empty() && !CopyFileW(from.c_str(), to.c_str(), FALSE))
            failWith(GetLastError());
        return !to.empty();
    }
    if (method == "fs.import") {
        Json added = Json::array(), refused = Json::array();
        for (auto& f : askOpen(window_, texts(p["extensions"]), true)) {
            if (l.accepts(f))
                added.add(l.import(f));
            else
                refused.add(toUtf8(f.substr(f.find_last_of(L'\\') + 1)));
        }
        if (!added.items().empty())
            changed();
        return Json::object().set("added", added).set("refused", refused);
    }
    throw UserError("Unknown request: " + method);
}

Json App::request(const std::string& method, const Json& p)
{
    if (method.compare(0, 3, "fs.") == 0)
        return files(method, p);
    if (method == "init") {
        viewReady_ = true;
        audio_->poll();
        Json info = Json::object().set("version", JDSP_VERSION).set("windows", windowsVersion()).set("webview", toUtf8(WebView::installedVersion()));
        info.set("language", systemLanguage()).set("dark", systemDark());
        // Windows has the last word: it can be turned off in the Task Manager.
        app_.set("start_with_windows", RegGetValueW(HKEY_CURRENT_USER, kRun, L"JamesDSP", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS ? "true" : "false");
        return Json::object().set("dsp", asJson(sound_)).set("app", asJson(app_)).set("audio", audio_->state()).set("info", info);
    }
    if (method == "ready") { viewFailures_ = 0; return true; }
    if (method == "settings.set") { changeSound(p["values"]); return true; }
    if (method == "app.set") { changeApp(p["values"]); return true; }
    if (method == "curve") return curve(p);
    if (method == "window.colour") {
        unsigned r, g, b;
        if (sscanf_s(p["colour"].text().c_str(), "#%2x%2x%2x", &r, &g, &b) == 3 && (int)RGB(r, g, b) != app_.integer("window_colour", -1)) {
            app_.set("window_colour", std::to_string(RGB(r, g, b)));
            saveApp();
            paintFrame();
        }
        return true;
    }
    if (method == "engine.reload") {
        std::string script = sound_.text("liveprog_file");
        if (script.compare(0, 9, "Liveprog/") == 0) { // a new date makes both engines read it again
            HANDLE f = CreateFileW(Library("Liveprog").file(script.substr(9)).c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            FILETIME t;
            GetSystemTimeAsFileTime(&t);
            if (f != INVALID_HANDLE_VALUE) {
                SetFileTime(f, nullptr, nullptr, &t);
                CloseHandle(f);
            }
        }
        audio_->apply(sound_);
        saveSound();
        return true;
    }
    if (method == "audio.restart") { audio_->restart(); return true; }
    if (method == "assets.restore") {
        int n = installAssets(true);
        for (const char* f : {"Convolver", "DDC", "Liveprog"})
            send("files", Json::object().set("folder", f));
        reloadLibraries();
        return n;
    }
    if (method == "report") {
        std::string setup, log;
        readFile(apoLogPath(), setup);
        readFile(configFolder() + L"\\app.log", log);
        auto tail = [](const std::string& s, size_t n) {
            if (s.size() <= n)
                return s;
            size_t line = s.find('\n', s.size() - n);
            return line == std::string::npos ? std::string() : s.substr(line + 1);
        };
        return "JamesDSP " JDSP_VERSION ", " + windowsVersion() + "\n" + audio_->report() + (setup.empty() ? "" : "\nsetup.log:\n" + tail(setup, 4000)) + "\napp.log:\n" + tail(log, 4000);
    }
    if (method == "profiles.list") {
        saveSound();
        Json all = Json::array();
        WIN32_FIND_DATAW d;
        HANDLE h = FindFirstFileW(profilePath(L"*").c_str(), &d);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                std::wstring g = std::wstring(d.cFileName).substr(0, wcslen(d.cFileName) - 5);
                all.add(Json::object().set("id", toUtf8(g)).set("name", loadSettings(profilePath(g)).text("profile_name", toUtf8(g))).set("active", g == profile_));
            } while (FindNextFileW(h, &d));
            FindClose(h);
        }
        return all;
    }
    if (method == "profiles.copy" || method == "profiles.delete") {
        const bool copy = method == "profiles.copy";
        auto path = [&](const std::string& id) {
            CLSID guid; // nothing else may become a path
            if (FAILED(CLSIDFromString(toWide(id).c_str(), &guid)))
                failWith(ERROR_INVALID_NAME);
            return profilePath(toWide(id));
        };
        jdsp::Settings from = copy ? loadSettings(path(p["from"].text())) : jdsp::Settings();
        for (auto& id : p[copy ? "to" : "ids"].items()) {
            jdsp::Settings to = from;
            to.set("profile_name", loadSettings(path(id.text())).text("profile_name", id.text()));
            if (copy)
                writeFile(path(id.text()), to.serialize());
            else
                DeleteFileW(path(id.text()).c_str());
            if (toWide(id.text()) == profile_ && app_.flag("profiles", false)) {
                to.erase("profile_name");
                to.set("powered_on", sound_.flag("powered_on", true) ? "true" : "false");
                sound_ = to;
                saveSound();
                audio_->apply(sound_);
                send("dsp", asJson(sound_));
            }
        }
        return true;
    }
    if (method == "file.open") {
        auto chosen = askOpen(window_, texts(p["extensions"]), false);
        if (chosen.empty())
            return Json();
        std::string data;
        if (!readFile(chosen[0], data))
            failWith(ERROR_READ_FAULT);
        return Json::object().set("name", toUtf8(chosen[0].substr(chosen[0].find_last_of(L'\\') + 1))).set("base64", toBase64(data));
    }
    if (method == "file.save") {
        std::string data = p["text"].text();
        if (p["base64"].type() == Json::Type::String && !fromBase64(p["base64"].text(), data))
            failWith(ERROR_INVALID_DATA);
        std::wstring to = askSave(window_, toWide(p["name"].text()), texts(p["extensions"]));
        if (!to.empty())
            writeFile(to, data);
        return !to.empty();
    }
    if (method == "open") {
        const std::string url = p["url"].text();
        if (p["folder"].text() == "logs")
            openInShell(window_, configFolder());
        else if (url.compare(0, 8, "https://") == 0 || url == "ms-settings:apps-volume")
            openInShell(window_, toWide(url));
        return true;
    }
    if (method == "quit") { quit(); return true; }
    throw UserError("Unknown request: " + method);
}
