// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPREQUEST_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPREQUEST_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace electroclean::systemstartup {

// Помощник сам сопоставляет источники с фиксированными путями Windows.
// Для добавления передаётся только целевой .exe, не произвольная команда или ключ.
enum class Source
{
    Run64,
    Run32,
    CommonFolder
};
enum class Action
{
    Enable,
    Disable,
    Remove,
    Add
};
enum class Result : unsigned long
{
    Applied = 0,
    Changed = 10,
    ReadOnly,
    AccessDenied,
    Failed,
    InvalidRequest,
    AlreadyExists,
    UnsafeExecutable
};

inline constexpr std::uint32_t maxRegistryCommandBytes = 65536;

struct Request
{
    Source source;
    std::wstring name;
    std::wstring revision;
    Action action;
    std::wstring executable{};
    // Аргументы ярлыка общей папки. Для системного Run остаются пустыми:
    // туда передаётся только путь к .exe, без командной строки.
    std::wstring arguments{};
};

bool validName(Source source, std::wstring_view name);
bool validExecutablePath(std::wstring_view path);
bool isUnderDirectory(std::wstring_view path, std::wstring_view directory);
bool validRequest(const Request &request);
std::wstring encodeArguments(const Request &request);
std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action,
                                       std::wstring_view encodedExecutable = {});
// Шестое поле обязательно для ярлыка общей папки и отличает пустые аргументы
// от запроса, где их не передали. Для остальных действий оно отвергается.
std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action,
                                       std::wstring_view encodedExecutable,
                                       std::wstring_view encodedArguments);

std::wstring registryRevision(std::uint32_t type, const void *value, std::uint32_t size);
std::wstring fileRevision(const std::array<std::uint32_t, 6> &fileStamp);

} // namespace electroclean::systemstartup

#endif
