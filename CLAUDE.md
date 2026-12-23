# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Что это

ElectroClean — деинсталлятор с глубокой очисткой остатков, монитором установки и менеджером автозапуска. Свободный функциональный аналог CrystalIDEA Uninstall Tool, написанный с нуля. Платформы: Windows 10/11 (основная) и Linux (Ubuntu/Debian, Fedora, Arch).

Требования — в `Doc/TZ.md`. В Windows реализованы каталог программ и Appx, мастер одиночного и пакетного удаления, поиск остатков, карантин с восстановлением, экспорт и просмотр автозагрузки (`Run` / `RunOnce`, папки и задачи с триггером при входе). Для поддерживаемых записей текущего пользователя есть одиночное и пакетное переключение и удаление; удаление требует проверки и подтверждения. Добавляются значения `Run` и ярлыки `.lnk`. Системные записи `Run` и общей папки можно переключать и удалять по одной через UAC. В системный `Run` можно добавлять локальные `.exe` из защищённых каталогов Program Files без аргументов. В общую папку автозагрузки можно добавлять ярлык локального `.exe` с аргументами; существующий ярлык не перезаписывается. Задачи планировщика с триггером при входе и понятным состоянием включаются и выключаются по одной: меняется только состояние задачи, триггер и команда остаются. Следом — удаление и создание таких задач, затем монитор установки. Бэкенд для Linux пока возвращает пустой список.

## Юридические ограничения

Uninstall Tool — проприетарный продукт. Не копировать его код, тексты, иконки, скриншоты, название. Реализуются только функциональные идеи, своим кодом и со своим дизайном. Все иконки — собственные, из Qt/системной темы или с лицензией, совместимой с проектом (CC0/MIT/Apache); источники фиксировать в `THIRD_PARTY_NOTICES.md`. В документации явно указать, что товарные знаки CrystalIDEA/Uninstall Tool не используются и проект с ними не связан.

## Стек

- C++17, Qt 6.5+ (целиться на актуальный Qt 6 LTS), CMake ≥ 3.21, Ninja.
- Модули: Core, Gui, Widgets, Network, Concurrent, LinguistTools, Test, SQL (драйвер QSQLITE). Основной UI — Qt Widgets.
- Запрещены модули Qt, доступные только под GPL/коммерческой лицензией (Qt Charts, Qt Data Visualization, Qt Virtual Keyboard и т.п.). Графики рисовать самому через QPainter.
- Новый синтаксис `connect`, без макросов `SIGNAL`/`SLOT`, без устаревших API Qt.
- Владение: parent-child для QObject; `std::unique_ptr` / `QScopedPointer` там, где родителя нет. Голый `new` без владельца недопустим.
- Стиль: camelCase, поля классов с префиксом `m_`, отступ 4 пробела, `.clang-format` в репозитории.
- Тяжёлые операции (сканирование диска и реестра) — только вне GUI-потока (`QtConcurrent` / `QThreadPool` / worker-QObject в `QThread`), с прогрессом и отменой.
- Комментарии и тексты интерфейса по умолчанию на русском; все пользовательские строки через `tr()`, переводы ru/en в `.ts` (`qt_add_translations`). Язык определяется по системе, переключатель — в настройках.
- Предупреждения: `-Wall -Wextra`, на MSVC `/W4`; статический анализ — clang-tidy.

## Лицензия

Проект — GPL-3.0-or-later. В каждом исходнике заголовок `SPDX-License-Identifier: GPL-3.0-or-later`. Qt линкуется динамически под LGPLv3 (на Windows — `windeployqt` рядом с exe, не статическая сборка); тексты лицензий Qt (LGPLv3/GPLv3) поставляются в `licenses/` дистрибутива, в README указываются версия Qt и ссылка на исходники (https://download.qt.io, code.qt.io). В окне «О программе» — кнопка «О Qt» (`QApplication::aboutQt()`). Никакой телеметрии и аналитики.

## Архитектура

Платформозависимый код изолирован за интерфейсами `IPlatformBackend`, `IStartupManager`, `IInstallTracker`, `ILeftoverScanner`. Реализации лежат в `src/platform/windows` и `src/platform/linux`, выбор — в CMake через `if(WIN32)` / `if(UNIX)`.

```
electroclean/
  CMakeLists.txt, LICENSE, README.md (ru + en), CHANGELOG.md,
  THIRD_PARTY_NOTICES.md, CONTRIBUTING.md, SECURITY.md, .clang-format,
  .github/workflows/ (build, release), docs/, resources/, translations/
  src/core/      — модели данных и бизнес-логика без UI (библиотека electroclean_core)
  src/platform/  — бэкенды windows/ и linux/
  src/ui/        — окна, диалоги, модели QAbstractTableModel
  src/cli/       — консольный режим (electroclean-cli)
  tests/         — Qt Test
```

Список программ — `QAbstractTableModel` + `QSortFilterProxyModel`: мгновенный фильтр по вводу в строке поиска, без блокировки UI даже на 2000+ записях. Данные проекта (автор, ссылки, реквизиты) — в одном месте, `src/core/projectinfo.h/.cpp` или `resources/project.json`, без дублирования по коду.

## Функциональные области

1. **Список программ и группы.** Windows: «Приложения», «Системные», «Скрытые» (`SystemComponent=1`), «Microsoft Store Apps»; источники — ключи Uninstall в HKLM (64/32-бит, WOW6432Node) и HKCU, Appx-пакеты. Linux: dpkg/apt, rpm, pacman, Flatpak, Snap, AppImage, `.desktop`-файлы. Колонки: имя, издатель, версия, размер, дата установки, путь, разрядность, «Отслежено».
2. **Мастер удаления.** Штатный деинсталлятор, затем сканирование остатков (ФС и реестр на Windows; конфиги и кэш на Linux). Результаты — дерево с чекбоксами, экспорт в XML и JSON. Занятые файлы — отложенное удаление (`MoveFileEx` с `MOVEFILE_DELAY_UNTIL_REBOOT` на Windows, одноразовая задача на Linux). Перед удалением — поиск и предложение завершить процессы программы. Подробный лог каждой операции. Сопоставление остатков по имени, издателю, `InstallLocation`, GUID с оценкой уверенности; низкая уверенность по умолчанию не отмечается.
3. **Принудительное удаление** — тот же мастер без запуска штатного деинсталлятора.
4. **Пакетное удаление** — мультивыбор: принудительное (общий список остатков), чистка только записей списка (с явным предупреждением), последовательная деинсталляция.
5. **Монитор установки** — без драйвера ядра. Windows: ETW-сессия (Kernel-File / Kernel-Registry / Kernel-Process) с фильтрацией по дереву процессов инсталлятора; запасной режим «до/после» без прав администратора. Linux: fanotify/inotify плюс сверка с базой пакетного менеджера. Хранилище отслеженных данных — SQLite в локальном профиле пользователя.
6. **Автозагрузка.** Windows: Run/RunOnce (HKLM/HKCU), папки Startup, задания планировщика «при входе». Linux: `~/.config/autostart`, `/etc/xdg/autostart`, systemd --user.
7. **Портативный режим** — если рядом с exe лежит `portable.flag`, настройки (`QSettings` в IniFormat) хранятся в папке программы. Кэш и данные отслеженных установок остаются локально. Дистрибутивы: portable-ZIP для Windows, AppImage для Linux.

Дополнительно: чёрный список защищённых путей (никогда не удалять Windows, System32, WinSxS, boot, `/usr`, `/etc` и т.п.), карантин с восстановлением вместо немедленного удаления, точка восстановления Windows, режим dry run, интеграция с winget (и Flatpak/Snap на Linux), экспорт списка в CSV/JSON/HTML, очистка временных файлов, тёмная/светлая тема по системе, проверка обновлений через GitHub Releases API (только по кнопке или раз в N дней, отключается).

Права: основной UI работает без повышения. Операции, требующие прав, идут через отдельный запрос (UAC на Windows, polkit/pkexec на Linux) с объяснением, зачем они нужны.

## CLI

`electroclean-cli`: команды `list`, `uninstall`, `force-remove`, `scan`, `startup` (list/add/disable/remove), `export`. Машиночитаемый вывод `--json` и коды возврата.

## Сборка и тесты

CMake presets: `windows-msvc`, `linux-gcc`. Опции: `ELECTROCLEAN_BUILD_TESTS`, `ELECTROCLEAN_BUILD_CLI`. На этой машине Qt 6.12.0 стоит в `D:/Qt/6.12.0/msvc2022_64` (комплект MSVC 2022), и пресет `windows-msvc` указывает туда по умолчанию; другой путь передаётся через `-DCMAKE_PREFIX_PATH`.

Сборка компилятором MSVC, поэтому перед CMake нужно окружение Visual Studio:

```bat
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmake --preset windows-msvc
cmake --build --preset windows-msvc
```

`qt_standard_project_setup()` складывает готовые программы в корень каталога сборки: `build/windows-msvc/electroclean.exe`, `electroclean-cli.exe` и бинарники тестов. Предупреждение `vswhere.exe is not recognized` от `vcvars64.bat` на сборку не влияет.

Тесты запускаются самим бинарником (нужен `bin` Qt в `PATH`):

```bat
set PATH=D:\Qt\6.12.0\msvc2022_64\bin;%PATH%
build\windows-msvc\tst_projectinfo.exe
```

Имя одного тестового слота передаётся аргументом. `ctest --preset windows-msvc` эквивалентен, но в этом окружении его вывод через `cmd /c` буферизуется и выглядит как зависание — прямой запуск надёжнее.

Опасные операции (удаление) — только через слой с dry-run и интеграционными тестами в песочнице: временный каталог и тестовая ветка реестра `HKCU\Software\ElectroCleanTest`.

CI (GitHub Actions, `.github/workflows/build.yml`): форматирование clang-format, затем матрица сборок — Windows/MSVC и Linux/GCC на Qt 6.12, Linux/Clang, Linux/GCC на минимальной Qt 6.5, — плюс отдельные задания ASan+UBSan, clang-tidy и покрытия (lcov, выгрузка в Codecov без падения при недоступности). Анализ CodeQL — в `.github/workflows/codeql.yml`, обновление версий actions — через `.github/dependabot.yml`. Предупреждения компилятора в CI считаются ошибками (`CMAKE_COMPILE_WARNING_AS_ERROR`, включается переменной `CI`). Релизная сборка по тегу ещё не настроена: установщик, portable ZIP, AppImage и контрольные суммы SHA-256 — впереди.

## Версионирование

SemVer, ровно три компоненты `MAJOR.MINOR.PATCH`. Номер задаётся в одном месте — `project(... VERSION ...)` в `CMakeLists.txt`, в коде и скриптах упаковки не хардкодится. Перед тегом сверяться со скилом `semver`.

## Порядок реализации

Задан в `Doc/TZ.md`: каркас и лицензии, затем ядро и список программ, мастер удаления, автозагрузка, монитор установки с SQLite, Linux-бэкенд, CLI с экспортом и карантином, и в конце переводы, тесты и релизная сборка. После каждого этапа — работающий билд.
