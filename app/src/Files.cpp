#include "Files.h"
#include <knownfolders.h>
#include <sddl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <mutex>

using Microsoft::WRL::ComPtr;

std::string windowsMessage(DWORD error)
{
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
                   (LPWSTR)&text, 0, nullptr);
    std::wstring s = text ? text : L"";
    LocalFree(text);
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    wchar_t code[24];
    swprintf_s(code, error > 0xFFFF ? L" (0x%08lX)" : L" (%lu)", error);
    return toUtf8(s + code);
}
void failWith(DWORD error) { throw UserError(windowsMessage(error)); }

namespace {

std::wstring known(REFKNOWNFOLDERID id)
{
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p)))
        r = p;
    CoTaskMemFree(p);
    return r;
}

std::wstring ownFolder(REFKNOWNFOLDERID id, const wchar_t* variable)
{
    wchar_t v[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(variable, v, MAX_PATH); // tests
    std::wstring path = n > 0 && n < MAX_PATH ? std::wstring(v) : known(id) + L"\\JamesDSP";
    CreateDirectoryW(path.c_str(), nullptr);
    return path;
}

std::wstring lower(std::wstring s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
    return s;
}
bool endsWith(const std::wstring& name, const std::wstring& extension)
{
    return name.size() > extension.size() && lower(name).compare(name.size() - extension.size(), extension.size(), extension) == 0;
}
bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Everything that is not a plain file name of Windows is refused: names come
// from presets and backups that other people made.
bool plainName(const std::wstring& n)
{
    if (n.empty() || n.size() > 180 || n.back() == L'.' || n.back() == L' ' || n[0] == L'.')
        return false;
    for (wchar_t c : n)
        if (c < 32 || wcschr(L"\\/:*?\"<>|", c))
            return false;
    std::wstring stem = lower(n.substr(0, n.find(L'.')));
    for (const wchar_t* bad : {L"con", L"prn", L"aux", L"nul"})
        if (stem == bad)
            return false;
    return !(stem.size() == 4 && (stem.compare(0, 3, L"com") == 0 || stem.compare(0, 3, L"lpt") == 0) && iswdigit(stem[3]));
}

} // namespace

std::wstring programDirectory()
{
    std::wstring p(32768, L'\0');
    p.resize(GetModuleFileNameW(nullptr, &p[0], (DWORD)p.size()));
    return p.substr(0, p.find_last_of(L'\\'));
}
std::wstring configFolder()
{
    static const std::wstring p = ownFolder(FOLDERID_RoamingAppData, L"JAMESDSP_CONFIG");
    return p;
}
std::wstring localFolder()
{
    static const std::wstring p = ownFolder(FOLDERID_LocalAppData, L"JAMESDSP_LOCAL");
    return p;
}

void writeFile(const std::wstring& path, const std::string& data)
{
    std::wstring temporary = path + L".new";
    HANDLE f = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        failWith(GetLastError());
    DWORD error = 0, n = 0;
    for (size_t at = 0; !error && at < data.size(); at += n)
        if (!WriteFile(f, data.data() + at, (DWORD)std::min<size_t>(data.size() - at, 1 << 26), &n, nullptr))
            error = GetLastError();
    CloseHandle(f);
    // The effect may be reading the old one at this moment.
    for (int i = 0; !error; i++) {
        if (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
            return;
        error = GetLastError();
        if (i < 20 && (error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED)) {
            Sleep(10);
            error = 0;
        }
    }
    DeleteFileW(temporary.c_str());
    failWith(error);
}

jdsp::Settings loadSettings(const std::wstring& path)
{
    std::string text;
    readFile(path, text);
    return jdsp::Settings::parse(text);
}

void writeLog(const std::string& line)
{
    static std::mutex lock;
    std::lock_guard<std::mutex> g(lock);
    std::wstring path = configFolder() + L"\\app.log";
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) && a.nFileSizeLow > 512 * 1024)
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[40];
    sprintf_s(stamp, "%04d-%02d-%02d %02d:%02d:%02d.%03d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    std::string s = stamp + line + "\r\n";
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return;
    DWORD n;
    WriteFile(f, s.data(), (DWORD)s.size(), &n, nullptr);
    CloseHandle(f);
}

std::string toBase64(const std::string& in)
{
    static const char a[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned v = (unsigned char)in[i] << 16;
        if (i + 1 < in.size()) v |= (unsigned char)in[i + 1] << 8;
        if (i + 2 < in.size()) v |= (unsigned char)in[i + 2];
        out += a[v >> 18];
        out += a[v >> 12 & 63];
        out += i + 1 < in.size() ? a[v >> 6 & 63] : '=';
        out += i + 2 < in.size() ? a[v & 63] : '=';
    }
    return out;
}
bool fromBase64(const std::string& in, std::string& out)
{
    out.clear();
    out.reserve(in.size() / 4 * 3);
    unsigned v = 0, bits = 0;
    for (char c : in) {
        int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (c == '=')
            break;
        if (d < 0)
            return false;
        v = v << 6 | (unsigned)d;
        if ((bits += 6) >= 8)
            out += (char)(v >> (bits -= 8) & 255);
    }
    return true;
}

Library::Library(const std::string& folder)
{
    if (folder == "Convolver") extensions_ = {L".wav", L".irs", L".flac"};
    else if (folder == "DDC") extensions_ = {L".vdc"};
    else if (folder == "Liveprog") extensions_ = {L".eel"};
    else if (folder == "Presets") extensions_ = {L".tar"};
    else throw UserError("Unknown folder");
    path_ = (folder == "Presets" ? configFolder() : dataFolder()) + L"\\" + toWide(folder);
    CreateDirectoryW(path_.c_str(), nullptr);
}
bool Library::accepts(const std::wstring& name) const
{
    return std::any_of(extensions_.begin(), extensions_.end(), [&](auto& e) { return endsWith(name, e); });
}
std::wstring Library::file(const std::string& name) const
{
    std::wstring n = toWide(name);
    if (!plainName(n) || !accepts(n))
        failWith(ERROR_INVALID_NAME);
    return path_ + L"\\" + n;
}
std::vector<Library::File> Library::list() const
{
    std::vector<File> all;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((path_ + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE)
        return all;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && accepts(d.cFileName) && plainName(d.cFileName))
            all.push_back({toUtf8(d.cFileName), d.nFileSizeHigh * 4294967296.0 + d.nFileSizeLow});
    } while (FindNextFileW(h, &d));
    FindClose(h);
    // As the Explorer sorts them: "Preset 2" before "Preset 10".
    std::sort(all.begin(), all.end(), [](auto& a, auto& b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, toWide(a.name).c_str(), -1,
                               toWide(b.name).c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return all;
}
void Library::write(const std::string& name, const std::string& data, bool overwrite) const
{
    std::wstring p = file(name);
    if (!overwrite && exists(p))
        failWith(ERROR_FILE_EXISTS);
    writeFile(p, data);
}
void Library::rename(const std::string& name, const std::string& to) const
{
    if (!MoveFileExW(file(name).c_str(), file(to).c_str(), 0))
        failWith(GetLastError());
}
void Library::copy(const std::string& name, const std::string& to) const
{
    if (!CopyFileW(file(name).c_str(), file(to).c_str(), TRUE))
        failWith(GetLastError());
}
void Library::remove(const std::string& name) const
{
    if (!DeleteFileW(file(name).c_str()))
        failWith(GetLastError());
}
std::string Library::import(const std::wstring& from) const
{
    std::wstring name = from.substr(from.find_last_of(L'\\') + 1), stem = name.substr(0, name.find_last_of(L'.')), extension = name.substr(stem.size());
    for (int i = 2; exists(path_ + L"\\" + name); i++)
        name = stem + L" (" + std::to_wstring(i) + L")" + extension;
    std::string data;
    if (!readFile(from, data))
        failWith(ERROR_READ_FAULT);
    write(toUtf8(name), data, false); // written, not copied: it must inherit the permissions of the folder
    return toUtf8(name);
}

int installAssets(bool overwrite)
{
    std::wstring root = dataFolder();
    if (!exists(root)) {
        // Every user of the computer shares the effect, so they share its files.
        SECURITY_ATTRIBUTES s{sizeof(s)};
        ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;CO)(A;OICI;0x1301bf;;;BU)(A;OICI;0x1200a9;;;LS)",
                                                             SDDL_REVISION_1, &s.lpSecurityDescriptor, nullptr);
        BOOL made = CreateDirectoryW(root.c_str(), &s);
        DWORD error = GetLastError();
        LocalFree(s.lpSecurityDescriptor);
        if (!made)
            failWith(error);
    }
    int copied = 0;
    for (const char* folder : {"Convolver", "DDC", "Liveprog"}) {
        bool fresh = !exists(root + L"\\" + toWide(folder));
        Library to(folder);
        if (!fresh && !overwrite)
            continue;
        std::wstring from = programDirectory() + L"\\assets\\" + toWide(folder);
        WIN32_FIND_DATAW d;
        HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            std::string data;
            if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && to.accepts(d.cFileName) && readFile(from + L"\\" + d.cFileName, data)) {
                to.write(toUtf8(d.cFileName), data, true);
                copied++;
            }
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    return copied;
}

namespace {

void setFilter(IFileDialog* dialog, const std::vector<std::wstring>& extensions)
{
    std::wstring pattern;
    for (auto& e : extensions)
        pattern += (pattern.empty() ? L"*" : L";*") + e;
    if (pattern.empty())
        return;
    COMDLG_FILTERSPEC f{pattern.c_str(), pattern.c_str()};
    dialog->SetFileTypes(1, &f);
}
std::wstring itemPath(IShellItem* item)
{
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)))
        r = p;
    CoTaskMemFree(p);
    return r;
}

} // namespace

std::vector<std::wstring> askOpen(HWND owner, const std::vector<std::wstring>& extensions, bool several)
{
    ComPtr<IFileOpenDialog> dialog;
    std::vector<std::wstring> all;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return all;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | (several ? FOS_ALLOWMULTISELECT : 0));
    setFilter(dialog.Get(), extensions);
    ComPtr<IShellItemArray> items;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResults(&items)))
        return all;
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n; i++) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(items->GetItemAt(i, &item)))
            all.push_back(itemPath(item.Get()));
    }
    return all;
}

std::wstring askSave(HWND owner, const std::wstring& name, const std::vector<std::wstring>& extensions)
{
    ComPtr<IFileSaveDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    setFilter(dialog.Get(), extensions);
    dialog->SetFileName(name.c_str());
    if (!extensions.empty())
        dialog->SetDefaultExtension(extensions[0].c_str() + 1);
    ComPtr<IShellItem> item;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item)))
        return {};
    return itemPath(item.Get());
}
