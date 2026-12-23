// The program: window, icon next to the clock, settings and the requests of
// the interface. Everything here runs in the main thread.
#pragma once
#include "AudioControl.h"
#include "Files.h"
#include "WebView.h"
#include <shellapi.h>
#include <deque>

inline constexpr wchar_t kWindowClass[] = L"JamesDSPWindow";
inline constexpr UINT kShowWindow = WM_APP + 10, kQuitProgram = WM_APP + 11; // from another copy of the program

class App {
public:
    App(HINSTANCE instance, bool hidden);
    ~App();
    int run();

private:
    using Reply = std::function<void(Json result, std::string error)>;

    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT message, WPARAM w, LPARAM l);
    void post(std::function<void()> task); // from any thread to this one
    void show();
    void hide();
    void openView();
    void quit();
    void trayIcon(bool add);
    void trayMenu();
    void savePlacement();
    void paintFrame();

    void received(const std::string& json);
    Json request(const std::string& method, const Json& p);
    Json files(const std::string& method, const Json& p);
    void setApo(bool install, const std::wstring& device, Reply reply);
    void send(const char* event, Json data);
    void engineEvent(const jdsp::Event& e);

    void changeSound(const Json& values);
    void changeApp(const Json& values);
    void saveSound();     // audio.conf and the active profile
    void saveApp();
    void applyChoices();
    void devicesChanged();
    void followProfile(); // the output changed
    std::wstring profilePath(const std::wstring& guid) const;
    void reloadLibraries();
    void setAutostart(bool on);
    std::string text(const char* key);
    std::string systemLanguage() const;
    bool systemDark() const;

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HICON icon_ = nullptr;
    UINT taskbarCreated_ = 0;
    std::mutex tasksLock_;
    std::deque<std::function<void()>> tasks_;
    WebView view_;
    bool viewReady_ = false, quitting_ = false, installing_ = false;
    int viewFailures_ = 0;

    jdsp::Settings sound_, app_;
    long version_ = 0;
    std::wstring profile_; // guid of the output whose settings are in use
    Json words_;
    std::string wordsLanguage_;
    std::unique_ptr<AudioControl> audio_;
};
