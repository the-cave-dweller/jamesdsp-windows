// What the app and the audio effect (APO) agree on.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

// {6C1F0B52-9A43-4E0D-8B7B-3E5C1D2A7F64}
inline constexpr GUID CLSID_JamesDspApo =
    {0x6c1f0b52, 0x9a43, 0x4e0d, {0x8b, 0x7b, 0x3e, 0x5c, 0x1d, 0x2a, 0x7f, 0x64}};
#define JAMESDSP_APO_CLSID_TEXT L"{6C1F0B52-9A43-4E0D-8B7B-3E5C1D2A7F64}"

// The effect runs in audiodg.exe as LocalService, which cannot read the
// profile of the user: settings and libraries live in ProgramData.
//   %ProgramData%\JamesDSP\audio.conf
//   %ProgramData%\JamesDSP\{Convolver,DDC,Liveprog}
std::wstring dataFolder();
inline constexpr wchar_t kSettingsFile[] = L"audio.conf";

std::string toUtf8(const std::wstring& text);
std::wstring toWide(const std::string& text);
// Whole file, false when it cannot be read now.
bool readFile(const std::wstring& path, std::string& data);

// Shared memory written by the effect and read by the app. It has no disk
// cost and disappears with the audio service.
inline constexpr wchar_t kStatusMapping[] = L"Global\\JamesDSP.Status.1";
inline constexpr LONG kStatusMagic = 0x4A445331;

struct ApoSlot {
    volatile LONG used;            // process id + 1 of the owner, 0 = free
    volatile LONG running;         // 1 while a stream is locked
    volatile LONGLONG heartbeat;   // GetTickCount64
    LONG sampleRate, channels, blockFrames;
    volatile LONG skippedBlocks;
    volatile float peak;           // since the last heartbeat
    volatile float load;           // share of the time of the block, 0..1
    volatile LONG settingsVersion; // the "version" key of the last settings applied
    wchar_t endpoint[64];          // "{guid}" of the endpoint
};

struct ApoStatus {
    LONG magic;
    LONG slotCount;
    ApoSlot slots[16];
    // Messages of the engine: records "kind|code|value|file|text\n". head is
    // the number of bytes ever written; readers keep their own position.
    volatile LONG head;
    char ring[32768];
};
