# Batch uninstall Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Удалять несколько программ в одном мастере с раздельным результатом по строкам.

**Architecture:** Ядро принимает снимок выбора, ведёт очередь и объединяет кандидатов. Мастер запускает один исполнитель за раз и показывает общий результат. Только Windows-адаптеры обращаются к WinRT и реестру.

**Tech Stack:** C++17, Qt 6.5+, Widgets, Concurrent, Qt Test, MSVC 2022, Ninja.

**Spec:** [Согласованный проект](../specs/2026-12-15-batch-uninstall-design.md)

## Global Constraints

- Windows 10/11; сохранить сборку Linux. Без нового UAC и автозагрузки.
- Тяжёлая работа в фоне. В тестах только подставные исполнители, временный каталог и `HKCU\Software\ElectroCleanTest`.
- Не запускать деинсталлятор в dry run. Не удалять данные Store вручную. Не обходить ProtectedLocations и LeftoverRemover.
- Тексты ru/en, Doxygen на русском, SPDX GPL-3.0-or-later. Не публиковать изменения.

Для каждого шага использовать окружение vcvars64.bat, `cmake --preset windows-msvc`, `cmake --build --preset windows-msvc --target <цель>` и `ctest --preset windows-msvc -R <имя> --output-on-failure`. Локальные коммиты только по запросу.

### 1. Безопасный тестовый прогон

- [x] В `tests/tst_integration_removalwizard.cpp` задать безвредную команду тестового бинарника с `-functions`, установить DryRun до старта. Проверить `QCOMPARE(started.count(), 0); QVERIFY(!dialog->programListChanged());` и запрет завершения PID.
- [x] Запустить `tst_integration_removalwizard` / `integration_removalwizard`, увидеть ошибку запуска в dry run.
- [x] В `src/ui/removalwizarddialog.cpp` проверять `removalOptions().mode != RemovalMode::DryRun` перед запуском и завершением процессов. Повторить тест до PASS.

### 2. Очередь и общий выбор

- [x] Зарегистрировать `tests/tst_batchremoval.cpp` в `tests/CMakeLists.txt`. Проверить отказ повторного завершения: `QVERIFY(queue.finish(0, false, error)); QVERIFY(!queue.finish(0, true, {}));`. Проверить совпадающие имена, пропуск, отмену, конфликт вложенных путей, разные значения ключа. Сборка `tst_batchremoval` сначала не найдёт заголовок.
- [x] Создать `src/core/batchremoval.h` и `.cpp`, добавить в `src/core/CMakeLists.txt`. `BatchRemoval(QList<InstalledProgram>, BatchMode)` хранит порядок и статус строк. `qsizetype next()` выдаёт один индекс, `bool finish(qsizetype, bool, const QString &)` завершает только активный. `void cancel()` исключает новые старты. Допустить к поиску только успешные классические строки, принудительный режим и предварительный просмотр.
- [x] Объединять объекты по нормализованному пути и имени значения, накапливать владельцев; блокировать пересечения с исключёнными установками; не применять родителя при снятом потомке. Запустить `batchremoval` до PASS.

### 3. Windows

- [x] В `tests/tst_appxcatalog.cpp` проверить `QCOMPARE(program.packageFullName, info.fullName);` и отказ при несовпадении версии. В `tests/tst_windowsbackend.cpp` проверить отказ для родителя Uninstall и изменившейся записи. Собрать `tst_appxcatalog` и `tst_windowsbackend` до ошибки отсутствующего API.
- [x] В `src/core/platforminterfaces.h`, `src/platform/windows/appxcatalog.h` и `.cpp` передать полное имя. `QString removeAppxPackage(const InstalledProgram &program)` проверяет пакет текущего пользователя, возвращает пустую строку только после успешного RemovePackageAsync. Вызывать в рабочем потоке.
- [x] В `src/platform/windows/registrysoftwarecatalog.h` и `.cpp` реализовать `static bool matchesProgram(const InstalledProgram &program)` через `isProgramKey` и повторное чтение с сопоставлением полей. Проверить `appxcatalog|windowsbackend` до PASS.

### 4. Интеграция мастера и меню

- [x] В `tests/tst_integration_batchremoval.cpp` и `tests/tst_integration_catalog.cpp` проверить порядок, общий PID, ошибки, закрытие, отчёт, экспорт и отсутствие записи в dry run. Для пересечения кандидатов из двух программ проверить `QCOMPARE(dialog.m_leftovers.size(), 1);`. Зарегистрировать `tst_integration_batchremoval`, увидеть ошибку отсутствующего конструктора.
- [x] В `src/ui/programactions.h` и `.cpp` передавать `RemovalWizardDialog dialog(programs, mode, m_table);` с копией выбора. Добавить команды, горячие клавиши и предупреждение для записей.
- [x] В `src/ui/removalwizarddialog.h` и `.cpp` подключить очередь, один активный исполнитель, проверку отмены, общий прогресс, фоновый поиск и безопасный выход. Сохранить отчёт по строкам на всех путях завершения и экспорт владельцев. Проверить `integration_batchremoval|integration_catalog|integration_removalwizard` до PASS.

### 5. Выпуск локальной сборки для проверки

- [x] Обновить `README.md`, `CHANGELOG.md`, `CLAUDE.md` по фактическим ограничениям. Проверить `git diff --check`.
- [x] Синхронизировать 39 новых сообщений в каталогах `translations/` без потери существующих переводов.
- [x] Выполнить `cmake --build --preset windows-msvc` и `ctest --preset windows-msvc --output-on-failure`. Ожидается 0 ошибок. Перечислить непроверенные реальные системные операции отдельно.
