#include "ApoSetup.h"
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winsvc.h>
#include <algorithm>
#include <cstdarg>
#include <cwctype>
#include <memory>

namespace {

const std::wstring kRender = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\";
const std::wstring kAudio = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Audio";
const std::wstring kClass = L"SOFTWARE\\Classes\\CLSID\\" JAMESDSP_APO_CLSID_TEXT;
const std::wstring kApoClass = L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\" JAMESDSP_APO_CLSID_TEXT;
const std::wstring kOurs = L"SOFTWARE\\JamesDSP";
const std::wstring kBackup = kOurs + L"\\Endpoints\\";
const wchar_t kProtection[] = L"DisableProtectedAudioDG";

struct Key {
    HKEY h = nullptr;
    ~Key() { if (h) RegCloseKey(h); }
    explicit operator bool() const { return h != nullptr; }
};

LONG openRead(const std::wstring& path, Key& k)
{
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &k.h);
}

// The keys of the outputs belong to the audio services and administrators
// cannot create values in all of them. The right to restore backups opens them
// without changing their owner or their permissions.
LONG openWrite(const std::wstring& path, Key& k)
{
    LONG r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, REG_OPTION_BACKUP_RESTORE, KEY_ALL_ACCESS | KEY_WOW64_64KEY,
                             nullptr, &k.h, nullptr);
    if (r != ERROR_SUCCESS)
        r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, nullptr, &k.h, nullptr);
    return r;
}

bool enablePrivilege(const wchar_t* name)
{
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return false;
    TOKEN_PRIVILEGES p{};
    p.PrivilegeCount = 1;
    p.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    bool ok = LookupPrivilegeValueW(nullptr, name, &p.Privileges[0].Luid)
           && AdjustTokenPrivileges(token, FALSE, &p, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok;
}

std::wstring lower(std::wstring s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
    return s;
}

RegValue decode(DWORD type, const std::vector<BYTE>& data)
{
    RegValue v;
    v.type = type;
    if (type != REG_SZ && type != REG_EXPAND_SZ && type != REG_MULTI_SZ) {
        v.raw = data;
        return v;
    }
    std::wstring all((const wchar_t*)data.data(), data.size() / 2), item;
    for (wchar_t c : all) {
        if (c) {
            item += c;
        } else {
            if (!item.empty())
                v.text.push_back(item);
            item.clear();
        }
    }
    if (!item.empty())
        v.text.push_back(item);
    return v;
}

RegValues readValues(const std::wstring& path)
{
    RegValues all;
    Key k;
    if (openRead(path, k) != ERROR_SUCCESS)
        return all;
    for (DWORD i = 0;; i++) {
        wchar_t name[512];
        DWORD n = 512, type = 0, size = 0;
        LONG r = RegEnumValueW(k.h, i, name, &n, nullptr, &type, nullptr, &size);
        if (r == ERROR_NO_MORE_ITEMS)
            break;
        if (r != ERROR_SUCCESS)
            continue;
        std::vector<BYTE> data(size + 2, 0);
        if (RegQueryValueExW(k.h, name, nullptr, &type, data.data(), &size) == ERROR_SUCCESS) {
            data.resize(size);
            all[lower(name)] = decode(type, data);
        }
    }
    return all;
}

LONG writeValue(HKEY k, const std::wstring& name, const RegValue& v)
{
    if (v.type == REG_SZ || v.type == REG_EXPAND_SZ) {
        std::wstring t = v.text.empty() ? L"" : v.text[0];
        return RegSetValueExW(k, name.c_str(), 0, v.type, (const BYTE*)t.c_str(), (DWORD)(t.size() + 1) * 2);
    }
    if (v.type == REG_MULTI_SZ) {
        std::wstring t;
        for (auto& s : v.text)
            t += s + L'\0';
        t += L'\0';
        return RegSetValueExW(k, name.c_str(), 0, v.type, (const BYTE*)t.c_str(), (DWORD)t.size() * 2);
    }
    return RegSetValueExW(k, name.c_str(), 0, v.type, v.raw.data(), (DWORD)v.raw.size());
}

RegValue text(const std::wstring& t) { return {REG_SZ, {t}, {}}; }
RegValue number(DWORD n)
{
    RegValue v;
    v.type = REG_DWORD;
    v.raw.assign((BYTE*)&n, (BYTE*)&n + 4);
    return v;
}
DWORD asNumber(const RegValues& all, const std::wstring& name, DWORD fallback)
{
    auto it = all.find(lower(name));
    return it != all.end() && it->second.raw.size() == 4 ? *(const DWORD*)it->second.raw.data() : fallback;
}

void log(const wchar_t* format, ...)
{
    wchar_t line[1024];
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(line, _TRUNCATE, format, args);
    va_end(args);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t stamp[40];
    swprintf_s(stamp, L"%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::string bytes = toUtf8(std::wstring(stamp) + line + L"\r\n");
    HANDLE f = CreateFileW(apoLogPath().c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD n;
        WriteFile(f, bytes.data(), (DWORD)bytes.size(), &n, nullptr);
        CloseHandle(f);
    }
}

std::wstring show(const RegValue& v)
{
    std::wstring s;
    for (auto& t : v.text)
        s += (s.empty() ? L"" : L", ") + t;
    for (BYTE b : v.raw) {
        wchar_t x[4];
        swprintf_s(x, L"%02x ", b);
        s += x;
    }
    return s;
}

std::wstring programFolder()
{
    PWSTR p = nullptr;
    std::wstring r = L"C:\\Program Files";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFiles, 0, nullptr, &p)))
        r = p;
    CoTaskMemFree(p);
    return r + L"\\JamesDSP";
}

// Only a GUID may reach a path of the registry.
bool isGuid(const std::wstring& g)
{
    CLSID id;
    return g.size() == 38 && SUCCEEDED(CLSIDFromString(g.c_str(), &id));
}

DWORD waitService(SC_HANDLE s, DWORD wanted)
{
    SERVICE_STATUS st{};
    for (int i = 0; i < 150; i++) {
        if (!QueryServiceStatus(s, &st))
            return GetLastError();
        if (st.dwCurrentState == wanted)
            return ERROR_SUCCESS;
        Sleep(100);
    }
    return ERROR_SERVICE_REQUEST_TIMEOUT;
}

// The audio engine reads the effects of an output when it starts.
DWORD restartAudio()
{
    SC_HANDLE m = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!m)
        return GetLastError();
    DWORD error = ERROR_SUCCESS;
    std::vector<std::wstring> dependents;
    SC_HANDLE s = OpenServiceW(m, L"Audiosrv", SERVICE_STOP | SERVICE_START | SERVICE_QUERY_STATUS | SERVICE_ENUMERATE_DEPENDENTS);
    if (!s) {
        error = GetLastError();
    } else {
        DWORD needed = 0, count = 0;
        EnumDependentServicesW(s, SERVICE_ACTIVE, nullptr, 0, &needed, &count);
        std::vector<BYTE> buffer(needed + 1);
        auto* list = (ENUM_SERVICE_STATUSW*)buffer.data();
        if (needed && EnumDependentServicesW(s, SERVICE_ACTIVE, list, needed, &needed, &count))
            for (DWORD i = 0; i < count; i++)
                dependents.push_back(list[i].lpServiceName);
        SERVICE_STATUS st{};
        for (auto& name : dependents)
            if (SC_HANDLE d = OpenServiceW(m, name.c_str(), SERVICE_STOP | SERVICE_QUERY_STATUS)) {
                if (ControlService(d, SERVICE_CONTROL_STOP, &st))
                    waitService(d, SERVICE_STOPPED);
                CloseServiceHandle(d);
            }
        if (!ControlService(s, SERVICE_CONTROL_STOP, &st) && GetLastError() != ERROR_SERVICE_NOT_ACTIVE)
            error = GetLastError();
        else
            error = waitService(s, SERVICE_STOPPED);
        // Whatever happened, never leave the computer without sound. A service
        // that is still stopping answers "already running" and then stops, so
        // keep asking until it runs.
        DWORD started = ERROR_SERVICE_REQUEST_TIMEOUT;
        for (int i = 0; i < 450 && started; i++) {
            SERVICE_STATUS now{};
            if (QueryServiceStatus(s, &now) && now.dwCurrentState == SERVICE_RUNNING) {
                started = ERROR_SUCCESS;
            } else {
                if (now.dwCurrentState == SERVICE_STOPPED && !StartServiceW(s, 0, nullptr)
                    && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
                    started = GetLastError();
                Sleep(100);
            }
        }
        if (started)
            error = started;
        for (auto it = dependents.rbegin(); it != dependents.rend(); ++it)
            if (SC_HANDLE d = OpenServiceW(m, it->c_str(), SERVICE_START)) {
                StartServiceW(d, 0, nullptr);
                CloseServiceHandle(d);
            }
        CloseServiceHandle(s);
    }
    CloseServiceHandle(m);
    log(L"audio service restarted: %lu", error);
    return error;
}

DWORD applyPlan(const std::wstring& path, const FxPlan& plan)
{
    if (plan.write.empty() && plan.erase.empty())
        return ERROR_SUCCESS;
    Key k;
    LONG r = openWrite(path, k);
    for (auto it = plan.write.begin(); r == ERROR_SUCCESS && it != plan.write.end(); ++it) {
        r = writeValue(k.h, it->first, it->second);
        log(L"  write %s = %s: %ld", it->first.c_str(), show(it->second).c_str(), r);
    }
    for (auto it = plan.erase.begin(); r == ERROR_SUCCESS && it != plan.erase.end(); ++it) {
        r = RegDeleteValueW(k.h, it->c_str());
        log(L"  erase %s: %ld", it->c_str(), r);
        if (r == ERROR_FILE_NOT_FOUND)
            r = ERROR_SUCCESS;
    }
    return (DWORD)r;
}

DWORD placeDll(const std::wstring& source, std::wstring& target)
{
    const std::wstring folder = programFolder();
    target = folder + L"\\JamesDspApo.dll";
    CreateDirectoryW(folder.c_str(), nullptr);
    std::string a, b;
    if (!readFile(source, a))
        return ERROR_FILE_NOT_FOUND;
    if (readFile(target, b) && a == b)
        return ERROR_SUCCESS;
    // The audio engine may be using the old one: it can be renamed, not written.
    if (!b.empty()) {
        std::wstring old = target + L"." + std::to_wstring(GetTickCount64()) + L".old";
        if (MoveFileExW(target.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING))
            MoveFileExW(old.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }
    return CopyFileW(source.c_str(), target.c_str(), FALSE) ? ERROR_SUCCESS : GetLastError();
}

DWORD registerDll(const std::wstring& dll)
{
    Key a, b, c;
    LONG r = openWrite(kClass, a);
    if (r == ERROR_SUCCESS) r = writeValue(a.h, L"", text(L"JamesDSP"));
    if (r == ERROR_SUCCESS) r = openWrite(kClass + L"\\InprocServer32", b);
    if (r == ERROR_SUCCESS) r = writeValue(b.h, L"", text(dll));
    if (r == ERROR_SUCCESS) r = writeValue(b.h, L"ThreadingModel", text(L"Both"));
    if (r == ERROR_SUCCESS) r = openWrite(kApoClass, c);
    const std::pair<const wchar_t*, RegValue> values[] = {
        {L"FriendlyName", text(L"JamesDSP")}, {L"Copyright", text(L"GPL-3.0")}, {L"MajorVersion", number(1)},
        {L"MinorVersion", number(0)}, {L"Flags", number(0xf)}, {L"MinInputConnections", number(1)},
        {L"MaxInputConnections", number(1)}, {L"MinOutputConnections", number(1)}, {L"MaxOutputConnections", number(1)},
        {L"MaxInstances", number(0xffffffff)}, {L"NumAPOInterfaces", number(1)},
        {L"APOInterface0", text(L"{5FA00F27-ADD6-499A-8A9D-6B98521FA75B}")}};
    for (auto& v : values)
        if (r == ERROR_SUCCESS)
            r = writeValue(c.h, v.first, v.second);
    return (DWORD)r;
}

std::vector<std::wstring> backedUp()
{
    std::vector<std::wstring> list;
    Key k;
    if (openRead(kOurs + L"\\Endpoints", k) == ERROR_SUCCESS)
        for (DWORD i = 0;; i++) {
            wchar_t name[128];
            DWORD n = 128;
            if (RegEnumKeyExW(k.h, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                break;
            list.push_back(name);
        }
    return list;
}

DWORD removeFrom(const std::wstring& guid)
{
    const std::wstring path = kRender + guid + L"\\FxProperties";
    RegValues saved = readValues(kBackup + guid + L"\\Original");
    std::vector<std::wstring> touched;
    for (auto& v : readValues(kBackup + guid + L"\\Touched"))
        touched.push_back(v.first);
    log(L"remove from %s", guid.c_str());
    DWORD e = applyPlan(path, planFxRemove(readValues(path), saved, touched));
    if (e == ERROR_SUCCESS)
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, (kBackup + guid).c_str());
    return e;
}

// No output uses the effect: leave Windows as it was before the first install.
void forget()
{
    // Without the note of how it was, the install never got to change it.
    RegValues ours = readValues(kOurs);
    if (ours.count(L"protectionbefore") && asNumber(ours, L"ProtectionBefore", 0) == 0) {
        Key a;
        if (openWrite(kAudio, a) == ERROR_SUCCESS)
            log(L"  %s removed: %ld", kProtection, RegDeleteValueW(a.h, kProtection));
    }
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kClass.c_str());
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kApoClass.c_str());
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kOurs.c_str());
}

void deleteDll()
{
    const std::wstring dll = programFolder() + L"\\JamesDspApo.dll";
    if (!DeleteFileW(dll.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
        MoveFileExW(dll.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

DWORD install(const std::wstring& guid, const std::wstring& source)
{
    const std::wstring path = kRender + guid + L"\\FxProperties";
    std::wstring dll;
    DWORD e = placeDll(source, dll);
    log(L"  library: %lu", e);
    if (!e)
        e = registerDll(dll);
    if (e)
        return e;

    // Windows only loads effects signed by Microsoft while this is not set.
    RegValues ours = readValues(kOurs), audio = readValues(kAudio);
    Key k, a;
    if (LONG r = openWrite(kOurs, k))
        return (DWORD)r;
    LONG r = ERROR_SUCCESS;
    if (!ours.count(L"protectionbefore"))
        r = writeValue(k.h, L"ProtectionBefore", number(asNumber(audio, kProtection, 0)));
    writeValue(k.h, L"Version", text(TEXT(JDSP_VERSION)));
    if (r == ERROR_SUCCESS)
        r = openWrite(kAudio, a);
    if (r == ERROR_SUCCESS)
        r = writeValue(a.h, kProtection, number(1));
    log(L"  %s = 1: %ld", kProtection, r);
    if (r)
        return (DWORD)r;

    RegValues values = readValues(path);
    FxPlan plan = planFxInstall(values);
    // The first copy is the good one: later installs must not overwrite it.
    if (!plan.write.empty() && !fxContainsUs(values)) {
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, (kBackup + guid).c_str());
        {
            Key original, touched, info;
            r = openWrite(kBackup + guid, info);
            if (!r) r = openWrite(kBackup + guid + L"\\Original", original);
            if (!r) r = openWrite(kBackup + guid + L"\\Touched", touched);
            if (!r) r = writeValue(info.h, L"ReplacesVendor", number(plan.replacesVendor));
            for (auto& w : plan.write) {
                if (!r) r = writeValue(touched.h, w.first, text(L"1"));
                auto before = values.find(w.first);
                if (!r && before != values.end())
                    r = writeValue(original.h, w.first, before->second);
            }
        }
        log(L"  copy of the previous values: %ld", r);
        if (r) {
            RegDeleteTreeW(HKEY_LOCAL_MACHINE, (kBackup + guid).c_str()); // half a copy restores nothing
            return (DWORD)r;
        }
    }
    e = applyPlan(path, plan);
    if (e) {
        removeFrom(guid);
        return e;
    }
    return restartAudio();
}

} // namespace

// Not in ProgramData: anybody can create files there, and this one is written
// by an administrator.
std::wstring apoLogPath() { return programFolder() + L"\\setup.log"; }

bool apoOutdated(const std::wstring& dllSource)
{
    std::string a, b;
    return readFile(dllSource, a) && readFile(programFolder() + L"\\JamesDspApo.dll", b) && a != b;
}

ApoState apoState(const std::vector<std::wstring>& guids)
{
    ApoState s;
    USHORT process = 0, native = 0;
    if (IsWow64Process2(GetCurrentProcess(), &process, &native))
        s.supported = native == IMAGE_FILE_MACHINE_AMD64;
    RegValues server = readValues(kClass + L"\\InprocServer32");
    auto dll = server.find(L"");
    if (dll != server.end() && !dll->second.text.empty())
        s.registered = GetFileAttributesW(dll->second.text[0].c_str()) != INVALID_FILE_ATTRIBUTES;
    s.protectionOff = asNumber(readValues(kAudio), kProtection, 0) != 0;
    RegValues ours = readValues(kOurs);
    if (ours.count(L"version") && !ours[L"version"].text.empty())
        s.version = ours[L"version"].text[0];
    const auto expected = backedUp();
    for (auto& guid : guids) {
        ApoEndpointState e;
        e.guid = guid;
        RegValues values = readValues(kRender + guid + L"\\FxProperties");
        e.installed = fxContainsUs(values);
        for (auto& g : expected)
            e.expected = e.expected || _wcsicmp(g.c_str(), guid.c_str()) == 0;
        e.replacesVendor = e.installed ? asNumber(readValues(kBackup + guid), L"ReplacesVendor", 0) != 0
                                       : planFxInstall(values).replacesVendor;
        s.endpoints.push_back(e);
    }
    return s;
}

std::wstring apoDescribeInstall(const std::wstring& guid)
{
    FxPlan plan = planFxInstall(readValues(kRender + guid + L"\\FxProperties"));
    std::wstring out = L"place: " + plan.place + (plan.replacesVendor ? L" (replaces an effect of the maker)\n" : L"\n");
    for (auto& w : plan.write)
        out += L"write " + w.first + L" = " + show(w.second) + L"\n";
    for (auto& e : plan.erase)
        out += L"erase " + e + L"\n";
    return out;
}

DWORD apoInstall(const std::wstring& guid, const std::wstring& source)
{
    if (!isGuid(guid))
        return ERROR_INVALID_PARAMETER;
    enablePrivilege(L"SeBackupPrivilege");
    enablePrivilege(L"SeRestorePrivilege");
    const std::wstring path = kRender + guid + L"\\FxProperties";
    Key endpoint;
    if (openRead(kRender + guid, endpoint) != ERROR_SUCCESS)
        return ERROR_NOT_FOUND;
    CreateDirectoryW(programFolder().c_str(), nullptr);
    log(L"install in %s", guid.c_str());

    DWORD e = install(guid, source);
    // It failed before any output got the effect: the protection of Windows
    // and the registered library must not stay changed for nothing.
    if (e && backedUp().empty() && !fxContainsUs(readValues(path))) {
        log(L"  failed (%lu) with no output using the effect: undone", e);
        forget();
        deleteDll();
    }
    return e;
}

DWORD apoRemove(const std::wstring& guid)
{
    if (!guid.empty() && !isGuid(guid))
        return ERROR_INVALID_PARAMETER;
    enablePrivilege(L"SeBackupPrivilege");
    enablePrivilege(L"SeRestorePrivilege");
    DWORD error = ERROR_SUCCESS;
    for (auto& g : guid.empty() ? backedUp() : std::vector<std::wstring>{guid})
        if (DWORD e = removeFrom(g))
            error = e;
    if (error)
        return error;
    if (backedUp().empty()) {
        // It was the last output.
        forget();
    }
    error = restartAudio();
    if (backedUp().empty()) {
        deleteDll();
        if (!error) { // nothing to explain: leave no trace
            DeleteFileW(apoLogPath().c_str());
            RemoveDirectoryW(programFolder().c_str());
        }
    }
    return error;
}

DWORD runElevated(HWND owner, const std::wstring& arguments)
{
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    SHELLEXECUTEINFOW x{sizeof x};
    x.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    x.hwnd = owner;
    x.lpVerb = L"runas";
    x.lpFile = self;
    x.lpParameters = arguments.c_str();
    x.nShow = SW_HIDE;
    if (!ShellExecuteExW(&x))
        return GetLastError(); // ERROR_CANCELLED when the user says no
    WaitForSingleObject(x.hProcess, INFINITE);
    DWORD code = ERROR_GEN_FAILURE;
    GetExitCodeProcess(x.hProcess, &code);
    CloseHandle(x.hProcess);
    return code;
}
