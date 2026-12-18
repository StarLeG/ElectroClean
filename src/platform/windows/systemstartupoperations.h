// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPOPERATIONS_H
#define ELECTROCLEAN_PLATFORM_WINDOWS_SYSTEMSTARTUPOPERATIONS_H

#include "systemstartuprequest.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace electroclean::systemstartup {

// Помощник передаёт HKLM и системную общую папку. Корень и папку можно подменить
// только в коде тестов: протокол командной строки никогда их не принимает.
Result applyRequest(const Request &request, HKEY machineRoot, const std::wstring &commonFolder);

} // namespace electroclean::systemstartup

#endif
