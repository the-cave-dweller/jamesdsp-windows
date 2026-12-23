#include "FxPlan.h"
#include <algorithm>

namespace {

const std::wstring kFx = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},";
const std::wstring kModes = L"{d3993a3f-99c2-4402-b5ec-a92a0367664b},";
const wchar_t kDefaultMode[] = L"{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}";
const wchar_t kAnyNode[] = L"{00000000-0000-0000-0000-000000000000}";
const std::wstring kDisabled = L"{1da5d803-d492-4edd-8c23-e0c0ffee7f0e},5"; // "disable all enhancements"

enum { Association = 0, LegacyStream = 1, LegacyGlobal = 2, Stream = 5, Mode = 6, Endpoint = 7,
       CompositeStream = 13, CompositeMode = 14, CompositeEndpoint = 15 };

std::wstring fx(int id) { return kFx + std::to_wstring(id); }

bool sameText(const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }

std::vector<std::wstring> effects(const RegValues& v, int id)
{
    auto it = v.find(fx(id));
    std::vector<std::wstring> list;
    if (it != v.end())
        for (auto& t : it->second.text)
            if (!t.empty() && !sameText(t, kAnyNode))
                list.push_back(t);
    return list;
}

RegValue one(const std::wstring& t) { return {REG_SZ, {t}, {}}; }
RegValue many(std::vector<std::wstring> t) { return {REG_MULTI_SZ, std::move(t), {}}; }

} // namespace

bool fxContainsUs(const RegValues& values)
{
    for (int id : {Stream, Mode, Endpoint, CompositeStream, CompositeMode, CompositeEndpoint})
        for (auto& t : effects(values, id))
            if (sameText(t, JAMESDSP_APO_CLSID_TEXT))
                return true;
    return false;
}

FxPlan planFxInstall(const RegValues& values)
{
    FxPlan plan;
    const std::wstring us = JAMESDSP_APO_CLSID_TEXT;
    auto has = [&](int id) { return !effects(values, id).empty(); };
    int modes = Endpoint;

    // Enhancements turned off would turn this one off as well.
    auto off = values.find(kDisabled);
    if (off != values.end() && off->second.type == REG_DWORD
        && std::any_of(off->second.raw.begin(), off->second.raw.end(), [](BYTE b) { return b != 0; }))
        plan.write[kDisabled] = {REG_DWORD, {}, {0, 0, 0, 0}};
    if (fxContainsUs(values))
        return plan;

    if (values.find(fx(Association)) == values.end())
        plan.write[fx(Association)] = one(kAnyNode);

    if (has(CompositeStream) || has(CompositeMode) || has(CompositeEndpoint)) {
        // The maker uses lists: join the end of the one of the endpoint. A list
        // hides the single effect of that place, so a new list starts with it.
        auto list = effects(values, CompositeEndpoint);
        if (list.empty())
            list = effects(values, Endpoint);
        list.push_back(us);
        plan.write[fx(CompositeEndpoint)] = many(list);
        plan.place = L"composite";
    } else if (!has(Endpoint)) {
        plan.write[fx(Endpoint)] = one(us);
        plan.place = L"endpoint";
        // The places of Windows 7 only count while the new ones are empty.
        if (!has(Stream) && !has(Mode)) {
            if (has(LegacyStream))
                plan.write[fx(Stream)] = one(effects(values, LegacyStream)[0]);
            if (has(LegacyGlobal))
                plan.write[fx(Mode)] = one(effects(values, LegacyGlobal)[0]);
        }
    } else if (!has(Mode)) {
        plan.write[fx(Mode)] = one(us);
        plan.place = L"mode";
        modes = Mode;
    } else {
        plan.write[fx(Endpoint)] = one(us);
        plan.place = L"endpoint";
        plan.replacesVendor = true;
    }

    // Each place says in which modes it works; music and most programs use the
    // default one.
    for (int id : {Stream, Mode, Endpoint}) {
        const bool written = plan.write.count(fx(id)) != 0;
        if (id != modes && !written)
            continue;
        const std::wstring name = kModes + std::to_wstring(id);
        auto it = values.find(name);
        std::vector<std::wstring> list = it == values.end() ? std::vector<std::wstring>{} : it->second.text;
        if (std::none_of(list.begin(), list.end(), [](const std::wstring& t) { return sameText(t, kDefaultMode); })) {
            list.push_back(kDefaultMode);
            plan.write[name] = many(list);
        }
    }
    return plan;
}

FxPlan planFxRemove(const RegValues& values, const RegValues& original, const std::vector<std::wstring>& touched)
{
    FxPlan plan;
    // Only undo while the effect is there. If a new driver rewrote the values
    // since then, the old ones would break it.
    if (!fxContainsUs(values))
        return plan;
    const std::wstring list = fx(CompositeEndpoint);
    for (auto& name : touched) {
        auto now = values.find(name);
        auto before = original.find(name);
        if (name == list && now != values.end()) {
            // The list may have changed: take out only this effect.
            std::vector<std::wstring> rest;
            for (auto& t : now->second.text)
                if (!sameText(t, JAMESDSP_APO_CLSID_TEXT) && !t.empty())
                    rest.push_back(t);
            // Also when all that is left is what this program copied into it.
            const bool created = before == original.end();
            auto single = effects(values, Endpoint);
            const bool same = rest.size() == single.size()
                && std::equal(rest.begin(), rest.end(), single.begin(), sameText);
            if (rest.empty() || (created && same))
                plan.erase.push_back(name);
            else
                plan.write[name] = many(rest);
        } else if (before != original.end()) {
            plan.write[name] = before->second;
        } else if (now != values.end()) {
            plan.erase.push_back(name);
        }
    }
    return plan;
}
