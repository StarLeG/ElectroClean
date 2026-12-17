// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartuprequest.h"

#include <array>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

#include <windows.h>
#include <shlobj.h>

namespace {

using electroclean::systemstartup::Request;
using electroclean::systemstartup::Result;
using electroclean::systemstartup::Source;
namespace protocol = electroclean::systemstartup;

struct CloseKey
{
    void operator()(HKEY key) const { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseKey>;

struct Handle
{
    HANDLE value = nullptr;
    ~Handle()
    {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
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
    Handle token;
    TOKEN_ELEVATION info{};
    DWORD size = 0;
    return OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.value) &&
           GetTokenInformation(token.value, TokenElevation, &info, sizeof(info), &size) &&
           info.TokenIsElevated != 0;
}

bool missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

Result operationError(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD)
        return Result::AccessDenied;
    return missing(error) || error == ERROR_MORE_DATA ? Result::Changed : Result::Failed;
}

Result verifyRun(const Request &request)
{
    HKEY raw = nullptr;
    const REGSAM view = request.source == Source::Run32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY;
    const auto opened =
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                      KEY_QUERY_VALUE | view, &raw);
    if (opened != ERROR_SUCCESS)
        return operationError(static_cast<DWORD>(opened));
    const RegistryKey key(raw);
    std::vector<unsigned char> data(protocol::maxRegistryCommandBytes);
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(data.size());
    const auto read =
        RegQueryValueExW(key.get(), request.name.c_str(), nullptr, &type, data.data(), &size);
    if (read != ERROR_SUCCESS)
        return operationError(static_cast<DWORD>(read));
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size % sizeof(wchar_t) != 0 ||
        protocol::registryRevision(type, data.data(), size) != request.revision)
        return Result::Changed;
    return Result::Applied;
}

bool ordinaryLocalFolder(const std::wstring &path)
{
    if (path.size() <= 3 || path[1] != L':' || path[2] != L'\\' ||
        !((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) ||
        GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED)
        return false;
    std::size_t start = 3;
    while (start < path.size()) {
        const auto next = path.find(L'\\', start);
        const auto component =
            std::wstring_view(path).substr(start, next == path.npos ? next : next - start);
        if (!protocol::validName(Source::CommonFolder, component))
            return false;
        const DWORD attributes = GetFileAttributesW(path.substr(0, next).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return false;
        if (next == path.npos)
            return true;
        start = next + 1;
    }
    return false;
}

Result verifyCommonFile(const Request &request, Handle &file)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return Result::Failed;
    const ComCleanup com;
    PWSTR raw = nullptr;
    const auto result =
        SHGetKnownFolderPath(FOLDERID_CommonStartup, KF_FLAG_DONT_VERIFY, nullptr, &raw);
    const std::unique_ptr<wchar_t, FreeFolderPath> folderName(raw);
    if (FAILED(result) || !folderName)
        return Result::Failed;
    std::wstring folder(folderName.get());
    while (folder.size() > 3 && folder.back() == L'\\')
        folder.pop_back();
    if (!ordinaryLocalFolder(folder))
        return Result::Changed;

    const std::wstring path = folder + L'\\' + request.name;
    file.value = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file.value == INVALID_HANDLE_VALUE)
        return operationError(GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.value, &info))
        return operationError(GetLastError());
    if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0)
        return Result::Changed;

    std::wstring actual(32768, L'\0');
    const auto length = GetFinalPathNameByHandleW(
        file.value, actual.data(), static_cast<DWORD>(actual.size()), FILE_NAME_NORMALIZED);
    const std::wstring expected = L"\\\\?\\" + path;
    if (!length || length >= actual.size() ||
        CompareStringOrdinal(actual.data(), static_cast<int>(length), expected.c_str(),
                             static_cast<int>(expected.size()), TRUE) != CSTR_EQUAL)
        return Result::Changed;
    const std::array<std::uint32_t, 6> stamp = {info.ftCreationTime.dwLowDateTime,
                                                info.ftCreationTime.dwHighDateTime,
                                                info.ftLastWriteTime.dwLowDateTime,
                                                info.ftLastWriteTime.dwHighDateTime,
                                                info.nFileSizeHigh,
                                                info.nFileSizeLow};
    return protocol::fileRevision(stamp) == request.revision ? Result::Applied : Result::Changed;
}

Result applyApproval(const Request &request)
{
    // Вне этих трёх ключей помощник ничего не изменяет, даже если его запустили напрямую.
    std::wstring path =
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\";
    switch (request.source) {
    case Source::Run64:
        path += L"Run";
        break;
    case Source::Run32:
        path += L"Run32";
        break;
    case Source::CommonFolder:
        path += L"StartupFolder";
        break;
    }
    constexpr REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY;
    HKEY raw = nullptr;
    auto status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, access, &raw);
    if (!request.enabled && missing(static_cast<DWORD>(status)))
        status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, 0, access, nullptr,
                                 &raw, nullptr);
    if (status != ERROR_SUCCESS)
        return operationError(static_cast<DWORD>(status));
    const RegistryKey key(raw);
    std::array<BYTE, 12> state{};
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(state.size());
    status = RegQueryValueExW(key.get(), request.name.c_str(), nullptr, &type, state.data(), &size);
    if (status == ERROR_FILE_NOT_FOUND) {
        state[0] = 2; // Запись без явного статуса включена.
    } else if (status == ERROR_MORE_DATA ||
               (status == ERROR_SUCCESS &&
                (type != REG_BINARY || size != state.size() || state[1] || state[2] || state[3]))) {
        return Result::ReadOnly;
    } else if (status != ERROR_SUCCESS) {
        return operationError(static_cast<DWORD>(status));
    }
    if (state[0] != 2 && state[0] != 3)
        return Result::ReadOnly;
    if (state[0] != (request.enabled ? 3 : 2))
        return Result::Changed;

    std::array<BYTE, 12> next{};
    next[0] = request.enabled ? 2 : 3;
    if (!request.enabled) {
        FILETIME when{};
        GetSystemTimeAsFileTime(&when);
        static_assert(sizeof(when) == 8);
        std::memcpy(next.data() + 4, &when, sizeof(when));
    }
    status = RegSetValueExW(key.get(), request.name.c_str(), 0, REG_BINARY, next.data(),
                            static_cast<DWORD>(next.size()));
    return status == ERROR_SUCCESS ? Result::Applied : operationError(static_cast<DWORD>(status));
}

Result run(int argc, wchar_t *const *argv)
{
    if (argc != 5)
        return Result::InvalidRequest;
    const auto request = protocol::decodeArguments(argv[1], argv[2], argv[3], argv[4]);
    if (!request)
        return Result::InvalidRequest;
    if (!elevated())
        return Result::AccessDenied;
    Handle file;
    const auto verified = request->source == Source::CommonFolder ? verifyCommonFile(*request, file)
                                                                  : verifyRun(*request);
    return verified == Result::Applied ? applyApproval(*request) : verified;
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
