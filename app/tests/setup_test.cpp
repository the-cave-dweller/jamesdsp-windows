// The logic that edits the effects of an output, on made-up settings; and what
// it would do on this computer, without doing it.
#include "ApoSetup.h"
#include "AudioDevices.h"
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static const std::wstring FX = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},", US = JAMESDSP_APO_CLSID_TEXT;
static RegValue sz(const wchar_t* t) { return {REG_SZ, {t}, {}}; }
static const wchar_t A[] = L"{AAAAAAAA-0000-0000-0000-000000000001}", B[] = L"{AAAAAAAA-0000-0000-0000-000000000002}",
                     C[] = L"{AAAAAAAA-0000-0000-0000-000000000003}", NONE[] = L"{00000000-0000-0000-0000-000000000000}";

static RegValues applied(RegValues v, const FxPlan& p)
{
    for (auto& w : p.write) v[w.first] = w.second;
    for (auto& e : p.erase) v.erase(e);
    return v;
}

// Installing and removing has to give back exactly what there was.
static FxPlan roundTrip(const char* name, const RegValues& before)
{
    FxPlan in = planFxInstall(before);
    RegValues after = applied(before, in), original;
    std::vector<std::wstring> touched;
    for (auto& w : in.write) {
        touched.push_back(w.first);
        if (before.count(w.first))
            original[w.first] = before.at(w.first);
    }
    check(fxContainsUs(after), (std::string(name) + ": installed").c_str());
    check(planFxInstall(after).write.empty(), (std::string(name) + ": twice is once").c_str());
    check(applied(after, planFxRemove(after, original, touched)) == before, (std::string(name) + ": removed, as before").c_str());
    return in;
}

int wmain()
{
    FxPlan p = roundTrip("no effects", {});
    check(p.write[FX + L"7"].text[0] == US && p.write.count(FX + L"0") && !p.replacesVendor, "  takes the endpoint place");
    p = roundTrip("Windows effects", {{FX + L"0", sz(NONE)}, {FX + L"5", sz(A)}, {FX + L"6", sz(B)}});
    check(p.write[FX + L"7"].text[0] == US && !p.write.count(FX + L"5") && !p.write.count(FX + L"6"), "  keeps them");
    p = roundTrip("endpoint in use", {{FX + L"5", sz(A)}, {FX + L"7", sz(C)}});
    check(p.write[FX + L"6"].text[0] == US && !p.write.count(FX + L"7") && !p.replacesVendor, "  uses the mode place");
    p = roundTrip("all in use", {{FX + L"5", sz(A)}, {FX + L"6", sz(B)}, {FX + L"7", sz(C)}});
    check(p.write[FX + L"7"].text[0] == US && p.replacesVendor, "  replaces one and says so");
    p = roundTrip("empty places", {{FX + L"6", sz(NONE)}, {FX + L"7", sz(NONE)}});
    check(p.write[FX + L"7"].text[0] == US && !p.replacesVendor, "  a null effect is a free place");
    p = roundTrip("Windows 7 places", {{FX + L"1", sz(A)}, {FX + L"2", sz(B)}});
    check(p.write[FX + L"5"].text[0] == A && p.write[FX + L"6"].text[0] == B, "  moves them to the new ones");
    p = roundTrip("lists", {{FX + L"13", {REG_MULTI_SZ, {A}, {}}}, {FX + L"15", {REG_MULTI_SZ, {B, C}, {}}}});
    check(p.write[FX + L"15"].text == std::vector<std::wstring>({B, C, US}), "  joins the end of the list");
    p = roundTrip("lists, single endpoint effect", {{FX + L"13", {REG_MULTI_SZ, {A}, {}}}, {FX + L"7", sz(C)}});
    check(p.write[FX + L"15"].text == std::vector<std::wstring>({C, US}), "  the new list keeps the effect of the maker");
    p = roundTrip("enhancements off", {{L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5", {REG_DWORD, {}, {1, 0, 0, 0}}}});
    check(p.write[L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5"].raw[0] == 0, "  turns them on");
    RegValues driver = {{FX + L"7", sz(C)}};
    check(planFxRemove(driver, {}, {FX + L"7"}).erase.empty(), "a new driver is not undone");

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    AudioDevices devices([] {});
    std::vector<std::wstring> guids;
    for (auto& d : devices.outputs()) {
        guids.push_back(endpointGuid(d.id));
        std::printf("--- %s\n%s", toUtf8(d.name).c_str(), toUtf8(apoDescribeInstall(guids.back())).c_str());
    }
    ApoState s = apoState(guids);
    std::printf("--- supported %d, registered %d, protection off %d\n", s.supported, s.registered, s.protectionOff);
    for (auto& e : s.endpoints)
        std::printf("    %s installed %d expected %d replaces %d\n", toUtf8(e.guid).c_str(), e.installed, e.expected, e.replacesVendor);
    std::printf("%s: %d failures\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
