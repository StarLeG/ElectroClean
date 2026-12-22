// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartupadd.h"

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

#include <aclapi.h>
#include <ktmw32.h>
#include <objbase.h>
#include <sddl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace electroclean::systemstartup {
namespace {

struct FreeLocal
{
    void operator()(void *value) const { LocalFree(value); }
};

struct CloseObject
{
    void operator()(void *value) const
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
using ObjectHandle = std::unique_ptr<void, CloseObject>;

struct CloseKey
{
    void operator()(HKEY value) const { RegCloseKey(value); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseKey>;

bool trustedPrincipal(PSID sid, PSID trustedInstaller)
{
    return sid && IsValidSid(sid) &&
           (IsWellKnownSid(sid, WinLocalSystemSid) ||
            IsWellKnownSid(sid, WinBuiltinAdministratorsSid) || EqualSid(sid, trustedInstaller));
}

bool underProgramFiles(const std::wstring &path, const std::vector<std::wstring> &roots)
{
    for (const auto &root : roots) {
        if (isUnderDirectory(path, root))
            return true;
    }
    return false;
}

bool protectedObject(HANDLE handle, bool driveRoot)
{
    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR raw = nullptr;
    const DWORD result = GetSecurityInfo(handle, SE_FILE_OBJECT,
                                         OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                         &owner, nullptr, &dacl, nullptr, &raw);
    const std::unique_ptr<void, FreeLocal> descriptor(raw);
    return result == ERROR_SUCCESS && hasTrustedWritePermissions(owner, dacl, driveRoot);
}

Result lockTrustedExecutable(const Request &request, const std::vector<std::wstring> &roots,
                             std::vector<ObjectHandle> &locked)
{
    const auto &path = request.executable;
    if (!underProgramFiles(path, roots) || GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED)
        return Result::UnsafeExecutable;

    BY_HANDLE_FILE_INFORMATION info{};
    std::size_t start = 0;
    for (;;) {
        const auto next = path.find(L'\\', start);
        const bool driveRoot = next == 2;
        const bool isDirectory = next != path.npos;
        // «C:» без завершающего разделителя означает текущий каталог диска, а не его корень.
        const std::wstring part = driveRoot ? path.substr(0, 3) : path.substr(0, next);
        const DWORD flags =
            FILE_FLAG_OPEN_REPARSE_POINT | (isDirectory ? FILE_FLAG_BACKUP_SEMANTICS : 0);
        const DWORD access =
            FILE_READ_ATTRIBUTES | READ_CONTROL | (isDirectory ? 0 : FILE_READ_DATA);
        const DWORD share = FILE_SHARE_READ | (isDirectory ? FILE_SHARE_WRITE : 0);
        ObjectHandle file(
            CreateFileW(part.c_str(), access, share, nullptr, OPEN_EXISTING, flags, nullptr));
        if (file.get() == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                       ? Result::Changed
                       : Result::UnsafeExecutable;
        }
        if (!GetFileInformationByHandle(file.get(), &info) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
            ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != isDirectory ||
            !protectedObject(file.get(), driveRoot))
            return Result::UnsafeExecutable;
        locked.push_back(std::move(file));
        if (!isDirectory)
            break;
        start = next + 1;
    }

    std::wstring actual(32768, L'\0');
    const DWORD length =
        GetFinalPathNameByHandleW(locked.back().get(), actual.data(),
                                  static_cast<DWORD>(actual.size()), FILE_NAME_NORMALIZED);
    const std::wstring expected = L"\\\\?\\" + path;
    if (!length || length >= actual.size() ||
        CompareStringOrdinal(actual.data(), static_cast<int>(length), expected.c_str(),
                             static_cast<int>(expected.size()), TRUE) != CSTR_EQUAL)
        return Result::UnsafeExecutable;

    const std::array<std::uint32_t, 6> stamp = {info.ftCreationTime.dwLowDateTime,
                                                info.ftCreationTime.dwHighDateTime,
                                                info.ftLastWriteTime.dwLowDateTime,
                                                info.ftLastWriteTime.dwHighDateTime,
                                                info.nFileSizeHigh,
                                                info.nFileSizeLow};
    return fileRevision(stamp) == request.revision ? Result::Applied : Result::Changed;
}

Result registryError(DWORD error)
{
    if (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD)
        return Result::AccessDenied;
    return error == ERROR_TRANSACTIONAL_CONFLICT ? Result::Changed : Result::Failed;
}

} // namespace

bool hasTrustedWritePermissions(PSID owner, PACL dacl, bool driveRoot)
{
    PSID raw = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464",
                                &raw))
        return false;
    const std::unique_ptr<void, FreeLocal> trustedInstaller(raw);
    if (!dacl || !IsValidAcl(dacl) || !trustedPrincipal(owner, trustedInstaller.get()))
        return false;

    // На корне тома создание соседних объектов допустимо, но замена дочерней папки — нет.
    constexpr DWORD changeSecurityOrDelete =
        DELETE | WRITE_DAC | WRITE_OWNER | FILE_DELETE_CHILD | GENERIC_ALL;
    constexpr DWORD writeContent =
        FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | GENERIC_WRITE;
    const DWORD unsafe = changeSecurityOrDelete | (driveRoot ? 0 : writeContent);
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
        void *ace = nullptr;
        if (!GetAce(dacl, i, &ace) || !ace)
            return false;
        const auto *header = static_cast<const ACE_HEADER *>(ace);
        if ((header->AceFlags & INHERIT_ONLY_ACE) != 0 || header->AceType == ACCESS_DENIED_ACE_TYPE)
            continue;
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE ||
            header->AceSize < offsetof(ACCESS_ALLOWED_ACE, SidStart) + sizeof(SID))
            return false;
        auto *allowed = static_cast<ACCESS_ALLOWED_ACE *>(ace);
        if ((allowed->Mask & unsafe) != 0 &&
            !trustedPrincipal(&allowed->SidStart, trustedInstaller.get()))
            return false;
    }
    return true;
}

Result addVerifiedRunValue(const Request &request, HKEY machineRoot)
{
    if (!machineRoot || request.action != Action::Add || !validRequest(request))
        return Result::InvalidRequest;

    // Нет варианта «перезаписать»: проверка имени и запись идут в одной транзакции.
    const ObjectHandle transaction(CreateTransaction(nullptr, nullptr, 0, 0, 0, 0, nullptr));
    if (!transaction || transaction.get() == INVALID_HANDLE_VALUE)
        return registryError(GetLastError());
    HKEY raw = nullptr;
    auto result =
        RegCreateKeyTransactedW(machineRoot, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                                0, nullptr, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                                nullptr, &raw, nullptr, transaction.get(), nullptr);
    if (result != ERROR_SUCCESS)
        return registryError(static_cast<DWORD>(result));
    RegistryKey key(raw);
    DWORD size = 0;
    result = RegQueryValueExW(key.get(), request.name.c_str(), nullptr, nullptr, nullptr, &size);
    if (result == ERROR_SUCCESS)
        return Result::AlreadyExists;
    if (result != ERROR_FILE_NOT_FOUND)
        return registryError(static_cast<DWORD>(result));
    const std::wstring command = L'"' + request.executable + L'"';
    size = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
    result = RegSetValueExW(key.get(), request.name.c_str(), 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(command.c_str()), size);
    if (result != ERROR_SUCCESS)
        return registryError(static_cast<DWORD>(result));
    key.reset();
    return CommitTransaction(transaction.get()) ? Result::Applied : registryError(GetLastError());
}

Result addTrustedRunValue(const Request &request, HKEY machineRoot,
                          const std::vector<std::wstring> &programRoots)
{
    if (!machineRoot || request.action != Action::Add || !validRequest(request))
        return Result::InvalidRequest;
    std::vector<ObjectHandle> locked;
    const auto result = lockTrustedExecutable(request, programRoots, locked);
    return result == Result::Applied ? addVerifiedRunValue(request, machineRoot) : result;
}

struct ComApartment
{
    ComApartment() : result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComApartment()
    {
        if (SUCCEEDED(result))
            CoUninitialize();
    }
    ComApartment(const ComApartment &) = delete;
    ComApartment &operator=(const ComApartment &) = delete;
    HRESULT result;
};

// Открывает сам .exe и сверяет его редакцию. В отличие от системного Run,
// каталог назначения произвольный, поэтому родительские папки не проверяются.
Result lockShortcutExecutable(const Request &request, std::vector<ObjectHandle> &locked)
{
    const auto &path = request.executable;
    if (GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED)
        return Result::UnsafeExecutable;

    ObjectHandle file(CreateFileW(
        path.c_str(), FILE_READ_DATA | FILE_READ_ATTRIBUTES | READ_CONTROL, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
                   ? Result::Changed
                   : Result::UnsafeExecutable;
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.get(), &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0)
        return Result::UnsafeExecutable;

    std::wstring actual(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(
        file.get(), actual.data(), static_cast<DWORD>(actual.size()), FILE_NAME_NORMALIZED);
    const std::wstring expected = L"\\\\?\\" + path;
    if (!length || length >= actual.size() ||
        CompareStringOrdinal(actual.data(), static_cast<int>(length), expected.c_str(),
                             static_cast<int>(expected.size()), TRUE) != CSTR_EQUAL)
        return Result::UnsafeExecutable;

    locked.push_back(std::move(file));
    const std::array<std::uint32_t, 6> stamp = {info.ftCreationTime.dwLowDateTime,
                                                info.ftCreationTime.dwHighDateTime,
                                                info.ftLastWriteTime.dwLowDateTime,
                                                info.ftLastWriteTime.dwHighDateTime,
                                                info.nFileSizeHigh,
                                                info.nFileSizeLow};
    return fileRevision(stamp) == request.revision ? Result::Applied : Result::Changed;
}

Result saveShortcut(const Request &request, const std::wstring &path)
{
    const ComApartment com;
    if (FAILED(com.result))
        return Result::Failed;
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(link.GetAddressOf()))))
        return Result::Failed;
    const auto separator = request.executable.rfind(L'\\');
    const std::wstring directory = request.executable.substr(0, separator);
    if (FAILED(link->SetPath(request.executable.c_str())) ||
        FAILED(link->SetArguments(request.arguments.c_str())) ||
        FAILED(link->SetWorkingDirectory(directory.c_str())))
        return Result::Failed;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file)) || FAILED(file->Save(path.c_str(), TRUE)))
        return Result::Failed;
    return Result::Applied;
}

Result addTrustedShortcut(const Request &request, const std::wstring &commonFolder)
{
    if (request.source != Source::CommonFolder || request.action != Action::Add ||
        !validRequest(request) || commonFolder.empty())
        return Result::InvalidRequest;

    std::vector<ObjectHandle> locked;
    const auto lockedResult = lockShortcutExecutable(request, locked);
    if (lockedResult != Result::Applied)
        return lockedResult;

    wchar_t temporaryDirectory[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, temporaryDirectory))
        return Result::Failed;
    wchar_t temporaryFile[MAX_PATH]{};
    if (!GetTempFileNameW(temporaryDirectory, L"ecs", 0, temporaryFile))
        return Result::Failed;
    const std::wstring temporaryPath = std::wstring(temporaryFile) + L".lnk";
    if (!MoveFileExW(temporaryFile, temporaryPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temporaryFile);
        return Result::Failed;
    }

    const auto saved = saveShortcut(request, temporaryPath);
    if (saved != Result::Applied) {
        DeleteFileW(temporaryPath.c_str());
        return saved;
    }

    const std::wstring destination = commonFolder + L'\\' + request.name + L".lnk";
    if (MoveFileExW(temporaryPath.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH))
        return Result::Applied;
    const DWORD error = GetLastError();
    DeleteFileW(temporaryPath.c_str());
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS)
        return Result::AlreadyExists;
    return error == ERROR_ACCESS_DENIED ? Result::AccessDenied : Result::Failed;
}

} // namespace electroclean::systemstartup
