// Files of the app: settings, libraries, dialogs to choose files.
#pragma once
#include "Settings.h"
#include "Shared.h"
#include <stdexcept>
#include <string>
#include <vector>

// Shown to the user as it is.
struct UserError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
std::string windowsMessage(DWORD error); // text of Windows for an error code
[[noreturn]] void failWith(DWORD error);

std::wstring programDirectory();       // where the program is
std::wstring configFolder();           // %APPDATA%\JamesDSP, settings of the user
std::wstring localFolder();            // %LOCALAPPDATA%\JamesDSP, cache of the web view

// The reader sees the old file or the new one, never half of it.
void writeFile(const std::wstring& path, const std::string& data);
jdsp::Settings loadSettings(const std::wstring& path);

void writeLog(const std::string& line); // app.log in the folder of the user

std::string toBase64(const std::string& bytes);
bool fromBase64(const std::string& text, std::string& bytes);

// One folder of files that the user manages: "Convolver", "DDC", "Liveprog"
// (in ProgramData, the effect reads them) or "Presets" (of the user).
class Library {
public:
    explicit Library(const std::string& folder); // UserError on any other name
    struct File { std::string name; double size; };
    std::vector<File> list() const;
    std::wstring path() const { return path_; }
    std::wstring file(const std::string& name) const; // checks the name
    void write(const std::string& name, const std::string& data, bool overwrite) const;
    void rename(const std::string& name, const std::string& to) const;
    void copy(const std::string& name, const std::string& to) const;
    void remove(const std::string& name) const;
    bool accepts(const std::wstring& name) const; // by its extension
    // Copies a file of somewhere else; adds a number when the name is taken.
    std::string import(const std::wstring& from) const;
private:
    std::wstring path_;
    std::vector<std::wstring> extensions_;
};

// Creates the data folder and copies the files that come with the program.
// Returns how many were copied.
int installAssets(bool overwrite);

std::vector<std::wstring> askOpen(HWND owner, const std::vector<std::wstring>& extensions, bool several);
std::wstring askSave(HWND owner, const std::wstring& name, const std::vector<std::wstring>& extensions);
