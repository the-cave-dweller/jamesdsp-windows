// Shows the interface in the WebView2 of Windows and exchanges messages.
#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <string>

class WebView {
public:
    struct Events {
        std::function<void(const std::string& json)> message;
        std::function<void(const std::wstring& url)> link; // a page of outside
        std::function<void(HRESULT)> failed;               // could not start, or it died
    };
    WebView();
    ~WebView();
    // Starts in the background. folder holds index.html.
    void create(HWND parent, const std::wstring& folder, const std::wstring& cache, COLORREF background, Events events);
    void close();
    bool alive() const;
    void resize();
    void focus();
    void moved(); // the window changed its place
    void send(const std::string& json);
    static std::wstring installedVersion(); // empty when there is no runtime

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
