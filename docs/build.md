# Сборка

Подробная инструкция по сборке для Windows и Linux находится в [README.md](../README.md). Здесь — заметки, которые туда не вошли.

## Почему MSVC, а не MinGW

Пресет `windows-msvc` собирает компилятором Microsoft, потому что установленный комплект Qt 6.12 собран именно им (`msvc2022_64`). Смешивать его с MinGW нельзя: модули Qt должны быть собраны тем же компилятором, что и программа.

Скрипт `vcvars64.bat` ищет компилятор через `vswhere.exe`. Если при конфигурации появляется предупреждение, что `vswhere.exe` не найден, а компилятор при этом определяется, на сборку это не влияет. Установить `vswhere` можно компонентом Visual Studio Installer.

## Куда попадают программы

`qt_standard_project_setup()` направляет готовые программы в корень каталога сборки, а не в каталог цели. Поэтому `electroclean.exe`, `electroclean-cli.exe` и тесты оказываются прямо в `build/windows-msvc`.

## Версия

Номер версии задаётся один раз, в `project(... VERSION ...)` корневого `CMakeLists.txt`. В код он попадает через генерируемый заголовок `electroclean_projectinfo.h`, поэтому в исходниках и скриптах упаковки версия не прописывается буквально.

## Переводы

Файлы `.ts` лежат в `translations/` и ведутся вручную. Обновить их из исходников:

```bat
cmake --build --preset windows-msvc --target update_translations
```

При обычной сборке цель `release_translations` компилирует их в `.qm` и встраивает в программу под префиксом ресурса `/i18n`.

## Пресеты

Помимо `windows-msvc` и `linux-gcc` есть пресеты, которыми пользуется CI:

- `linux-clang` — сборка Clang с `compile_commands.json` для clang-tidy.
- `linux-asan` — отладочная сборка GCC с AddressSanitizer и UndefinedBehaviorSanitizer.
- `linux-coverage` — сборка с инструментацией gcov для отчёта о покрытии.

Все три наследуют общий скрытый пресет `linux-base`. На Windows они не предлагаются: санитайзеры и gcov здесь не используются.
