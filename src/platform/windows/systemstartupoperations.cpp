// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartupoperations.h"

#include <array>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

namespace electroclean::systemstartup {
namespace {

struct CloseKey
{
    void operator()(HKEY key) const { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseKey>;

struct FileHandle
{
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FileHandle()
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};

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

Result verifyRun(const Request &request, HKEY machineRoot, RegistryKey &key)
{
    HKEY raw = nullptr;
    const REGSAM view = request.source == Source::Run32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY;
    const REGSAM access =
        KEY_QUERY_VALUE | view | (request.action == Action::Remove ? KEY_SET_VALUE : 0);
    const auto opened = RegOpenKeyExW(
        machineRoot, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run", 0, access, &raw);
    if (opened != ERROR_SUCCESS)
        return operationError(static_cast<DWORD>(opened));
    key.reset(raw);
    std::vector<unsigned char> data(maxRegistryCommandBytes);
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(data.size());
    const auto read =
        RegQueryValueExW(key.get(), request.name.c_str(), nullptr, &type, data.data(), &size);
    if (read != ERROR_SUCCESS)
        return operationError(static_cast<DWORD>(read));
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size % sizeof(wchar_t) != 0 ||
        registryRevision(type, data.data(), size) != request.revision)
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
        if (!validName(Source::CommonFolder, component))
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

Result verifyCommonFile(const Request &request, std::wstring folder, FileHandle &file)
{
    while (folder.size() > 3 && folder.back() == L'\\')
        folder.pop_back();
    if (!ordinaryLocalFolder(folder))
        return Result::Changed;

    const std::wstring path = folder + L'\\' + request.name;
    const DWORD access = FILE_READ_ATTRIBUTES | (request.action == Action::Remove ? DELETE : 0);
    file.value = CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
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
    return fileRevision(stamp) == request.revision ? Result::Applied : Result::Changed;
}

Result applyApproval(const Request &request, HKEY machineRoot)
{
    // Вне этих трёх ключей переключение ничего не меняет.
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
    const bool enabled = request.action == Action::Enable;
    constexpr REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY;
    HKEY raw = nullptr;
    auto status = RegOpenKeyExW(machineRoot, path.c_str(), 0, access, &raw);
    if (!enabled && missing(static_cast<DWORD>(status)))
        status = RegCreateKeyExW(machineRoot, path.c_str(), 0, nullptr, 0, access, nullptr, &raw,
                                 nullptr);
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
    if (state[0] != (enabled ? 3 : 2))
        return Result::Changed;

    std::array<BYTE, 12> next{};
    next[0] = enabled ? 2 : 3;
    if (!enabled) {
        FILETIME when{};
        GetSystemTimeAsFileTime(&when);
        static_assert(sizeof(when) == 8);
        std::memcpy(next.data() + 4, &when, sizeof(when));
    }
    status = RegSetValueExW(key.get(), request.name.c_str(), 0, REG_BINARY, next.data(),
                            static_cast<DWORD>(next.size()));
    return status == ERROR_SUCCESS ? Result::Applied : operationError(static_cast<DWORD>(status));
}

} // namespace

Result applyRequest(const Request &request, HKEY machineRoot, const std::wstring &commonFolder)
{
    if (!machineRoot || request.action == Action::Add || !validRequest(request))
        return Result::InvalidRequest;
    FileHandle file;
    RegistryKey key;
    const auto verified = request.source == Source::CommonFolder
                              ? verifyCommonFile(request, commonFolder, file)
                              : verifyRun(request, machineRoot, key);
    if (verified != Result::Applied)
        return verified;
    if (request.action != Action::Remove)
        return applyApproval(request, machineRoot);

    if (request.source == Source::CommonFolder) {
        // Удаляем проверенный ярлык по открытому дескриптору, а не его цель.
        FILE_DISPOSITION_INFO disposition{TRUE};
        return SetFileInformationByHandle(file.value, FileDispositionInfo, &disposition,
                                          sizeof(disposition))
                   ? Result::Applied
                   : operationError(GetLastError());
    }
    // Удаляем одно значение по проверенному имени, а не ключ Run целиком.
    const auto removed = RegDeleteValueW(key.get(), request.name.c_str());
    return removed == ERROR_SUCCESS ? Result::Applied : operationError(static_cast<DWORD>(removed));
}

} // namespace electroclean::systemstartup
