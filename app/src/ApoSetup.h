// Installs the audio effect in the outputs the user chooses ("integrated
// mode"). Changes need an administrator, so the app runs itself again with
// --apo-install or --apo-remove; reading the state does not.
#pragma once
#include "FxPlan.h"
#include <string>
#include <vector>

struct ApoEndpointState {
    std::wstring guid;
    bool installed = false;      // the effect is in its settings now
    bool expected = false;       // it was installed; a new driver may have removed it
    bool replacesVendor = false; // it took (or would take) the place of another effect
};

struct ApoState {
    bool supported = true;   // false on ARM: audiodg cannot load this DLL
    bool registered = false;
    bool protectionOff = false; // DisableProtectedAudioDG
    std::wstring version;    // of the DLL that is installed
    std::vector<ApoEndpointState> endpoints;
};

ApoState apoState(const std::vector<std::wstring>& guids);
// The installed library is not the one that comes with this program.
bool apoOutdated(const std::wstring& dllSource);
// Text of every change install would make; reads only.
std::wstring apoDescribeInstall(const std::wstring& endpointGuid);

// Elevated side. Return a Windows error code and explain it in the log.
DWORD apoInstall(const std::wstring& endpointGuid, const std::wstring& dllSource);
DWORD apoRemove(const std::wstring& endpointGuid); // empty = everywhere, and the registration
std::wstring apoLogPath();

// Runs this program as administrator with those arguments and waits.
DWORD runElevated(HWND owner, const std::wstring& arguments);
