// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowsstartupmanager.h"

#include "systemstartuphelperhash.h"
#include "systemstartuprequest.h"
#include "windowsscheduledstartup.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QTemporaryDir>
#include <qt_windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <taskschd.h>
#include <wrl/client.h>

namespace electroclean {
namespace {

using Scope = WindowsStartupManager::Scope;
using View = WindowsStartupManager::RegistryView;
using ApprovalLocation = WindowsStartupManager::ApprovalLocation;

struct CloseKey
{
    void operator()(HKEY key) const { RegCloseKey(key); }
};
using RegistryKey = std::unique_ptr<std::remove_pointer_t<HKEY>, CloseKey>;

HKEY rootKey(Scope scope)
{
    return scope == Scope::User ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE;
}

REGSAM viewFlag(View view)
{
    return view == View::X86 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY;
}

LSTATUS openKey(Scope scope, const QString &path, View view, RegistryKey &key,
                REGSAM access = KEY_QUERY_VALUE)
{
    HKEY handle = nullptr;
    const auto status = RegOpenKeyExW(rootKey(scope), path.toStdWString().c_str(), 0,
                                      access | viewFlag(view), &handle);
    if (status == ERROR_SUCCESS)
        key.reset(handle);
    return status;
}

bool missing(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

using ApprovalBytes = std::array<BYTE, 12>;
constexpr BYTE approvalEnabled = 2;
constexpr BYTE approvalDisabled = 3;

// Explorer хранит код состояния и время изменения. Отсутствие значения означает
// включённую запись; неизвестные форматы не считаем ни включёнными, ни отключёнными.
std::optional<ApprovalBytes> readApproval(HKEY key, const wchar_t *name)
{
    ApprovalBytes state{approvalEnabled};
    if (!key)
        return state;
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(state.size());
    const auto result = RegQueryValueExW(key, name, nullptr, &type, state.data(), &size);
    if (result == ERROR_FILE_NOT_FOUND)
        return ApprovalBytes{approvalEnabled};
    if (result != ERROR_SUCCESS || type != REG_BINARY || size != state.size() || state[1] != 0 ||
        state[2] != 0 || state[3] != 0)
        return std::nullopt;
    return state;
}

StartupStatus approvalStatus(const std::optional<ApprovalBytes> &state)
{
    if (state) {
        if ((*state)[0] == approvalEnabled || (*state)[0] == 6)
            return StartupStatus::Enabled;
        if ((*state)[0] == approvalDisabled || (*state)[0] == 7)
            return StartupStatus::Disabled;
    }
    return StartupStatus::Unknown;
}

bool supportsToggle(const std::optional<ApprovalBytes> &state)
{
    // Меняем только обычные состояния 02/03, не переопределяя другие коды Windows.
    return state && ((*state)[0] == approvalEnabled || (*state)[0] == approvalDisabled);
}

class ApprovalReader
{
public:
    ApprovalReader(Scope scope, const ApprovalLocation &location)
    {
        if (!location.key.isEmpty()) {
            const auto result = openKey(scope, location.key, location.view, m_key);
            m_readable = result == ERROR_SUCCESS || missing(static_cast<DWORD>(result));
            m_hasLocation = true;
        }
    }

    void apply(StartupEntry &entry, const wchar_t *name) const
    {
        const auto state = m_readable ? readApproval(m_key.get(), name) : std::nullopt;
        entry.status = approvalStatus(state);
        entry.canToggle = m_hasLocation && supportsToggle(state) && !entry.name.isEmpty();
    }

private:
    RegistryKey m_key;
    bool m_readable = true;
    bool m_hasLocation = false;
};

QString expandVariables(const QString &path)
{
    if (path.contains(QChar::Null))
        return {};
    const auto nativePath = path.toStdWString();
    const DWORD size = ExpandEnvironmentStringsW(nativePath.c_str(), nullptr, 0);
    if (size == 0 || size > 32768)
        return {};
    std::wstring expanded(size, L'\0');
    const DWORD written = ExpandEnvironmentStringsW(nativePath.c_str(), expanded.data(), size);
    if (written == 0 || written > size)
        return {};
    return QString::fromWCharArray(expanded.data(), written - 1);
}

QString localPath(const QString &path)
{
    // Не обращаемся к UNC, устройствам, сетевым дискам или относительным путям.
    const QString portable = QDir::fromNativeSeparators(path);
    if (portable.size() < 3 || portable.at(1) != u':' || portable.at(2) != u'/' ||
        portable.indexOf(u':', 2) != -1 || portable.contains(QChar::Null))
        return {};
    const auto letter = portable.at(0).toUpper();
    if (letter < u'A' || letter > u'Z' ||
        GetDriveTypeW(QDir::toNativeSeparators(portable.first(3)).toStdWString().c_str()) !=
            DRIVE_FIXED)
        return {};
    return QDir::toNativeSeparators(QDir::cleanPath(portable));
}

StartupTarget probeLocalPath(const QString &nativePath)
{
    if (nativePath.isEmpty())
        return StartupTarget::Unchecked;
    // Ссылка или точка монтирования может вести за пределы локального диска.
    auto separator = nativePath.indexOf(u'\\', 3);
    while (true) {
        const QString component = separator < 0 ? nativePath : nativePath.left(separator);
        const DWORD attributes = GetFileAttributesW(component.toStdWString().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            return missing(GetLastError()) ? StartupTarget::Missing : StartupTarget::Unchecked;
        if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            return StartupTarget::Unchecked;
        if (separator < 0)
            return StartupTarget::Exists;
        separator = nativePath.indexOf(u'\\', separator + 1);
    }
}

StartupTarget probeTarget(const QString &target)
{
    return probeLocalPath(localPath(target));
}

StartupTarget probeCommand(const QString &command)
{
    const QString trimmed = command.trimmed();
    if (trimmed.contains(QChar::Null))
        return StartupTarget::Unchecked;
    if (trimmed.startsWith(u'"')) {
        const auto end = trimmed.indexOf(u'"', 1);
        if (end > 1)
            return probeTarget(trimmed.mid(1, end - 1));
        return StartupTarget::Unchecked;
    }

    // Не угадываем, где заканчивается некавыченный путь с пробелами, и не ищем в PATH.
    const auto separator = std::find_if(trimmed.cbegin(), trimmed.cend(),
                                        [](QChar character) { return character.isSpace(); });
    const QString path = trimmed.left(separator - trimmed.cbegin());
    if (!path.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) &&
        !path.endsWith(QLatin1String(".com"), Qt::CaseInsensitive))
        return StartupTarget::Unchecked;
    const auto status = probeTarget(path);
    return separator != trimmed.cend() && status == StartupTarget::Missing
               ? StartupTarget::Unchecked
               : status;
}

QString registryLabel(const WindowsStartupManager::RegistryLocation &location)
{
    const auto root =
        location.scope == Scope::User ? QLatin1String("HKCU\\") : QLatin1String("HKLM\\");
    if (location.view == View::X86)
        return root + QLatin1String("SOFTWARE\\WOW6432Node\\") + location.key.mid(9);
    return root + location.key;
}

bool managedRun(const WindowsStartupManager::RegistryLocation &location)
{
    return location.scope == Scope::User && location.source == StartupSource::Run;
}

bool hasNamedRevision(const StartupEntry &entry)
{
    return !entry.name.isEmpty() && !entry.name.contains(QChar::Null) && !entry.revision.isEmpty();
}

constexpr std::wstring::size_type registryCommandCapacity =
    systemstartup::maxRegistryCommandBytes / sizeof(wchar_t);

systemstartup::Source systemRunSource(View view)
{
    return view == View::X86 ? systemstartup::Source::Run32 : systemstartup::Source::Run64;
}

QByteArray systemRevision(const std::wstring &revision)
{
    return QString::fromStdWString(revision).toLatin1();
}

void setSystemRevision(StartupEntry &entry, systemstartup::Source source,
                       const std::wstring &revision)
{
    systemstartup::Request request{source, entry.name.toStdWString(), revision,
                                   systemstartup::Action::Enable};
    entry.canToggle = entry.canToggle && systemstartup::validRequest(request);
    request.action = systemstartup::Action::Remove;
    entry.canRemove = entry.canRemove && systemstartup::validRequest(request);
    if (entry.canToggle || entry.canRemove) {
        entry.requiresElevation = true;
        entry.revision = systemRevision(revision);
    }
}

QString commandText(const std::wstring &value, DWORD dataSize)
{
    auto length = dataSize / sizeof(wchar_t);
    while (length > 0 && value[length - 1] == L'\0')
        --length;
    return QString::fromWCharArray(value.data(), static_cast<qsizetype>(length));
}

QByteArray registryRevision(DWORD type)
{
    return QByteArray(reinterpret_cast<const char *>(&type), sizeof(type));
}

void readRegistry(const WindowsStartupManager::RegistryLocation &location, bool allowElevation,
                  const IStartupManager::Cancelled &cancelled, StartupSnapshot &snapshot)
{
    const QString label = registryLabel(location);
    RegistryKey key;
    const auto openResult = openKey(location.scope, location.key, location.view, key);
    if (openResult != ERROR_SUCCESS) {
        if (!missing(static_cast<DWORD>(openResult)))
            snapshot.incompleteSources.append(label);
        return;
    }
    const ApprovalReader approval(location.scope, location.approval);
    std::wstring name(16384, L'\0');
    std::wstring value(registryCommandCapacity, L'\0');
    bool incomplete = false;
    for (DWORD index = 0; !cancelled(); ++index) {
        DWORD nameSize = static_cast<DWORD>(name.size());
        DWORD dataSize = static_cast<DWORD>(value.size() * sizeof(wchar_t));
        DWORD type = 0;
        const auto result = RegEnumValueW(key.get(), index, name.data(), &nameSize, nullptr, &type,
                                          reinterpret_cast<BYTE *>(value.data()), &dataSize);
        if (result == ERROR_NO_MORE_ITEMS)
            break;
        if (result == ERROR_MORE_DATA) {
            incomplete = true;
            continue;
        }
        if (result != ERROR_SUCCESS) {
            incomplete = true;
            break;
        }
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        if (dataSize % sizeof(wchar_t) != 0) {
            incomplete = true;
            continue;
        }
        StartupEntry entry;
        entry.name = QString::fromWCharArray(name.data(), nameSize);
        entry.command = commandText(value, dataSize);
        entry.location = label;
        entry.source = location.source;
        entry.revision = registryRevision(type);
        entry.canRemove = managedRun(location) && hasNamedRevision(entry);
        approval.apply(entry, name.c_str());
        entry.canToggle = entry.canToggle && entry.source == StartupSource::Run &&
                          !entry.command.isEmpty() && !entry.command.contains(QChar::Null);
        if (location.scope == Scope::Machine) {
            entry.canToggle = entry.canToggle && allowElevation;
            entry.canRemove =
                allowElevation && entry.source == StartupSource::Run && hasNamedRevision(entry);
            if (entry.canToggle || entry.canRemove)
                setSystemRevision(entry, systemRunSource(location.view),
                                  systemstartup::registryRevision(type, value.data(), dataSize));
        }
        entry.target =
            probeCommand(type == REG_EXPAND_SZ ? expandVariables(entry.command) : entry.command);
        snapshot.entries.append(std::move(entry));
    }
    if (incomplete)
        snapshot.incompleteSources.append(label);
}

class ComApartment
{
public:
    ComApartment() : m_status(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComApartment()
    {
        if (SUCCEEDED(m_status))
            CoUninitialize();
    }
    bool available() const { return SUCCEEDED(m_status) || m_status == RPC_E_CHANGED_MODE; }

private:
    HRESULT m_status;
};

void readShortcut(StartupEntry &entry)
{
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(link.GetAddressOf()))))
        return;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file)) ||
        FAILED(file->Load(entry.location.toStdWString().c_str(), STGM_READ)))
        return;

    // Resolve не вызываем: он может искать цель ярлыка или запустить Windows Installer.
    constexpr int maxLength = 32768;
    std::wstring target(maxLength, L'\0');
    if (link->GetPath(target.data(), maxLength, nullptr, SLGP_RAWPATH) != S_OK ||
        target.front() == 0)
        return;
    const QString rawPath = QString::fromWCharArray(target.c_str());
    entry.command = u'"' + rawPath + u'"';
    std::wstring arguments(maxLength, L'\0');
    if (SUCCEEDED(link->GetArguments(arguments.data(), maxLength)) && arguments.front() != 0)
        entry.command += u' ' + QString::fromWCharArray(arguments.c_str());
    entry.target = probeTarget(expandVariables(rawPath));
}

QString knownFolderPath(REFKNOWNFOLDERID id)
{
    PWSTR rawPath = nullptr;
    const HRESULT status = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &rawPath);
    const QString result =
        SUCCEEDED(status) && rawPath ? QString::fromWCharArray(rawPath) : QString{};
    CoTaskMemFree(rawPath);
    return result;
}

QString startupFolder(Scope scope)
{
    return knownFolderPath(scope == Scope::User ? FOLDERID_Startup : FOLDERID_CommonStartup);
}

struct FindHandle
{
    HANDLE value;
    ~FindHandle()
    {
        if (value != INVALID_HANDLE_VALUE)
            FindClose(value);
    }
};

QString configuredFolder(const WindowsStartupManager::FolderLocation &location)
{
    return location.path.isEmpty() ? startupFolder(location.scope) : location.path;
}

QString folderPrefix(const QString &path)
{
    return path.endsWith(u'\\') ? path : QString(path + u'\\');
}

template <typename FileData>
std::array<std::uint32_t, 6> fileStamp(const FileData &found)
{
    return {found.ftCreationTime.dwLowDateTime,
            found.ftCreationTime.dwHighDateTime,
            found.ftLastWriteTime.dwLowDateTime,
            found.ftLastWriteTime.dwHighDateTime,
            found.nFileSizeHigh,
            found.nFileSizeLow};
}

template <typename FileData>
QByteArray folderRevision(const FileData &found)
{
    const auto fields = fileStamp(found);
    return QByteArray(reinterpret_cast<const char *>(fields.data()), sizeof(fields));
}

bool isShortcut(const QString &name)
{
    return name.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive) ||
           name.endsWith(QLatin1String(".url"), Qt::CaseInsensitive);
}

void readFolder(const WindowsStartupManager::FolderLocation &location, bool comAvailable,
                bool allowElevation, const IStartupManager::Cancelled &cancelled,
                StartupSnapshot &snapshot)
{
    const QString configuredPath = configuredFolder(location);
    const QString path = localPath(configuredPath);
    const auto availability = probeLocalPath(path);
    if (availability != StartupTarget::Exists) {
        if (availability == StartupTarget::Unchecked)
            snapshot.incompleteSources.append(!configuredPath.isEmpty() ? configuredPath
                                              : location.scope == Scope::User
                                                  ? QStringLiteral("FOLDERID_Startup")
                                                  : QStringLiteral("FOLDERID_CommonStartup"));
        return;
    }
    const ApprovalReader approval(location.scope, location.approval);
    WIN32_FIND_DATAW found{};
    const QString prefix = folderPrefix(path);
    const FindHandle search{FindFirstFileW(QString(prefix + u'*').toStdWString().c_str(), &found)};
    if (search.value == INVALID_HANDLE_VALUE) {
        if (!missing(GetLastError()))
            snapshot.incompleteSources.append(path);
        return;
    }
    do {
        if (cancelled())
            return;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            continue;
        const QString name = QString::fromWCharArray(found.cFileName);
        if (name.compare(QLatin1String("desktop.ini"), Qt::CaseInsensitive) == 0)
            continue;
        StartupEntry entry;
        entry.name = name;
        entry.location = prefix + name;
        entry.source = StartupSource::Folder;
        entry.revision = folderRevision(found);
        approval.apply(entry, found.cFileName);
        const bool regularFile = (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
        entry.canRemove =
            regularFile && isShortcut(name) && (location.scope == Scope::User || allowElevation);
        if (location.scope == Scope::Machine) {
            entry.canToggle = entry.canToggle && allowElevation && regularFile;
            if (entry.canToggle || entry.canRemove)
                setSystemRevision(entry, systemstartup::Source::CommonFolder,
                                  systemstartup::fileRevision(fileStamp(found)));
        }
        if (regularFile) {
            if (name.endsWith(QLatin1String(".lnk"), Qt::CaseInsensitive)) {
                if (comAvailable)
                    readShortcut(entry);
            } else if (!name.endsWith(QLatin1String(".url"), Qt::CaseInsensitive)) {
                entry.command = u'"' + entry.location + u'"';
                entry.target = StartupTarget::Exists;
            }
        }
        snapshot.entries.append(std::move(entry));
    } while (FindNextFileW(search.value, &found));
    if (GetLastError() != ERROR_NO_MORE_FILES)
        snapshot.incompleteSources.append(path);
}

StartupChangeResult changeError(LSTATUS error)
{
    if (error == ERROR_ACCESS_DENIED)
        return StartupChangeResult::AccessDenied;
    if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS)
        return StartupChangeResult::AlreadyExists;
    if (missing(static_cast<DWORD>(error)) || error == ERROR_MORE_DATA)
        return StartupChangeResult::Changed;
    return StartupChangeResult::Failed;
}

StartupChangeResult verifyFolderEntry(const QString &folder, const StartupEntry &entry)
{
    if (probeLocalPath(folder) != StartupTarget::Exists)
        return StartupChangeResult::Changed;
    WIN32_FIND_DATAW found{};
    const FindHandle search{FindFirstFileW(entry.location.toStdWString().c_str(), &found)};
    if (search.value == INVALID_HANDLE_VALUE)
        return changeError(static_cast<LSTATUS>(GetLastError()));
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        QString::fromWCharArray(found.cFileName) != entry.name ||
        (entry.requiresElevation && (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0))
        return StartupChangeResult::Changed;
    const auto revision = entry.requiresElevation
                              ? systemRevision(systemstartup::fileRevision(fileStamp(found)))
                              : folderRevision(found);
    return revision == entry.revision ? StartupChangeResult::Planned : StartupChangeResult::Changed;
}

StartupChangeResult writeApproval(const ApprovalLocation &location, const StartupEntry &entry,
                                  bool enabled)
{
    const auto path = location.key.toStdWString();
    const auto name = entry.name.toStdWString();
    const REGSAM access = KEY_QUERY_VALUE | KEY_SET_VALUE | viewFlag(location.view);
    HKEY raw = nullptr;
    auto result = RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, access, &raw);
    if (!enabled && missing(static_cast<DWORD>(result)))
        result = RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, access, nullptr,
                                 &raw, nullptr);
    if (result != ERROR_SUCCESS)
        return changeError(result);
    const RegistryKey key(raw);
    const auto current = readApproval(key.get(), name.c_str());
    if (!supportsToggle(current) || approvalStatus(current) != entry.status)
        return StartupChangeResult::Changed;

    ApprovalBytes next{enabled ? approvalEnabled : approvalDisabled};
    if (!enabled) {
        FILETIME when{};
        GetSystemTimeAsFileTime(&when);
        static_assert(sizeof(when) == next.size() - 4);
        std::memcpy(next.data() + 4, &when, sizeof(when));
    }
    result = RegSetValueExW(key.get(), name.c_str(), 0, REG_BINARY, next.data(),
                            static_cast<DWORD>(next.size()));
    return result == ERROR_SUCCESS ? StartupChangeResult::Applied : changeError(result);
}

StartupChangeResult verifyRegistryValue(HKEY key, const StartupEntry &entry)
{
    std::wstring value(registryCommandCapacity, L'\0');
    DWORD type = 0;
    DWORD size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    const auto result = RegQueryValueExW(key, entry.name.toStdWString().c_str(), nullptr, &type,
                                         reinterpret_cast<BYTE *>(value.data()), &size);
    if (result != ERROR_SUCCESS)
        return changeError(result);
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size % sizeof(wchar_t) != 0 ||
        commandText(value, size) != entry.command)
        return StartupChangeResult::Changed;
    const auto revision =
        entry.requiresElevation
            ? systemRevision(systemstartup::registryRevision(type, value.data(), size))
            : registryRevision(type);
    return revision == entry.revision ? StartupChangeResult::Planned : StartupChangeResult::Changed;
}

StartupChangeResult changeRegistry(const WindowsStartupManager::RegistryLocation &location,
                                   const StartupEntry &entry, bool enabled)
{
    RegistryKey key;
    const auto result = openKey(location.scope, location.key, location.view, key);
    if (result != ERROR_SUCCESS)
        return changeError(result);
    const auto verified = verifyRegistryValue(key.get(), entry);
    return verified == StartupChangeResult::Planned
               ? writeApproval(location.approval, entry, enabled)
               : verified;
}

bool validFileName(const QString &name)
{
    return name != QLatin1String(".") && name != QLatin1String("..") && !name.contains(u'\\') &&
           !name.contains(u'/') && !name.contains(u':') && !name.contains(u'*') &&
           !name.contains(u'?') &&
           name.compare(QLatin1String("desktop.ini"), Qt::CaseInsensitive) != 0;
}

bool validNewShortcutName(const QString &name)
{
    const QString invalid = QStringLiteral("<>\"|?*:/\\");
    if (!validFileName(name) || name.endsWith(u'.') ||
        std::any_of(name.cbegin(), name.cend(),
                    [&invalid](QChar c) { return c.unicode() < 32 || invalid.contains(c); }))
        return false;
    const QString base = name.section(u'.', 0, 0).trimmed().toUpper();
    if (base == QLatin1String("CON") || base == QLatin1String("PRN") ||
        base == QLatin1String("AUX") || base == QLatin1String("NUL") ||
        base == QLatin1String("CONIN$") || base == QLatin1String("CONOUT$"))
        return false;
    return base.size() != 4 ||
           !(base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT"))) ||
           !QStringLiteral("123456789¹²³").contains(base.back());
}

QString matchingFolder(const WindowsStartupManager::FolderLocation &location,
                       const StartupEntry &entry)
{
    const QString folder = localPath(configuredFolder(location));
    return !folder.isEmpty() && folderPrefix(folder) + entry.name == entry.location ? folder
                                                                                    : QString{};
}

StartupChangeResult addRegistry(const WindowsStartupManager::RegistryLocation &location,
                                const QString &name, const QString &command)
{
    // В Windows длина команды Run ограничена 260 символами, включая конец строки.
    if (command.size() >= MAX_PATH)
        return StartupChangeResult::InvalidInput;
    HKEY raw = nullptr;
    const auto access = KEY_QUERY_VALUE | KEY_SET_VALUE | viewFlag(location.view);
    auto result = RegCreateKeyExW(HKEY_CURRENT_USER, location.key.toStdWString().c_str(), 0,
                                  nullptr, 0, access, nullptr, &raw, nullptr);
    if (result != ERROR_SUCCESS)
        return changeError(result);
    const RegistryKey key(raw);
    const auto nativeName = name.toStdWString();
    DWORD existingSize = 0;
    result =
        RegQueryValueExW(key.get(), nativeName.c_str(), nullptr, nullptr, nullptr, &existingSize);
    if (result == ERROR_SUCCESS)
        return StartupChangeResult::AlreadyExists;
    if (result != ERROR_FILE_NOT_FOUND)
        return changeError(result);
    const auto value = command.toStdWString();
    const auto size = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    result = RegSetValueExW(key.get(), nativeName.c_str(), 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(value.c_str()), size);
    return result == ERROR_SUCCESS ? StartupChangeResult::Applied : changeError(result);
}

StartupChangeResult addShortcut(const WindowsStartupManager::FolderLocation &location,
                                const QString &name, const QString &path, const QString &arguments)
{
    if (!validNewShortcutName(name))
        return StartupChangeResult::InvalidInput;
    const QString folder = localPath(configuredFolder(location));
    if (probeLocalPath(folder) != StartupTarget::Exists)
        return StartupChangeResult::Failed;
    const QString destination = folderPrefix(folder) + name + QLatin1String(".lnk");
    const ComApartment com;
    if (!com.available())
        return StartupChangeResult::Failed;
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(link.GetAddressOf()))))
        return StartupChangeResult::Failed;
    const QString workingDirectory = path.left(path.lastIndexOf(u'\\') + 1);
    if (FAILED(link->SetPath(path.toStdWString().c_str())) ||
        FAILED(link->SetArguments(arguments.toStdWString().c_str())) ||
        FAILED(link->SetWorkingDirectory(workingDirectory.toStdWString().c_str())))
        return StartupChangeResult::Failed;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    const QTemporaryDir temporary;
    if (!temporary.isValid() || FAILED(link.As(&file)))
        return StartupChangeResult::Failed;
    // Сохраняем вне папки автозагрузки, затем переносим без замены существующего ярлыка.
    const auto staged =
        QDir::toNativeSeparators(temporary.filePath(QStringLiteral("entry.lnk"))).toStdWString();
    if (FAILED(file->Save(staged.c_str(), TRUE)))
        return StartupChangeResult::Failed;
    if (!MoveFileExW(staged.c_str(), destination.toStdWString().c_str(), MOVEFILE_COPY_ALLOWED))
        return changeError(static_cast<LSTATUS>(GetLastError()));
    return StartupChangeResult::Applied;
}

struct FileHandle
{
    HANDLE value;
    ~FileHandle()
    {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};

StartupChangeResult removeShortcut(const QString &folder, const StartupEntry &entry,
                                   StartupRemovalMode mode)
{
    if (probeLocalPath(folder) != StartupTarget::Exists)
        return StartupChangeResult::Changed;
    const auto path = entry.location.toStdWString();
    const FileHandle file{CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES | DELETE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                      FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (file.value == INVALID_HANDLE_VALUE)
        return changeError(static_cast<LSTATUS>(GetLastError()));
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.value, &info))
        return changeError(static_cast<LSTATUS>(GetLastError()));
    if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0 ||
        folderRevision(info) != entry.revision)
        return StartupChangeResult::Changed;
    // Проверяем фактический путь уже открытого файла и удаляем его по этому же дескриптору.
    std::wstring opened(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(
        file.value, opened.data(), static_cast<DWORD>(opened.size()), FILE_NAME_NORMALIZED);
    if (!length || length >= opened.size() ||
        QString::fromWCharArray(opened.data(), length)
                .compare(QStringLiteral("\\\\?\\") + entry.location, Qt::CaseInsensitive) != 0)
        return StartupChangeResult::Changed;
    if (mode == StartupRemovalMode::DryRun)
        return StartupChangeResult::Planned;
    FILE_DISPOSITION_INFO disposition{TRUE};
    return SetFileInformationByHandle(file.value, FileDispositionInfo, &disposition,
                                      sizeof(disposition))
               ? StartupChangeResult::Applied
               : changeError(static_cast<LSTATUS>(GetLastError()));
}

bool isExpectedHelperImage(HANDLE file, const QString &path)
{
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0 ||
        info.nFileSizeHigh != 0 || info.nFileSizeLow > 16 * 1024 * 1024)
        return false;
    std::wstring opened(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(
        file, opened.data(), static_cast<DWORD>(opened.size()), FILE_NAME_NORMALIZED);
    if (!length || length >= opened.size() ||
        QString::fromWCharArray(opened.data(), length)
                .compare(QStringLiteral("\\\\?\\") + path, Qt::CaseInsensitive) != 0)
        return false;

    QCryptographicHash sha256(QCryptographicHash::Sha256);
    std::array<char, 4096> buffer{};
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr))
            return false;
        if (read == 0)
            break;
        sha256.addData(QByteArrayView(buffer.data(), read));
    }
    return sha256.result().toHex() == QByteArray(systemstartup::helperSha256);
}

} // namespace

StartupChangeResult launchSystemStartupHelper(const systemstartup::Request &request)
{
    const auto arguments = systemstartup::encodeArguments(request);
    if (arguments.empty())
        return StartupChangeResult::ReadOnly;
    const QString helperPath =
        localPath(QDir(QCoreApplication::applicationDirPath())
                      .filePath(QStringLiteral("electroclean-startup-helper.exe")));
    if (probeLocalPath(helperPath) != StartupTarget::Exists)
        return StartupChangeResult::Failed;
    const auto helper = helperPath.toStdWString();
    // Не даём заменить файл, пока Windows обрабатывает запрос UAC и запускает помощник.
    const FileHandle image{CreateFileW(helper.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                       OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)};
    if (image.value == INVALID_HANDLE_VALUE || !isExpectedHelperImage(image.value, helperPath))
        return StartupChangeResult::Failed;

    std::array<wchar_t, MAX_PATH> workingDirectory{};
    const auto length =
        GetSystemDirectoryW(workingDirectory.data(), static_cast<UINT>(workingDirectory.size()));
    const ComApartment com;
    if (!com.available() || !length || length >= workingDirectory.size())
        return StartupChangeResult::Failed;
    SHELLEXECUTEINFOW execution{};
    execution.cbSize = sizeof(execution);
    execution.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    execution.lpVerb = L"runas";
    execution.lpFile = helper.c_str();
    execution.lpParameters = arguments.c_str();
    execution.lpDirectory = workingDirectory.data();
    execution.nShow = SW_HIDE;
    if (!ShellExecuteExW(&execution)) {
        const auto error = GetLastError();
        return error == ERROR_CANCELLED ? StartupChangeResult::ElevationCancelled
                                        : changeError(static_cast<LSTATUS>(error));
    }
    const FileHandle process{execution.hProcess ? execution.hProcess : INVALID_HANDLE_VALUE};
    DWORD code = 0;
    if (process.value == INVALID_HANDLE_VALUE)
        return StartupChangeResult::Failed;
    const DWORD wait = WaitForSingleObject(process.value, 30000);
    if (wait == WAIT_TIMEOUT)
        return StartupChangeResult::Unknown;
    if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(process.value, &code))
        return StartupChangeResult::Failed;
    switch (static_cast<systemstartup::Result>(code)) {
    case systemstartup::Result::Applied:
        return StartupChangeResult::Applied;
    case systemstartup::Result::Changed:
        return StartupChangeResult::Changed;
    case systemstartup::Result::ReadOnly:
        return StartupChangeResult::ReadOnly;
    case systemstartup::Result::AccessDenied:
        return StartupChangeResult::AccessDenied;
    case systemstartup::Result::AlreadyExists:
        return StartupChangeResult::AlreadyExists;
    case systemstartup::Result::UnsafeExecutable:
        return StartupChangeResult::UnsafeExecutable;
    case systemstartup::Result::Failed:
    case systemstartup::Result::InvalidRequest:
        break;
    }
    return StartupChangeResult::Failed;
}

using SystemLaunch = StartupChangeResult (*)(const systemstartup::Request &);
SystemLaunch g_systemLaunch = &launchSystemStartupHelper;

// Меняет только Enabled задачи. Подменяется в тестах, чтобы не трогать планировщик.
using TaskStateChange = StartupChangeResult (*)(const QString &, bool);
StartupChangeResult setScheduledTaskEnabled(const QString &path, bool enabled);
TaskStateChange g_taskStateChange = &setScheduledTaskEnabled;

StartupChangeResult setScheduledTaskEnabled(const QString &path, bool enabled)
{
    struct FreeBString
    {
        void operator()(OLECHAR *value) const { SysFreeString(value); }
    };
    const ComApartment com;
    if (!com.available())
        return StartupChangeResult::Failed;
    Microsoft::WRL::ComPtr<ITaskService> service;
    if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(service.GetAddressOf()))) ||
        !service)
        return StartupChangeResult::Failed;
    const VARIANT empty{};
    if (FAILED(service->Connect(empty, empty, empty, empty)))
        return StartupChangeResult::Failed;
    Microsoft::WRL::ComPtr<ITaskFolder> root;
    const std::unique_ptr<OLECHAR, FreeBString> rootName(SysAllocString(L"\\"));
    if (!rootName || FAILED(service->GetFolder(rootName.get(), root.GetAddressOf())) || !root)
        return StartupChangeResult::Failed;

    const auto taskPath = path.toStdWString();
    const std::unique_ptr<OLECHAR, FreeBString> taskName(SysAllocString(taskPath.c_str()));
    if (!taskName)
        return StartupChangeResult::Failed;
    Microsoft::WRL::ComPtr<IRegisteredTask> task;
    const auto found = root->GetTask(taskName.get(), task.GetAddressOf());
    if (FAILED(found) || !task)
        return found == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? StartupChangeResult::Changed
                                                                 : StartupChangeResult::Failed;
    VARIANT_BOOL current = VARIANT_FALSE;
    if (FAILED(task->get_Enabled(&current)))
        return StartupChangeResult::Failed;
    // Не переключаем задачу, которую уже изменили после чтения списка.
    if ((current == VARIANT_TRUE) == enabled)
        return StartupChangeResult::Changed;
    const auto result = task->put_Enabled(enabled ? VARIANT_TRUE : VARIANT_FALSE);
    if (SUCCEEDED(result))
        return StartupChangeResult::Applied;
    return result == E_ACCESSDENIED ? StartupChangeResult::AccessDenied
                                    : StartupChangeResult::Failed;
}

namespace {

StartupChangeResult launchSystemStartupHelper(systemstartup::Source source,
                                              const StartupEntry &entry,
                                              systemstartup::Action action)
{
    return g_systemLaunch({source, entry.name.toStdWString(),
                           QString::fromLatin1(entry.revision).toStdWString(), action});
}

StartupChangeResult addSystemRegistryEntry(const QString &name, const QString &path)
{
    const auto executable = path.toStdWString();
    if (!systemstartup::validExecutablePath(executable) ||
        probeLocalPath(path) != StartupTarget::Exists)
        return StartupChangeResult::UnsafeExecutable;
    const ComApartment com;
    if (!com.available())
        return StartupChangeResult::Failed;
    const auto under = [&executable](REFKNOWNFOLDERID id) {
        return systemstartup::isUnderDirectory(
            executable, QDir::toNativeSeparators(knownFolderPath(id)).toStdWString());
    };
    if (!under(FOLDERID_ProgramFiles) && !under(FOLDERID_ProgramFilesX86))
        return StartupChangeResult::UnsafeExecutable;

    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(executable.c_str(), GetFileExInfoStandard, &info))
        return changeError(static_cast<LSTATUS>(GetLastError()));
    if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0)
        return StartupChangeResult::UnsafeExecutable;
    const auto revision = systemstartup::fileRevision(fileStamp(info));
    if (revision.empty())
        return StartupChangeResult::Failed;
    return g_systemLaunch({systemstartup::Source::Run64, name.toStdWString(), revision,
                           systemstartup::Action::Add, executable});
}

StartupChangeResult addSystemShortcut(const QString &name, const QString &path,
                                      const QString &arguments)
{
    if (path.size() >= MAX_PATH || !path.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) ||
        path.contains(u'"') || arguments.size() > 1023 || arguments.contains(QChar::Null) ||
        arguments.contains(u'\n') || arguments.contains(u'\r') ||
        probeLocalPath(path) != StartupTarget::Exists)
        return StartupChangeResult::InvalidInput;
    const auto executable = path.toStdWString();
    if (!systemstartup::validName(systemstartup::Source::CommonFolder, name.toStdWString()) ||
        !systemstartup::validExecutablePath(executable))
        return StartupChangeResult::InvalidInput;
    const DWORD attributes = GetFileAttributesW(executable.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return StartupChangeResult::InvalidInput;

    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(executable.c_str(), GetFileExInfoStandard, &info))
        return changeError(static_cast<LSTATUS>(GetLastError()));
    const auto revision = systemstartup::fileRevision(fileStamp(info));
    if (revision.empty())
        return StartupChangeResult::Failed;
    return g_systemLaunch({systemstartup::Source::CommonFolder, name.toStdWString(), revision,
                           systemstartup::Action::Add, executable, arguments.toStdWString()});
}

} // namespace

WindowsStartupManager::WindowsStartupManager()
    : m_includeScheduler(true), m_allowSystemElevation(true)
{
    const QString currentVersion = QStringLiteral("SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\");
    const QString run = currentVersion + QLatin1String("Run");
    const QString runOnce = currentVersion + QLatin1String("RunOnce");
    const QString approval = currentVersion + QLatin1String("Explorer\\StartupApproved\\");
    const QString runApproval = approval + QLatin1String("Run");
    const QString folderApproval = approval + QLatin1String("StartupFolder");
    m_registry = {{Scope::User, StartupSource::Run, run, View::Native, {runApproval}},
                  {Scope::User, StartupSource::RunOnce, runOnce, View::Native, {}},
                  {Scope::Machine, StartupSource::Run, run, View::Native, {runApproval}},
                  {Scope::Machine, StartupSource::RunOnce, runOnce, View::Native, {}}};
    SYSTEM_INFO system{};
    GetNativeSystemInfo(&system);
    if (system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
        system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        m_registry.append({Scope::Machine,
                           StartupSource::Run,
                           run,
                           View::X86,
                           {approval + QLatin1String("Run32")}});
        m_registry.append({Scope::Machine, StartupSource::RunOnce, runOnce, View::X86, {}});
    }
    m_folders = {{Scope::User, {}, {folderApproval}}, {Scope::Machine, {}, {folderApproval}}};
}

WindowsStartupManager::WindowsStartupManager(QList<RegistryLocation> registry,
                                             QList<FolderLocation> folders)
    : m_registry(std::move(registry)), m_folders(std::move(folders))
{
}

StartupSnapshot WindowsStartupManager::load(const Cancelled &cancelled,
                                            const Progress &progress) const
{
    StartupSnapshot result;
    const auto total =
        static_cast<int>(m_registry.size() + m_folders.size()) + (m_includeScheduler ? 1 : 0);
    int completed = 0;
    progress(completed, total);
    for (const auto &location : m_registry) {
        if (cancelled())
            return result;
        readRegistry(location, m_allowSystemElevation, cancelled, result);
        progress(++completed, total);
    }
    const ComApartment com;
    for (const auto &location : m_folders) {
        if (cancelled())
            break;
        readFolder(location, com.available(), m_allowSystemElevation, cancelled, result);
        progress(++completed, total);
    }
    if (m_includeScheduler && !cancelled()) {
        auto tasks = com.available() ? readScheduledStartupTasks(cancelled)
                                     : ScheduledStartupSnapshot{{}, true};
        if (tasks.incomplete)
            result.incompleteSources.append(
                QCoreApplication::translate("WindowsStartupManager", "Планировщик заданий"));
        for (auto &task : tasks.entries) {
            if (cancelled())
                return result;
            // У задачи может быть другое окружение, поэтому переменные не подставляем.
            if (!task.executablePath.contains(u'%'))
                task.entry.target = probeTarget(task.executablePath);
            result.entries.append(std::move(task.entry));
        }
        progress(++completed, total);
    }
    return result;
}

StartupChangeResult WindowsStartupManager::setEnabled(const StartupEntry &entry, bool enabled) const
{
    const auto expected = enabled ? StartupStatus::Disabled : StartupStatus::Enabled;
    if (!entry.canToggle || entry.status != expected)
        return StartupChangeResult::ReadOnly;
    if (entry.source == StartupSource::ScheduledTask) {
        if (!m_allowSystemElevation || !entry.requiresElevation ||
            !entry.location.startsWith(u'\\'))
            return StartupChangeResult::ReadOnly;
        return g_taskStateChange(entry.location, enabled);
    }
    if (!hasNamedRevision(entry))
        return StartupChangeResult::ReadOnly;
    const auto action = enabled ? systemstartup::Action::Enable : systemstartup::Action::Disable;

    if (entry.source == StartupSource::Run) {
        for (const auto &location : m_registry) {
            if (location.source != StartupSource::Run || location.approval.key.isEmpty() ||
                registryLabel(location) != entry.location)
                continue;
            if (location.scope == Scope::Machine) {
                if (m_allowSystemElevation && entry.requiresElevation)
                    return launchSystemStartupHelper(systemRunSource(location.view), entry, action);
            } else if (!entry.requiresElevation) {
                return changeRegistry(location, entry, enabled);
            }
        }
    } else if (entry.source == StartupSource::Folder && validFileName(entry.name)) {
        for (const auto &location : m_folders) {
            const QString folder = matchingFolder(location, entry);
            if (folder.isEmpty() || location.approval.key.isEmpty())
                continue;
            if (location.scope == Scope::Machine) {
                if (m_allowSystemElevation && entry.requiresElevation)
                    return launchSystemStartupHelper(systemstartup::Source::CommonFolder, entry,
                                                     action);
                continue;
            }
            if (entry.requiresElevation)
                continue;
            const auto verification = verifyFolderEntry(folder, entry);
            return verification == StartupChangeResult::Planned
                       ? writeApproval(location.approval, entry, enabled)
                       : verification;
        }
    }
    return StartupChangeResult::ReadOnly;
}

StartupChangeResult WindowsStartupManager::add(const NewStartupEntry &entry) const
{
    const QString name = entry.name.trimmed();
    const QString path = localPath(entry.executable.trimmed());
    if (name.isEmpty() || name.size() > 128 ||
        std::any_of(name.cbegin(), name.cend(), [](QChar c) { return c.unicode() < 32; }))
        return StartupChangeResult::InvalidInput;
    if (entry.systemWide) {
        if (!m_allowSystemElevation)
            return StartupChangeResult::ReadOnly;
        if (entry.source == StartupSource::Run) {
            if (!entry.arguments.isEmpty())
                return StartupChangeResult::InvalidInput;
            return addSystemRegistryEntry(name, path);
        }
        if (entry.source == StartupSource::Folder)
            return addSystemShortcut(name, path, entry.arguments);
        return StartupChangeResult::InvalidInput;
    }
    if (path.size() >= MAX_PATH || !path.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) ||
        path.contains(u'"') || entry.arguments.size() > 1023 ||
        entry.arguments.contains(QChar::Null) || entry.arguments.contains(u'\n') ||
        entry.arguments.contains(u'\r') || probeLocalPath(path) != StartupTarget::Exists)
        return StartupChangeResult::InvalidInput;
    const DWORD attributes = GetFileAttributesW(path.toStdWString().c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return StartupChangeResult::InvalidInput;

    if (entry.source == StartupSource::Run) {
        QString command = u'"' + path + u'"';
        if (!entry.arguments.isEmpty())
            command += u' ' + entry.arguments;
        for (const auto &location : m_registry) {
            if (managedRun(location))
                return addRegistry(location, name, command);
        }
    } else if (entry.source == StartupSource::Folder) {
        for (const auto &location : m_folders) {
            if (location.scope == Scope::User)
                return addShortcut(location, name, path, entry.arguments);
        }
    }
    return StartupChangeResult::ReadOnly;
}

StartupChangeResult WindowsStartupManager::remove(const StartupEntry &entry,
                                                  StartupRemovalMode mode) const
{
    if (!entry.canRemove || !hasNamedRevision(entry) ||
        (mode != StartupRemovalMode::DryRun && mode != StartupRemovalMode::Apply))
        return StartupChangeResult::ReadOnly;
    if (entry.source == StartupSource::Run) {
        for (const auto &location : m_registry) {
            const bool systemEntry = location.scope == Scope::Machine;
            if (location.source != StartupSource::Run ||
                registryLabel(location) != entry.location ||
                systemEntry != entry.requiresElevation || (systemEntry && !m_allowSystemElevation))
                continue;
            if (systemEntry && mode == StartupRemovalMode::Apply)
                return launchSystemStartupHelper(systemRunSource(location.view), entry,
                                                 systemstartup::Action::Remove);

            RegistryKey key;
            const REGSAM access =
                KEY_QUERY_VALUE | (mode == StartupRemovalMode::Apply ? KEY_SET_VALUE : 0);
            const auto open = openKey(location.scope, location.key, location.view, key, access);
            if (open != ERROR_SUCCESS)
                return changeError(open);
            const auto verified = verifyRegistryValue(key.get(), entry);
            if (verified != StartupChangeResult::Planned || mode == StartupRemovalMode::DryRun)
                return verified;
            const auto result = RegDeleteValueW(key.get(), entry.name.toStdWString().c_str());
            return result == ERROR_SUCCESS ? StartupChangeResult::Applied : changeError(result);
        }
    } else if (entry.source == StartupSource::Folder && validFileName(entry.name) &&
               isShortcut(entry.name)) {
        for (const auto &location : m_folders) {
            const bool systemEntry = location.scope == Scope::Machine;
            if (systemEntry != entry.requiresElevation || (systemEntry && !m_allowSystemElevation))
                continue;
            const QString folder = matchingFolder(location, entry);
            if (folder.isEmpty())
                continue;
            if (!systemEntry)
                return removeShortcut(folder, entry, mode);
            if (mode == StartupRemovalMode::DryRun)
                return verifyFolderEntry(folder, entry);
            return launchSystemStartupHelper(systemstartup::Source::CommonFolder, entry,
                                             systemstartup::Action::Remove);
        }
    }
    return StartupChangeResult::ReadOnly;
}

} // namespace electroclean
