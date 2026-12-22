// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartupadd.h"

#include <memory>
#include <utility>

#include <shlobj.h>

namespace {

using electroclean::systemstartup::Action;
using electroclean::systemstartup::Result;
using electroclean::systemstartup::Source;
namespace protocol = electroclean::systemstartup;

struct CloseHandle
{
    void operator()(void *value) const { ::CloseHandle(value); }
};

struct ComCleanup
{
    ~ComCleanup() { CoUninitialize(); }
};

struct FreeFolderPath
{
    void operator()(wchar_t *value) const { CoTaskMemFree(value); }
};

struct FreeArguments
{
    void operator()(wchar_t **value) const { LocalFree(value); }
};

bool elevated()
{
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
        return false;
    const std::unique_ptr<void, CloseHandle> token(raw);
    TOKEN_ELEVATION info{};
    DWORD size = 0;
    return GetTokenInformation(token.get(), TokenElevation, &info, sizeof(info), &size) &&
           info.TokenIsElevated != 0;
}

std::optional<std::wstring> knownFolder(REFKNOWNFOLDERID id)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return std::nullopt;
    const ComCleanup com;
    PWSTR raw = nullptr;
    const auto result = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &raw);
    const std::unique_ptr<wchar_t, FreeFolderPath> folderName(raw);
    if (FAILED(result) || !folderName)
        return std::nullopt;
    return std::wstring(folderName.get());
}

Result run(int argc, wchar_t *const *argv)
{
    if (argc != 5 && argc != 6 && argc != 7)
        return Result::InvalidRequest;
    const bool shortcut = argc == 7;
    const auto request =
        shortcut ? protocol::decodeArguments(argv[1], argv[2], argv[3], argv[4], argv[5], argv[6])
                 : protocol::decodeArguments(argv[1], argv[2], argv[3], argv[4],
                                             argc == 6 ? argv[5] : L"");
    if (!request || (argc >= 6) != (request->action == Action::Add) ||
        shortcut != (request->source == Source::CommonFolder && request->action == Action::Add))
        return Result::InvalidRequest;
    if (!elevated())
        return Result::AccessDenied;
    if (shortcut) {
        const auto folder = knownFolder(FOLDERID_CommonStartup);
        return folder ? protocol::addTrustedShortcut(*request, *folder) : Result::Failed;
    }
    if (!elevated())
        return Result::AccessDenied;
    if (request->action == Action::Add) {
        std::vector<std::wstring> roots;
        if (auto folder = knownFolder(FOLDERID_ProgramFiles))
            roots.push_back(std::move(*folder));
        if (auto folder = knownFolder(FOLDERID_ProgramFilesX86))
            roots.push_back(std::move(*folder));
        return protocol::addTrustedRunValue(*request, HKEY_LOCAL_MACHINE, roots);
    }
    if (request->source == Source::CommonFolder) {
        const auto folder = knownFolder(FOLDERID_CommonStartup);
        return folder ? protocol::applyRequest(*request, HKEY_LOCAL_MACHINE, *folder)
                      : Result::Failed;
    }
    return protocol::applyRequest(*request, HKEY_LOCAL_MACHINE, {});
}

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))
        return static_cast<int>(Result::Failed);
    int argc = 0;
    const std::unique_ptr<wchar_t *, FreeArguments> argv(
        CommandLineToArgvW(GetCommandLineW(), &argc));
    if (!argv)
        return static_cast<int>(Result::InvalidRequest);
    return static_cast<int>(run(argc, argv.get()));
}
