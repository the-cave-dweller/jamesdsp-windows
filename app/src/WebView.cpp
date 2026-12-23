// The few interfaces of WebView2 that this program uses are declared here, in
// the order of their published binary contract, so building needs no SDK and
// the program needs no WebView2Loader.dll.
#include "WebView.h"
#include "Shared.h"
#include <wrl/client.h>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

#define METHOD virtual HRESULT STDMETHODCALLTYPE
#define UNUSED(n) METHOD unused##n() = 0
struct EventToken { __int64 value; };

struct __declspec(uuid("E562E4F0-D7FA-43AC-8D71-C05150499F00")) IWvSettings : IUnknown {
    UNUSED(1); METHOD put_IsScriptEnabled(BOOL) = 0;
    UNUSED(2); METHOD put_IsWebMessageEnabled(BOOL) = 0;
    UNUSED(3); METHOD put_AreDefaultScriptDialogsEnabled(BOOL) = 0;
    UNUSED(4); METHOD put_IsStatusBarEnabled(BOOL) = 0;
    UNUSED(5); METHOD put_AreDevToolsEnabled(BOOL) = 0;
    UNUSED(6); METHOD put_AreDefaultContextMenusEnabled(BOOL) = 0;
    UNUSED(7); METHOD put_AreHostObjectsAllowed(BOOL) = 0;
    UNUSED(8); METHOD put_IsZoomControlEnabled(BOOL) = 0;
    UNUSED(9); METHOD put_IsBuiltInErrorPageEnabled(BOOL) = 0;
};
struct __declspec(uuid("0F99A40C-E962-4207-9E92-E3D542EFF849")) IWvMessageArgs : IUnknown {
    METHOD get_Source(LPWSTR*) = 0;
    METHOD get_WebMessageAsJson(LPWSTR*) = 0;
    UNUSED(1);
};
struct __declspec(uuid("5B495469-E119-438A-9B18-7604F25F2E49")) IWvNavigationArgs : IUnknown {
    METHOD get_Uri(LPWSTR*) = 0;
    UNUSED(1); UNUSED(2); UNUSED(3); UNUSED(4);
    METHOD put_Cancel(BOOL) = 0;
    UNUSED(5);
};
struct __declspec(uuid("34ACB11C-FC37-4418-9132-F9C21D1EAFB9")) IWvWindowArgs : IUnknown {
    METHOD get_Uri(LPWSTR*) = 0;
    UNUSED(1); UNUSED(2);
    METHOD put_Handled(BOOL) = 0;
    UNUSED(3); UNUSED(4); UNUSED(5); UNUSED(6);
};
struct IWebView;
template <class Args> struct IWvHandler : IUnknown { METHOD Invoke(IWebView* sender, Args* args) = 0; };
struct __declspec(uuid("57213F19-00E6-49FA-8E07-898EA01ECBD2")) IWvMessageHandler : IWvHandler<IWvMessageArgs> {};
struct __declspec(uuid("9ADBE429-F36D-432B-9DDC-F8881FBD76E3")) IWvNavigationHandler : IWvHandler<IWvNavigationArgs> {};
struct __declspec(uuid("D4C185FE-C81C-4989-97AF-2D3FA7AB5651")) IWvWindowHandler : IWvHandler<IWvWindowArgs> {};
struct __declspec(uuid("79E0AEA4-990B-42D9-AA1D-0FCC2E5BC7F1")) IWvFailedHandler : IWvHandler<IUnknown> {};

struct __declspec(uuid("76ECEACB-0462-4D94-AC83-423A6793775E")) IWebView : IUnknown {
    METHOD get_Settings(IWvSettings**) = 0;
    UNUSED(1);                                   // get_Source
    METHOD Navigate(LPCWSTR) = 0;
    UNUSED(2);                                   // NavigateToString
    METHOD add_NavigationStarting(IWvNavigationHandler*, EventToken*) = 0;
    UNUSED(3); UNUSED(4); UNUSED(5);             // remove, ContentLoading
    UNUSED(6); UNUSED(7); UNUSED(8); UNUSED(9);  // SourceChanged, HistoryChanged
    UNUSED(10); UNUSED(11);                      // NavigationCompleted
    UNUSED(12); UNUSED(13); UNUSED(14); UNUSED(15); // FrameNavigationStarting, -Completed
    UNUSED(16); UNUSED(17); UNUSED(18); UNUSED(19); // ScriptDialogOpening, PermissionRequested
    METHOD add_ProcessFailed(IWvFailedHandler*, EventToken*) = 0;
    UNUSED(20);
    UNUSED(21); UNUSED(22); UNUSED(23); UNUSED(24); UNUSED(25); // ...OnDocumentCreated, ExecuteScript, CapturePreview, Reload
    METHOD PostWebMessageAsJson(LPCWSTR) = 0;
    UNUSED(26);
    METHOD add_WebMessageReceived(IWvMessageHandler*, EventToken*) = 0;
    UNUSED(27); UNUSED(28); UNUSED(29); UNUSED(30); UNUSED(31); UNUSED(32); UNUSED(33); // remove, CallDevTools, BrowserProcessId, CanGo..., Go...
    UNUSED(34); UNUSED(35);                      // GetDevToolsProtocolEventReceiver, Stop
    METHOD add_NewWindowRequested(IWvWindowHandler*, EventToken*) = 0;
    UNUSED(36); UNUSED(37); UNUSED(38); UNUSED(39); // remove, DocumentTitle
    UNUSED(40); UNUSED(41); UNUSED(42);          // host objects, OpenDevToolsWindow
    UNUSED(43); UNUSED(44); UNUSED(45);          // full screen
    UNUSED(46); UNUSED(47); UNUSED(48); UNUSED(49); // WebResourceRequested
    UNUSED(50); UNUSED(51);                      // WindowCloseRequested
};
struct __declspec(uuid("9E8F0CF8-E670-4B5E-B2BC-73E061E3184C")) IWebView2 : IWebView {
    UNUSED(60); UNUSED(61); UNUSED(62); UNUSED(63); UNUSED(64); UNUSED(65); UNUSED(66);
};
struct __declspec(uuid("A0D6DF20-3B92-416D-AA0C-437A9C727857")) IWebView3 : IWebView2 {
    UNUSED(70); UNUSED(71); UNUSED(72);          // TrySuspend, Resume, IsSuspended
    METHOD SetVirtualHostNameToFolderMapping(LPCWSTR host, LPCWSTR folder, int access) = 0;
    UNUSED(73);
};
struct __declspec(uuid("4D00C0D1-9434-4EB6-8078-8697A560334F")) IWvController : IUnknown {
    UNUSED(1); METHOD put_IsVisible(BOOL) = 0;
    UNUSED(2); METHOD put_Bounds(RECT) = 0;
    UNUSED(3); UNUSED(4); UNUSED(5); UNUSED(6);  // zoom
    UNUSED(7);                                   // SetBoundsAndZoomFactor
    METHOD MoveFocus(int reason) = 0;
    UNUSED(8); UNUSED(9); UNUSED(10); UNUSED(11); UNUSED(12); UNUSED(13); // focus events
    UNUSED(14); UNUSED(15);                      // AcceleratorKeyPressed
    UNUSED(16); UNUSED(17);                      // ParentWindow
    METHOD NotifyParentWindowPositionChanged() = 0;
    METHOD Close() = 0;
    METHOD get_CoreWebView2(IWebView**) = 0;
};
struct Color { BYTE A, R, G, B; };
struct __declspec(uuid("C979903E-D4CA-4228-92EB-47EE3FA96EAB")) IWvController2 : IWvController {
    UNUSED(20); METHOD put_DefaultBackgroundColor(Color) = 0;
};
struct __declspec(uuid("6C4819F3-C9B7-4260-8127-C9F5BDE7F68C")) IWvControllerHandler : IUnknown {
    METHOD Invoke(HRESULT, IWvController*) = 0;
};
struct __declspec(uuid("B96D755E-0319-4E92-A296-23436F46A1FC")) IWvEnvironment : IUnknown {
    METHOD CreateCoreWebView2Controller(HWND, IWvControllerHandler*) = 0;
    UNUSED(1); UNUSED(2); UNUSED(3); UNUSED(4);
};
struct __declspec(uuid("4E8A3389-C9D8-4BD2-B6B5-124FEE6CC14D")) IWvEnvironmentHandler : IUnknown {
    METHOD Invoke(HRESULT, IWvEnvironment*) = 0;
};
struct __declspec(uuid("2FDE08A8-1E9A-4766-8C05-95A9CEB9D1C5")) IWvOptions : IUnknown {
    METHOD get_AdditionalBrowserArguments(LPWSTR*) = 0;
    METHOD put_AdditionalBrowserArguments(LPCWSTR) = 0;
    METHOD get_Language(LPWSTR*) = 0;
    METHOD put_Language(LPCWSTR) = 0;
    METHOD get_TargetCompatibleBrowserVersion(LPWSTR*) = 0;
    METHOD put_TargetCompatibleBrowserVersion(LPCWSTR) = 0;
    METHOD get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL*) = 0;
    METHOD put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) = 0;
};
#undef UNUSED

template <class I> class Counted : public I {
public:
    virtual ~Counted() = default;
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override
    {
        if (iid != __uuidof(IUnknown) && iid != __uuidof(I)) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<I*>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG n = InterlockedDecrement(&refs_);
        if (!n)
            delete this;
        return (ULONG)n;
    }
private:
    LONG refs_ = 0;
};
template <class I, class A, class B> class Handler : public Counted<I> {
public:
    explicit Handler(std::function<void(A, B)> f) : f_(std::move(f)) {}
    STDMETHODIMP Invoke(A a, B b) override { f_(a, b); return S_OK; }
private:
    std::function<void(A, B)> f_;
};
template <class I, class A, class B> ComPtr<I> handler(std::function<void(A, B)> f) { return new Handler<I, A, B>(std::move(f)); }

LPWSTR copyText(const wchar_t* s)
{
    size_t n = (wcslen(s) + 1) * sizeof(wchar_t);
    auto p = (LPWSTR)CoTaskMemAlloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}
class Options : public Counted<IWvOptions> {
public:
    METHOD get_AdditionalBrowserArguments(LPWSTR* v) override { *v = nullptr; return S_OK; }
    METHOD put_AdditionalBrowserArguments(LPCWSTR) override { return E_NOTIMPL; }
    METHOD get_Language(LPWSTR* v) override { *v = nullptr; return S_OK; }
    METHOD put_Language(LPCWSTR) override { return E_NOTIMPL; }
    METHOD get_TargetCompatibleBrowserVersion(LPWSTR* v) override { *v = copyText(L"100.0.1185.39"); return S_OK; }
    METHOD put_TargetCompatibleBrowserVersion(LPCWSTR) override { return E_NOTIMPL; }
    METHOD get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* v) override { *v = FALSE; return S_OK; }
    METHOD put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return E_NOTIMPL; }
};
#undef METHOD

std::wstring take(LPWSTR s)
{
    std::wstring r = s ? s : L"";
    CoTaskMemFree(s);
    return r;
}

// Folder of the installed runtime, for all users or only for this one.
std::wstring runtimeFolder(std::wstring* version)
{
    const wchar_t* id = L"{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}";
    struct { HKEY root; const wchar_t* path; } places[] = {
        {HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\"},
        {HKEY_CURRENT_USER, L"Software\\Microsoft\\EdgeUpdate\\Clients\\"},
    };
    for (auto& p : places) {
        auto read = [&](const wchar_t* name) {
            wchar_t v[MAX_PATH] = L"";
            DWORD size = sizeof(v);
            RegGetValueW(p.root, (std::wstring(p.path) + id).c_str(), name, RRF_RT_REG_SZ, nullptr, v, &size);
            return std::wstring(v);
        };
        std::wstring pv = read(L"pv"), location = read(L"location");
        if (pv.empty() || pv == L"0.0.0.0" || location.empty())
            continue;
        std::wstring folder = location + L"\\" + pv;
        if (GetFileAttributesW((folder + L"\\EBWebView").c_str()) == INVALID_FILE_ATTRIBUTES)
            continue;
        if (version)
            *version = pv;
        return folder;
    }
    return {};
}

const wchar_t kOrigin[] = L"https://jamesdsp.example/";
bool ours(const std::wstring& url) { return url.compare(0, wcslen(kOrigin), kOrigin) == 0; }

} // namespace

struct WebView::Impl : std::enable_shared_from_this<Impl> {
    HWND parent = nullptr;
    std::wstring folder;
    COLORREF background = 0;
    Events events;
    ComPtr<IWvController> controller;
    ComPtr<IWebView> view;
    bool closed = false;

    void fail(HRESULT r)
    {
        if (!closed && events.failed)
            events.failed(FAILED(r) ? r : E_FAIL);
    }
    void start(const std::wstring& cache)
    {
        std::wstring runtime = runtimeFolder(nullptr);
        if (runtime.empty())
            return fail(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
        HMODULE dll = LoadLibraryExW((runtime + L"\\EBWebView\\x64\\EmbeddedBrowserWebView.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        using Create = HRESULT(STDMETHODCALLTYPE*)(bool, int, PCWSTR, IUnknown*, IWvEnvironmentHandler*);
        auto create = dll ? (Create)GetProcAddress(dll, "CreateWebViewEnvironmentWithOptionsInternal") : nullptr;
        if (!create)
            return fail(HRESULT_FROM_WIN32(GetLastError()));
        auto self = shared_from_this();
        ComPtr<IWvOptions> options = new Options;
        HRESULT r = create(true, 0, cache.c_str(), options.Get(), handler<IWvEnvironmentHandler, HRESULT, IWvEnvironment*>([self](HRESULT r, IWvEnvironment* e) {
            if (self->closed)
                return;
            if (FAILED(r) || !e)
                return self->fail(r);
            r = e->CreateCoreWebView2Controller(self->parent, handler<IWvControllerHandler, HRESULT, IWvController*>([self](HRESULT r, IWvController* c) {
                if (self->closed) {
                    if (c)
                        c->Close();
                    return;
                }
                self->ready(r, c);
            }).Get());
            if (FAILED(r))
                self->fail(r);
        }).Get());
        if (FAILED(r))
            fail(r);
    }
    void ready(HRESULT r, IWvController* c)
    {
        if (FAILED(r) || !c)
            return fail(r);
        controller = c;
        ComPtr<IWvController2> c2;
        if (SUCCEEDED(controller.As(&c2)))
            c2->put_DefaultBackgroundColor({255, GetRValue(background), GetGValue(background), GetBValue(background)});
        ComPtr<IWebView3> v3;
        ComPtr<IWvSettings> s;
        if (FAILED(r = controller->get_CoreWebView2(&view)) || FAILED(r = view.As(&v3)) || FAILED(r = view->get_Settings(&s)))
            return fail(r);
        s->put_IsStatusBarEnabled(FALSE);
        s->put_IsBuiltInErrorPageEnabled(FALSE);
        s->put_AreHostObjectsAllowed(FALSE);
        s->put_IsZoomControlEnabled(TRUE);
        s->put_AreDevToolsEnabled(GetEnvironmentVariableW(L"JAMESDSP_DEVTOOLS", nullptr, 0) > 0);
        if (FAILED(r = v3->SetVirtualHostNameToFolderMapping(L"jamesdsp.example", folder.c_str(), 0)))
            return fail(r);
        std::weak_ptr<Impl> weak = shared_from_this();
        EventToken t;
        view->add_WebMessageReceived(handler<IWvMessageHandler, IWebView*, IWvMessageArgs*>([weak](IWebView*, IWvMessageArgs* a) {
            LPWSTR source = nullptr, json = nullptr;
            auto self = weak.lock();
            if (!self || self->closed || FAILED(a->get_Source(&source)) || !ours(take(source)) || FAILED(a->get_WebMessageAsJson(&json)))
                return;
            self->events.message(toUtf8(take(json)));
        }).Get(), &t);
        view->add_NavigationStarting(handler<IWvNavigationHandler, IWebView*, IWvNavigationArgs*>([weak](IWebView*, IWvNavigationArgs* a) {
            LPWSTR p = nullptr;
            a->get_Uri(&p);
            std::wstring url = take(p);
            if (ours(url))
                return;
            a->put_Cancel(TRUE);
            if (auto self = weak.lock())
                self->events.link(url);
        }).Get(), &t);
        view->add_NewWindowRequested(handler<IWvWindowHandler, IWebView*, IWvWindowArgs*>([weak](IWebView*, IWvWindowArgs* a) {
            LPWSTR p = nullptr;
            a->get_Uri(&p);
            std::wstring url = take(p);
            a->put_Handled(TRUE);
            if (auto self = weak.lock())
                self->events.link(url);
        }).Get(), &t);
        view->add_ProcessFailed(handler<IWvFailedHandler, IWebView*, IUnknown*>([weak](IWebView*, IUnknown*) {
            if (auto self = weak.lock())
                self->fail(E_ABORT);
        }).Get(), &t);
        resize();
        controller->put_IsVisible(TRUE);
        view->Navigate((std::wstring(kOrigin) + L"index.html").c_str());
        controller->MoveFocus(0);
    }
    void resize()
    {
        RECT r;
        if (controller && GetClientRect(parent, &r))
            controller->put_Bounds(r);
    }
};

WebView::WebView() = default;
WebView::~WebView() { close(); }

void WebView::create(HWND parent, const std::wstring& folder, const std::wstring& cache, COLORREF background, Events events)
{
    close();
    impl_ = std::make_shared<Impl>();
    impl_->parent = parent;
    impl_->folder = folder;
    impl_->background = background;
    impl_->events = std::move(events);
    auto keep = impl_; // failed() may close this object
    keep->start(cache);
}
void WebView::close()
{
    if (!impl_)
        return;
    impl_->closed = true;
    if (impl_->controller)
        impl_->controller->Close();
    impl_->view.Reset();
    impl_->controller.Reset();
    impl_.reset();
}
bool WebView::alive() const { return impl_ != nullptr; }
void WebView::resize() { if (impl_) impl_->resize(); }
void WebView::focus() { if (impl_ && impl_->controller) impl_->controller->MoveFocus(0); }
void WebView::moved() { if (impl_ && impl_->controller) impl_->controller->NotifyParentWindowPositionChanged(); }
void WebView::send(const std::string& json) { if (impl_ && impl_->view) impl_->view->PostWebMessageAsJson(toWide(json).c_str()); }
std::wstring WebView::installedVersion() { std::wstring v; runtimeFolder(&v); return v; }
