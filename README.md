# ElectroClean

Деинсталлятор с глубокой очисткой остатков, монитором установки и менеджером автозапуска. Свободная программа для Windows 10/11 и Linux (Ubuntu/Debian, Fedora, Arch).

An uninstaller with deep leftover cleanup, an installation monitor and a startup manager. Free software for Windows 10/11 and Linux (Ubuntu/Debian, Fedora, Arch).

Проект на ранней стадии: сейчас собирается каркас с окном «О программе». Список программ, мастер удаления, монитор установки и автозагрузка ещё впереди, их порядок — в разделе «Планы».

The project is at an early stage: the scaffold and the About window build today. The program list, uninstall wizard, installation monitor and startup manager are still ahead; see Plans for the order.

## Возможности

| Возможность | Состояние |
|---|---|
| Список установленных программ с мгновенным фильтром и группами | Windows: готово |
| Мастер удаления с поиском остатков и подробным логом | В планах |
| Принудительное и пакетное удаление | В планах |
| Монитор установки (без драйвера ядра) | В планах |
| Менеджер автозапуска | В планах |
| Консольный режим `electroclean-cli` | Каркас (`--help`, `--version`) |
| Портативный режим (файл `portable.flag` рядом с программой) | Готово |
| Окно «О программе» со вкладкой поддержки | Готово |
| Тёмная и светлая тема по системной | В планах |
| Проверка обновлений через GitHub Releases | В планах |

Телеметрии и аналитики нет и не будет: программа никуда не отправляет данные о том, что установлено на компьютере.

## Сборка

Нужны CMake 3.21 или новее, Ninja и Qt 6.5 или новее (проверялось на Qt 6.12).

### Windows

Сборка идёт компилятором MSVC. Сначала инициализируйте его окружение, затем:

```bat
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cmake --preset windows-msvc
cmake --build --preset windows-msvc
ctest --preset windows-msvc
```

Пресет `windows-msvc` ищет Qt в `D:/Qt/6.12.0/msvc2022_64`. Если Qt стоит в другом месте, передайте свой путь:

```bat
cmake --preset windows-msvc -DCMAKE_PREFIX_PATH=C:/Qt/6.12.0/msvc2022_64
```

Готовые программы лежат в `build/windows-msvc`: `electroclean.exe` и `electroclean-cli.exe`. Чтобы программа запускалась на машине без установленного Qt, разверните библиотеки рядом с ней:

```bat
D:\Qt\6.12.0\msvc2022_64\bin\windeployqt --no-translations build\windows-msvc\electroclean.exe
```

### Linux

```bash
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-tools-dev linguist-tools
cmake --preset linux-gcc
cmake --build --preset linux-gcc
ctest --preset linux-gcc
```

Имена пакетов даны для Debian и Ubuntu. На Fedora и Arch поставьте те же компоненты из своих репозиториев: компилятор C++, CMake, Ninja и Qt 6 (модули Core, Gui, Widgets, Network, Concurrent, Sql и LinguistTools).

### Параметры сборки

- `ELECTROCLEAN_BUILD_TESTS` — собирать модульные тесты (по умолчанию включено).
- `ELECTROCLEAN_BUILD_CLI` — собирать консольный режим (по умолчанию включено).

Один тест запускается по имени: `ctest --preset windows-msvc -R projectinfo`.

## Лицензия

Программа распространяется под GNU GPL версии 3 или новее (`GPL-3.0-or-later`), см. файл [LICENSE](LICENSE). Бесплатно, в том числе для коммерческого использования; все функции открыты.

Qt используется под лицензией LGPLv3 и линкуется динамически. Тексты лицензий Qt (LGPLv3 и GPLv3) входят в поставку, в каталог `licenses/`. Исходный код Qt: <https://download.qt.io> и <https://code.qt.io>.

Товарные знаки CrystalIDEA и Uninstall Tool принадлежат их владельцам. Этот проект их не использует и с ними не связан.

## Поддержать разработку

Программа бесплатна и останется такой. Если она сэкономила вам время — можно поддержать разработку. Платить не обязательно.

- ЮMoney: кошелёк `4100119514684342`, <https://yoomoney.ru/to/4100119514684342>
- WebMoney: <https://pay.web.money/d/1kji> и бот <https://t.me/WebMoneyWalletBot/donate?startapp=1kji>
- Беларусь, пополнение счёта по IBAN: `BY18 BPSB 3014 F000 0000 1164 7609` (ЕРИП → Банковские, финансовые услуги → Банки, НКФО → Сбер Банк → Пополнение счета с картой)
- Клиентам Сбер Банка, в том числе из РФ: перевод по номеру телефона `+375 29 714-28-82`. Перед оплатой проверьте имя получателя.

Реквизиты всегда сверяйте с официальной страницей проекта. Также помогает: сообщения об ошибках, протоколы и логи, переводы интерфейса, рассказ коллегам.

## Автор

Олег Старинский (ИП), GitHub [StarLeG](https://github.com/StarLeG).

- <https://electroman.by>
- <https://modbustoolkit.electroman.by>
- <https://bp-diary.electroman.by/>
- Telegram: [@ElectroManBY](https://t.me/ElectroManBY)
- Почта: info@electroman.by

Сообщить о проблеме: [GitHub Issues](https://github.com/StarLeG/ElectroClean/issues) или почта. Описание автора и год начала проекта будут добавлены позже.

## Планы

1. Каркас репозитория, сборка, лицензии, окно «О программе» — сделано.
2. Ядро: модель программ, список для Windows, мгновенный фильтр, группы.
3. Мастер удаления, принудительное и пакетное удаление, лог, отложенное удаление.
4. Автозагрузка.
5. Монитор установки и хранилище SQLite.
6. Реализация для Linux.
7. Консольный режим, экспорт, карантин, точка восстановления, проверка обновлений.
8. Переводы ru/en, тесты, документация, релизная сборка.

## Вопросы и ответы

**Программа отправляет куда-нибудь список установленных программ?**
Нет. Телеметрии нет. Единственное обращение к сети, которое появится, — проверка обновлений через GitHub Releases, и та отключается в настройках.

**Почему удаление просит права администратора?**
Обычная работа идёт без повышения прав. Права запрашиваются отдельно, только для операции, которой они действительно нужны (например, удаление из `Program Files`), и с объяснением зачем.
