// Decides how to add the effect to the "FxProperties" of an output without
// losing the effects of the manufacturer. Pure logic: it touches nothing.
#pragma once
#include "Shared.h"
#include <map>
#include <string>
#include <vector>

struct RegValue {
    DWORD type = REG_NONE;
    std::vector<std::wstring> text; // REG_SZ: one, REG_MULTI_SZ: many
    std::vector<BYTE> raw;          // any other type, as it is
    bool operator==(const RegValue& o) const { return type == o.type && text == o.text && raw == o.raw; }
};
using RegValues = std::map<std::wstring, RegValue>; // names in lower case

struct FxPlan {
    RegValues write;
    std::vector<std::wstring> erase;
    bool replacesVendor = false; // no free place: one effect of the maker rests
    std::wstring place;          // "endpoint", "mode", "composite"
};

bool fxContainsUs(const RegValues& values);
FxPlan planFxInstall(const RegValues& values);
// original: what planFxInstall() changed, as it was. Values that are missing
// there did not exist.
FxPlan planFxRemove(const RegValues& values, const RegValues& original, const std::vector<std::wstring>& touched);
