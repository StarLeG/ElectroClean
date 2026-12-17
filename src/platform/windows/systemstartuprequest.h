// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPREQUEST_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPREQUEST_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace electroclean::systemstartup {

// Помощник сам сопоставляет эти источники с фиксированными путями Windows.
// Запрос не содержит пути к ключу, каталогу или исполняемому файлу.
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
    Remove
};
enum class Result : unsigned long
{
    Applied = 0,
    Changed = 10,
    ReadOnly,
    AccessDenied,
    Failed,
    InvalidRequest
};

inline constexpr std::uint32_t maxRegistryCommandBytes = 65536;

struct Request
{
    Source source;
    std::wstring name;
    std::wstring revision;
    Action action;
};

bool validName(Source source, std::wstring_view name);
bool validRequest(const Request &request);
std::wstring encodeArguments(const Request &request);
std::optional<Request> decodeArguments(std::wstring_view source, std::wstring_view encodedName,
                                       std::wstring_view revision, std::wstring_view action);

std::wstring registryRevision(std::uint32_t type, const void *value, std::uint32_t size);
std::wstring fileRevision(const std::array<std::uint32_t, 6> &fileStamp);

} // namespace electroclean::systemstartup

#endif
