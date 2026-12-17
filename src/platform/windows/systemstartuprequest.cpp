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

std::wstring encodeArguments(const Request &request)
{
    if (!validName(request.source, request.name) || !validRevision(request.revision))
        return {};
    // В аргументах только ASCII: имя не может добавить ключ командной строки или путь.
    std::wstring arguments(sourceToken(request.source));
    arguments += L' ';
    arguments += hex(reinterpret_cast<const unsigned char *>(request.name.data()),
                     request.name.size() * sizeof(wchar_t));
    arguments += L' ';
    arguments += request.revision;
    arguments += request.enabled ? L" enable" : L" disable";
    return arguments;
}

std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action)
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

    constexpr std::size_t charsPerUnit = 2 * sizeof(wchar_t);
    if (!validRevision(revision) || (action != L"enable" && action != L"disable") ||
        encodedName.empty() || encodedName.size() > maxNameLength * charsPerUnit ||
        encodedName.size() % charsPerUnit != 0)
        return std::nullopt;
    std::wstring name(encodedName.size() / charsPerUnit, L'\0');
    auto *bytes = reinterpret_cast<unsigned char *>(name.data());
    for (std::size_t i = 0; i < encodedName.size(); i += 2) {
        const int hi = nibble(encodedName[i]);
        const int lo = nibble(encodedName[i + 1]);
        if (hi < 0 || lo < 0)
            return std::nullopt;
        bytes[i / 2] = static_cast<unsigned char>((hi << 4) | lo);
    }
    if (!validName(kind, name))
        return std::nullopt;
    return Request{kind, std::move(name), std::wstring(revision), action == L"enable"};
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
