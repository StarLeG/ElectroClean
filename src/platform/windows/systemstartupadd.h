// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPADD_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPADD_H

#include "systemstartupoperations.h"

#include <vector>

namespace electroclean::systemstartup {

bool hasTrustedWritePermissions(PSID owner, PACL dacl, bool driveRoot);

// Записывает REG_SZ после проверки файла вызывающим кодом; отдельная функция нужна
// для тестов транзакции в песочнице. Помощник вызывает только addTrustedRunValue().
Result addVerifiedRunValue(const Request &request, HKEY machineRoot);
Result addTrustedRunValue(const Request &request, HKEY machineRoot,
                          const std::vector<std::wstring> &programRoots);

// Создаёт ярлык во временном каталоге и переносит его в commonFolder без замены.
// commonFolder подменяется в тестах; помощник передаёт только общую папку Windows.
Result addTrustedShortcut(const Request &request, const std::wstring &commonFolder);

} // namespace electroclean::systemstartup

#endif
