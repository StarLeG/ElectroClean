// SPDX-License-Identifier: GPL-3.0-or-later

#include "systemstartuprequest.h"

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include <windows.h>
#include <bcrypt.h>

namespace electroclean::systemstartup {
namespace {

constexpr wchar_t digits[] = L"0123456789abcdef";
constexpr std::size_t maxNameLength = 1024;
constexpr std::size_t maxExecutableLength = 259;
constexpr std::size_t maxShortcutArguments = 1023;
constexpr std::size_t revisionSize = 64;
static_assert(sizeof(wchar_t) == 2);

std::wstring hex(const unsigned char *data, std::size_t size)
{
    std::wstring result(size * 2, L'0');
    for (std::size_t i = 0; i < size; ++i) {
        result[i * 2] = digits[data[i] >> 4];
        result[i * 2 + 1] = digits[data[i] & 15];
    }
    return result;
}

int nibble(wchar_t value)
{
    if (value >= L'0' && value <= L'9')
        return value - L'0';
    if (value >= L'a' && value <= L'f')
        return value - L'a' + 10;
    return -1;
}

std::optional<std::wstring> decodeUtf16(std::wstring_view encoded, std::size_t limit)
{
    constexpr std::size_t charsPerUnit = 2 * sizeof(wchar_t);
    if (encoded.empty())
        return std::wstring{};
    if (encoded.size() > limit * charsPerUnit || encoded.size() % charsPerUnit != 0)
        return std::nullopt;
    std::wstring text(encoded.size() / charsPerUnit, L'\0');
    auto *bytes = reinterpret_cast<unsigned char *>(text.data());
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const int hi = nibble(encoded[i]);
        const int lo = nibble(encoded[i + 1]);
        if (hi < 0 || lo < 0)
            return std::nullopt;
        bytes[i / 2] = static_cast<unsigned char>((hi << 4) | lo);
    }
    return text;
}

bool validShortcutArguments(std::wstring_view arguments)
{
    return arguments.size() <= maxShortcutArguments &&
           std::none_of(arguments.begin(), arguments.end(),
                        [](wchar_t c) { return c == L'\0' || c == L'\r' || c == L'\n'; });
}

bool validRevision(std::wstring_view revision)
{
    return revision.size() == revisionSize &&
           std::all_of(revision.begin(), revision.end(), [](wchar_t c) { return nibble(c) >= 0; });
}

std::wstring_view sourceToken(Source source)
{
    switch (source) {
    case Source::Run64:
        return L"run64";
    case Source::Run32:
        return L"run32";
    case Source::CommonFolder:
        return L"common-folder";
    }
    return {};
}

std::wstring_view actionToken(Action action)
{
    switch (action) {
    case Action::Enable:
        return L"enable";
    case Action::Disable:
        return L"disable";
    case Action::Remove:
        return L"remove";
    case Action::Add:
        return L"add";
    }
    return {};
}

bool isShortcut(std::wstring_view name)
{
    constexpr int suffixSize = 4;
    if (name.size() <= suffixSize)
        return false;
    const auto suffix = name.substr(name.size() - suffixSize);
    return CompareStringOrdinal(suffix.data(), suffixSize, L".lnk", suffixSize, TRUE) ==
               CSTR_EQUAL ||
           CompareStringOrdinal(suffix.data(), suffixSize, L".url", suffixSize, TRUE) == CSTR_EQUAL;
}

bool reservedDeviceName(std::wstring_view name)
{
    name = name.substr(0, name.find(L'.'));
    while (!name.empty() && name.back() == L' ')
        name.remove_suffix(1);
    std::wstring base(name);
    for (auto &character : base) {
        if (character >= L'a' && character <= L'z')
            character = static_cast<wchar_t>(character - L'a' + L'A');
    }
    if (base == L"CON" || base == L"PRN" || base == L"AUX" || base == L"NUL" || base == L"CONIN$" ||
        base == L"CONOUT$")
        return true;
    const std::wstring_view device(base);
    return device.size() == 4 && (device.substr(0, 3) == L"COM" || device.substr(0, 3) == L"LPT") &&
           std::wstring_view(L"123456789¹²³").find(device.back()) != std::wstring_view::npos;
}

std::wstring digest(unsigned char *bytes, ULONG size)
{
    std::array<unsigned char, 32> result{};
    if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes, size, result.data(),
                                   static_cast<ULONG>(result.size()))))
        return {};
    return hex(result.data(), result.size());
}

} // namespace

bool validName(Source source, std::wstring_view name)
{
    if (sourceToken(source).empty() || name.empty() || name.size() > maxNameLength ||
        std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < L' '; }))
        return false;
    if (source != Source::CommonFolder)
        return true;
    return name.back() != L' ' && name.back() != L'.' &&
           name.find_first_of(L"<>\"|?*:/\\") == std::wstring_view::npos &&
           !reservedDeviceName(name);
}

bool validExecutablePath(std::wstring_view path)
{
    if (path.size() <= 7 || path.size() > maxExecutableLength || path[1] != L':' ||
        path[2] != L'\\' || path.find(L'%') != path.npos ||
        !((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')))
        return false;
    for (std::size_t start = 3; start <= path.size();) {
        const auto next = path.find(L'\\', start);
        if (!validName(Source::CommonFolder,
                       path.substr(start, next == path.npos ? next : next - start)))
            return false;
        if (next == path.npos)
            break;
        start = next + 1;
    }
    const auto suffix = path.substr(path.size() - 4);
    return CompareStringOrdinal(suffix.data(), 4, L".exe", 4, TRUE) == CSTR_EQUAL;
}

bool isUnderDirectory(std::wstring_view path, std::wstring_view directory)
{
    while (directory.size() > 3 && directory.back() == L'\\')
        directory.remove_suffix(1);
    if (directory.size() <= 3 || directory.size() >= path.size() ||
        directory.size() > maxExecutableLength || path[directory.size()] != L'\\')
        return false;
    const auto length = static_cast<int>(directory.size());
    return CompareStringOrdinal(path.data(), length, directory.data(), length, TRUE) == CSTR_EQUAL;
}

bool validRequest(const Request &request)
{
    if (!validName(request.source, request.name) || !validRevision(request.revision) ||
        actionToken(request.action).empty())
        return false;
    if (request.action == Action::Add) {
        if (request.source == Source::Run64)
            return request.arguments.empty() && validExecutablePath(request.executable);
        if (request.source == Source::CommonFolder)
            return validExecutablePath(request.executable) &&
                   validShortcutArguments(request.arguments);
        return false;
    }
    return request.executable.empty() && request.arguments.empty() &&
           (request.action != Action::Remove || request.source != Source::CommonFolder ||
            isShortcut(request.name));
}

std::wstring encodeArguments(const Request &request)
{
    if (!validRequest(request))
        return {};
    // В аргументах только ASCII: имя не может добавить ключ командной строки или путь.
    std::wstring arguments(sourceToken(request.source));
    arguments += L' ';
    arguments += hex(reinterpret_cast<const unsigned char *>(request.name.data()),
                     request.name.size() * sizeof(wchar_t));
    arguments += L' ';
    arguments += request.revision;
    arguments += L' ';
    arguments += actionToken(request.action);
    if (request.action == Action::Add) {
        arguments += L' ';
        arguments += hex(reinterpret_cast<const unsigned char *>(request.executable.data()),
                         request.executable.size() * sizeof(wchar_t));
        if (request.source == Source::CommonFolder) {
            arguments += L' ';
            arguments += hex(reinterpret_cast<const unsigned char *>(request.arguments.data()),
                             request.arguments.size() * sizeof(wchar_t));
        }
    }
    return arguments;
}

std::optional<Request> decodeFields(std::wstring_view source, std::wstring_view encodedName,
                                    std::wstring_view revision, std::wstring_view action,
                                    std::wstring_view encodedExecutable, bool argumentsPresent,
                                    std::wstring_view encodedArguments)
{
    Source kind;
    if (source == sourceToken(Source::Run64))
        kind = Source::Run64;
    else if (source == sourceToken(Source::Run32))
        kind = Source::Run32;
    else if (source == sourceToken(Source::CommonFolder))
        kind = Source::CommonFolder;
    else
        return std::nullopt;

    Action operation;
    if (action == actionToken(Action::Enable))
        operation = Action::Enable;
    else if (action == actionToken(Action::Disable))
        operation = Action::Disable;
    else if (action == actionToken(Action::Remove))
        operation = Action::Remove;
    else if (action == actionToken(Action::Add))
        operation = Action::Add;
    else
        return std::nullopt;

    if (!validRevision(revision))
        return std::nullopt;
    auto name = decodeUtf16(encodedName, maxNameLength);
    if (!name)
        return std::nullopt;
    Request request{kind, std::move(*name), std::wstring(revision), operation};
    if (operation == Action::Add) {
        auto executable = decodeUtf16(encodedExecutable, maxExecutableLength);
        if (!executable)
            return std::nullopt;
        request.executable = std::move(*executable);
        if (kind == Source::CommonFolder) {
            // Пустые аргументы ярлыка допустимы, но поле обязательно: без него
            // запрос общей папки неотличим от добавления в системный Run.
            if (!argumentsPresent)
                return std::nullopt;
            auto shortcutArguments = decodeUtf16(encodedArguments, maxShortcutArguments);
            if (!shortcutArguments)
                return std::nullopt;
            request.arguments = std::move(*shortcutArguments);
        } else if (argumentsPresent) {
            return std::nullopt;
        }
    } else if (!encodedExecutable.empty() || argumentsPresent) {
        return std::nullopt;
    }
    if (!validRequest(request))
        return std::nullopt;
    return request;
}

std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action,
                                       std::wstring_view encodedExecutable)
{
    return decodeFields(source, encodedName, revision, action, encodedExecutable, false, {});
}

std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action,
                                       std::wstring_view encodedExecutable,
                                       std::wstring_view encodedArguments)
{
    return decodeFields(source, encodedName, revision, action, encodedExecutable, true,
                        encodedArguments);
}

std::wstring registryRevision(std::uint32_t type, const void *value, std::uint32_t size)
{
    if (!value || size == 0 || size > maxRegistryCommandBytes)
        return {};
    std::vector<unsigned char> bytes(sizeof(type) + size);
    std::memcpy(bytes.data(), &type, sizeof(type));
    std::memcpy(bytes.data() + sizeof(type), value, size);
    return digest(bytes.data(), static_cast<ULONG>(bytes.size()));
}

std::wstring fileRevision(const std::array<std::uint32_t, 6> &fileStamp)
{
    auto bytes = fileStamp;
    return digest(reinterpret_cast<unsigned char *>(bytes.data()),
                  static_cast<ULONG>(sizeof(bytes)));
}

} // namespace electroclean::systemstartup
