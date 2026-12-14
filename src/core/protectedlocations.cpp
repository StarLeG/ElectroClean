// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file protectedlocations.cpp
 * @brief Чёрный список путей и веток реестра, которые нельзя удалять.
 */

#include "protectedlocations.h"

#include <QDir>
#include <QList>
#include <QStandardPaths>
#include <QStringList>

namespace electroclean {

namespace {

/** @brief Разделитель компонентов пути после нормализации. */
const QLatin1Char pathSeparator('/');

/** @brief Разделитель компонентов ключа реестра. */
const QLatin1Char registrySeparator('\\');

/**
 * @brief Проверяет, что компонент пути — буква диска вида «C:».
 * @param[in] component Компонент пути.
 * @return true для строки из буквы и двоеточия.
 */
bool isDriveComponent(const QString &component)
{
    return component.size() == 2 && component.at(0).isLetter() &&
           component.at(1) == QLatin1Char(':');
}

/**
 * @brief Приводит путь к единому виду: прямые разделители без лишних повторов.
 * @param[in] path Исходный путь в любом написании.
 * @return Нормализованный путь; пустая строка для пустого входа.
 */
QString normalizedPath(const QString &path)
{
    QString text = path.trimmed();
    if (text.isEmpty())
        return {};

    text.replace(QLatin1Char('\\'), pathSeparator);
    const bool isUnc = text.startsWith(QLatin1String("//"));
    const bool isAbsolute = text.startsWith(pathSeparator);
    const QStringList components = text.split(pathSeparator, Qt::SkipEmptyParts);
    const QString joined = components.join(pathSeparator);

    if (joined.isEmpty())
        return isAbsolute ? QStringLiteral("/") : QString();
    if (isUnc)
        return QStringLiteral("//") + joined;
    if (isAbsolute)
        return QString(pathSeparator) + joined;
    return joined;
}

/**
 * @brief Разбирает нормализованный путь на компоненты.
 * @param[in] path Нормализованный путь.
 * @return Компоненты без пустых элементов.
 */
QStringList pathComponents(const QString &path)
{
    return path.split(pathSeparator, Qt::SkipEmptyParts);
}

/**
 * @brief Проверяет, задан ли путь абсолютно.
 * @param[in] path Нормализованный путь.
 * @return true для пути с ведущим разделителем или буквой диска.
 */
bool isAbsolutePath(const QString &path)
{
    if (path.startsWith(pathSeparator))
        return true;
    const QStringList components = pathComponents(path);
    return !components.isEmpty() && isDriveComponent(components.first());
}

/**
 * @brief Проверяет, что путь записан в стиле Windows.
 *
 * В Windows регистр в путях не важен, поэтому такие строки сравниваются без
 * учёта регистра. Для путей Linux сохраняется чувствительность к регистру.
 * @param[in] path Нормализованный путь.
 * @return true для пути с буквой диска или UNC-пути.
 */
bool isWindowsPath(const QString &path)
{
    if (path.startsWith(QLatin1String("//")))
        return true;
    const QStringList components = pathComponents(path);
    return !components.isEmpty() && isDriveComponent(components.first());
}

/**
 * @brief Проверяет, начинается ли один список компонентов с другого.
 * @param[in] candidate Проверяемый список.
 * @param[in] prefix Ожидаемое начало.
 * @param[in] caseInsensitive Сравнивать без учёта регистра.
 * @return true, если prefix — начало candidate.
 */
bool componentsArePrefix(const QStringList &candidate, const QStringList &prefix,
                         bool caseInsensitive)
{
    if (prefix.isEmpty() || candidate.size() < prefix.size())
        return false;

    const Qt::CaseSensitivity sensitivity =
        caseInsensitive ? Qt::CaseInsensitive : Qt::CaseSensitive;
    for (qsizetype index = 0; index < prefix.size(); ++index) {
        if (candidate.at(index).compare(prefix.at(index), sensitivity) != 0)
            return false;
    }
    return true;
}

/**
 * @brief Проверяет совпадение путей или нахождение одного внутри другого.
 * @param[in] candidate Проверяемый путь.
 * @param[in] base Ожидаемый корень.
 * @return true, если candidate равен base или лежит ниже него.
 */
bool isSameOrBelow(const QString &candidate, const QString &base)
{
    const bool caseInsensitive = isWindowsPath(candidate) || isWindowsPath(base);
    return componentsArePrefix(pathComponents(candidate), pathComponents(base), caseInsensitive);
}

/**
 * @brief Сравнивает два нормализованных пути на равенство.
 * @param[in] left Первый путь.
 * @param[in] right Второй путь.
 * @return true, если компоненты совпадают.
 */
bool isSamePath(const QString &left, const QString &right)
{
    const bool caseInsensitive = isWindowsPath(left) || isWindowsPath(right);
    return componentsArePrefix(pathComponents(left), pathComponents(right), caseInsensitive) &&
           componentsArePrefix(pathComponents(right), pathComponents(left), caseInsensitive);
}

/**
 * @brief Возвращает каноническое имя ветки реестра.
 * @param[in] hive Первый компонент ключа.
 * @return Короткое имя HKLM, HKCU, HKCR, HKU или HKCC; пустая строка для чужих имён.
 */
QString canonicalHive(const QString &hive)
{
    const QString upper = hive.trimmed().toUpper();
    if (upper == QLatin1String("HKLM") || upper == QLatin1String("HKEY_LOCAL_MACHINE"))
        return QStringLiteral("HKLM");
    if (upper == QLatin1String("HKCU") || upper == QLatin1String("HKEY_CURRENT_USER"))
        return QStringLiteral("HKCU");
    if (upper == QLatin1String("HKCR") || upper == QLatin1String("HKEY_CLASSES_ROOT"))
        return QStringLiteral("HKCR");
    if (upper == QLatin1String("HKU") || upper == QLatin1String("HKEY_USERS"))
        return QStringLiteral("HKU");
    if (upper == QLatin1String("HKCC") || upper == QLatin1String("HKEY_CURRENT_CONFIG"))
        return QStringLiteral("HKCC");
    return {};
}

/**
 * @brief Приводит ключ реестра к виду «HIVE\Компонент\...».
 * @param[in] keyPath Исходный ключ в любом написании.
 * @return Нормализованный ключ; пустая строка, если ветка не распознана.
 */
QString normalizedRegistryKey(const QString &keyPath)
{
    QString text = keyPath.trimmed();
    if (text.isEmpty())
        return {};

    text.replace(pathSeparator, registrySeparator);
    QStringList components = text.split(registrySeparator, Qt::SkipEmptyParts);
    if (components.isEmpty())
        return {};

    const QString hive = canonicalHive(components.first());
    if (hive.isEmpty())
        return {};

    components[0] = hive;
    for (qsizetype index = 1; index < components.size(); ++index)
        components[index] = components.at(index).trimmed();
    return components.join(registrySeparator);
}

/**
 * @brief Разбирает строковый ключ реестра на компоненты без учёта регистра.
 * @param[in] text Ключ относительно ветки.
 * @return Компоненты ключа.
 */
QStringList relativeRegistryComponents(const char *text)
{
    return QString::fromLatin1(text).split(registrySeparator, Qt::SkipEmptyParts);
}

/** @brief Ветка реестра, которую нельзя удалять целиком. */
struct ProtectedRegistryRoot
{
    QStringList components; /**< Путь относительно ветки. */
};

/** @brief Исключение, разрешающее удалить глубокую запись внутри контейнера. */
struct RegistryException
{
    QStringList components; /**< Контейнер относительно ветки. */
    int minimumDepth;       /**< Сколько компонентов должно быть ниже контейнера. */
};

/**
 * @brief Возвращает системные ветки реестра, которые нельзя удалять целиком.
 * @return Список путей относительно ветки.
 */
const QList<QStringList> &protectedRegistryRoots()
{
    static const QList<QStringList> roots = {
        relativeRegistryComponents("SYSTEM"),
        relativeRegistryComponents("SECURITY"),
        relativeRegistryComponents("SAM"),
        relativeRegistryComponents("HARDWARE"),
        relativeRegistryComponents("BCD00000000"),
        relativeRegistryComponents("SOFTWARE\\Microsoft"),
        relativeRegistryComponents("SOFTWARE\\Policies"),
        relativeRegistryComponents("SOFTWARE\\RegisteredApplications"),
        relativeRegistryComponents("SOFTWARE\\Clients"),
        relativeRegistryComponents("SOFTWARE\\Classes"),
        relativeRegistryComponents("SOFTWARE\\Classes\\CLSID"),
        relativeRegistryComponents("SOFTWARE\\Classes\\Interface"),
        relativeRegistryComponents("SOFTWARE\\Classes\\TypeLib"),
        relativeRegistryComponents("SOFTWARE\\Classes\\Applications"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Microsoft"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\CLSID"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\Interface"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\TypeLib"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\Applications"),
        relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Policies"),
        relativeRegistryComponents("SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\"
                                   "Parameters\\FirewallPolicy\\FirewallRules"),
        relativeRegistryComponents("Environment"),
        relativeRegistryComponents("Control Panel"),
    };
    return roots;
}

/**
 * @brief Возвращает записи, которые деинсталлятор вправе удалять по одной.
 * @return Исключения с минимальной глубиной.
 */
const QList<RegistryException> &registryExceptions()
{
    static const QList<RegistryException> exceptions = {
        {relativeRegistryComponents("SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall"), 1},
        {relativeRegistryComponents("SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run"), 1},
        {relativeRegistryComponents("SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce"), 1},
        {relativeRegistryComponents("SOFTWARE\\Classes"), 1},
        {relativeRegistryComponents("SOFTWARE\\Classes\\CLSID"), 1},
        {relativeRegistryComponents("SOFTWARE\\Classes\\Interface"), 1},
        {relativeRegistryComponents("SOFTWARE\\Classes\\TypeLib"), 1},
        {relativeRegistryComponents("SOFTWARE\\Classes\\Applications"), 1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node"), 1},
        {relativeRegistryComponents(
             "SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"),
         1},
        {relativeRegistryComponents(
             "SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\Run"),
         1},
        {relativeRegistryComponents(
             "SOFTWARE\\Wow6432Node\\Microsoft\\Windows\\CurrentVersion\\RunOnce"),
         1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes"), 1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\CLSID"), 1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\Interface"), 1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\TypeLib"), 1},
        {relativeRegistryComponents("SOFTWARE\\Wow6432Node\\Classes\\Applications"), 1},
        {relativeRegistryComponents("CLSID"), 1},
        {relativeRegistryComponents("Interface"), 1},
        {relativeRegistryComponents("TypeLib"), 1},
        // Отдельную службу или правило брандмауэра деинсталлятор убирает по
        // одной записи; сам контейнер Services остаётся защищённым.
        {relativeRegistryComponents("SYSTEM\\CurrentControlSet\\Services"), 1},
        {relativeRegistryComponents("SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\"
                                    "Parameters\\FirewallPolicy\\FirewallRules"),
         1},
    };
    return exceptions;
}

/**
 * @brief Возвращает каталоги домашней папки и профиля, которые нельзя удалять.
 * @return Нормализованные пути.
 */
const QStringList &protectedHomePaths()
{
    static const QStringList paths = [] {
        QStringList result;
        const QString home = normalizedPath(QDir::homePath());
        if (!home.isEmpty()) {
            result.append(home);
            static const char *const suffixes[] = {
                "/.config",           "/.cache",  "/.local",    "/.local/share",
                "/.config/autostart", "/Desktop", "/Documents", "/Downloads",
                "/Pictures",          "/Music",   "/Videos",
            };
            for (const char *suffix : suffixes)
                result.append(home + QString::fromLatin1(suffix));
        }

        const auto addStandardLocation = [&result](QStandardPaths::StandardLocation location) {
            const QStringList locations = QStandardPaths::standardLocations(location);
            if (!locations.isEmpty()) {
                const QString normalized = normalizedPath(locations.first());
                if (!normalized.isEmpty())
                    result.append(normalized);
            }
        };
        addStandardLocation(QStandardPaths::DesktopLocation);
        addStandardLocation(QStandardPaths::DocumentsLocation);
        addStandardLocation(QStandardPaths::DownloadLocation);
        addStandardLocation(QStandardPaths::PicturesLocation);
        addStandardLocation(QStandardPaths::MusicLocation);
        addStandardLocation(QStandardPaths::MoviesLocation);
        return result;
    }();
    return paths;
}

/**
 * @brief Проверяет каталоги Windows, в которых живут система и данные Microsoft.
 * @param[in] path Нормализованный путь.
 * @return true, если путь защищён.
 */
bool isProtectedWindowsPath(const QString &path)
{
    const QStringList components = pathComponents(path);
    if (components.isEmpty() || !isDriveComponent(components.first()))
        return false;
    if (components.size() == 1)
        return true;

    const auto lowered = [&components](qsizetype index) { return components.at(index).toLower(); };
    const QString first = lowered(1);
    if (first == QLatin1String("windows") || first == QLatin1String("$recycle.bin") ||
        first == QLatin1String("system volume information") || first == QLatin1String("recovery") ||
        first == QLatin1String("boot")) {
        return true;
    }

    if (components.size() == 2) {
        static const QStringList exactNames = {
            QStringLiteral("users"),
            QStringLiteral("program files"),
            QStringLiteral("program files (x86)"),
            QStringLiteral("programdata"),
        };
        if (exactNames.contains(first))
            return true;

        static const QStringList rootFiles = {
            QStringLiteral("pagefile.sys"), QStringLiteral("hiberfil.sys"),
            QStringLiteral("swapfile.sys"), QStringLiteral("bootmgr"),
            QStringLiteral("bootnxt"),
        };
        if (rootFiles.contains(first))
            return true;
    }

    for (qsizetype index = 1; index + 1 < components.size(); ++index) {
        const QString left = lowered(index);
        const QString right = lowered(index + 1);
        if (right == QLatin1String("windowsapps") &&
            (left == QLatin1String("program files") ||
             left == QLatin1String("program files (x86)"))) {
            return true;
        }
        if (left == QLatin1String("programdata") && right == QLatin1String("microsoft"))
            return true;
        if (left != QLatin1String("appdata") || index + 2 >= components.size())
            continue;

        const QString middle = right;
        const QString last = lowered(index + 2);
        if ((middle == QLatin1String("local") || middle == QLatin1String("roaming") ||
             middle == QLatin1String("locallow")) &&
            last == QLatin1String("microsoft")) {
            return true;
        }
        if (middle == QLatin1String("local") && last == QLatin1String("packages"))
            return true;
    }
    return false;
}

/**
 * @brief Учитывает расположение Windows, которое система сообщает в окружении.
 * @param[in] path Нормализованный путь.
 * @return true, если путь совпадает с системным каталогом из окружения.
 */
bool isProtectedWindowsEnvironmentPath(const QString &path)
{
    static const QString systemRoot = normalizedPath(qEnvironmentVariable("SystemRoot"));
    if (!systemRoot.isEmpty() && isSameOrBelow(path, systemRoot))
        return true;

    static const QStringList exactPaths = [] {
        const char *const variables[] = {
            "ProgramFiles",
            "ProgramFiles(x86)",
            "ProgramW6432",
            "ProgramData",
        };
        QStringList result;
        for (const char *variable : variables) {
            const QString value = normalizedPath(qEnvironmentVariable(variable));
            if (!value.isEmpty())
                result.append(value);
        }
        return result;
    }();
    for (const QString &value : exactPaths) {
        if (isSamePath(path, value))
            return true;
    }
    return false;
}

/**
 * @brief Разрешает удалять отдельные файлы заданий планировщика.
 *
 * Каталог Tasks и всё, что выше него, защищены. Удаление конкретного файла
 * задания — законная часть деинсталляции, поэтому путь строго ниже Tasks
 * считается допустимым.
 * @param[in] path Нормализованный путь.
 * @return true, если путь лежит внутри System32\\Tasks.
 */
bool isAllowedWindowsPath(const QString &path)
{
    const QStringList components = pathComponents(path);
    if (components.size() <= 4 || !isDriveComponent(components.first()))
        return false;

    return components.at(1).compare(QLatin1String("windows"), Qt::CaseInsensitive) == 0 &&
           components.at(2).compare(QLatin1String("system32"), Qt::CaseInsensitive) == 0 &&
           components.at(3).compare(QLatin1String("tasks"), Qt::CaseInsensitive) == 0;
}

/**
 * @brief Проверяет системные каталоги Linux, которые нельзя удалять.
 * @param[in] path Нормализованный путь.
 * @return true, если путь защищён.
 */
bool isProtectedLinuxPath(const QString &path)
{
    if (!path.startsWith(pathSeparator))
        return false;
    if (path == QStringLiteral("/"))
        return true;

    static const QStringList protectedSubtrees = {
        QStringLiteral("/usr"),      QStringLiteral("/etc"),     QStringLiteral("/bin"),
        QStringLiteral("/sbin"),     QStringLiteral("/lib"),     QStringLiteral("/lib32"),
        QStringLiteral("/lib64"),    QStringLiteral("/libx32"),  QStringLiteral("/boot"),
        QStringLiteral("/sys"),      QStringLiteral("/proc"),    QStringLiteral("/dev"),
        QStringLiteral("/run"),      QStringLiteral("/var/lib"), QStringLiteral("/snap"),
        QStringLiteral("/var/snap"),
    };
    for (const QString &subtree : protectedSubtrees) {
        if (isSameOrBelow(path, subtree))
            return true;
    }

    static const QStringList protectedExactly = {
        QStringLiteral("/tmp"),     QStringLiteral("/opt"),       QStringLiteral("/var"),
        QStringLiteral("/var/log"), QStringLiteral("/var/cache"), QStringLiteral("/var/tmp"),
        QStringLiteral("/home"),    QStringLiteral("/root"),      QStringLiteral("/srv"),
        QStringLiteral("/mnt"),     QStringLiteral("/media"),     QStringLiteral("/lost+found"),
    };
    return protectedExactly.contains(path);
}

} // namespace

bool ProtectedLocations::isProtected(const QString &location)
{
    const QString trimmed = location.trimmed();
    if (trimmed.isEmpty())
        return true;
    if (isRegistryKey(trimmed))
        return isProtectedRegistryKey(trimmed);
    return isProtectedPath(trimmed);
}

bool ProtectedLocations::isProtectedPath(const QString &path)
{
    const QString normalized = normalizedPath(path);
    if (normalized.isEmpty() || !isAbsolutePath(normalized))
        return true;
    // Сетевые расположения не наши: чистить чужие общие каталоги нельзя.
    if (normalized.startsWith(QLatin1String("//")))
        return true;
    if (isAllowedWindowsPath(normalized))
        return false;

    if (isProtectedWindowsPath(normalized) || isProtectedWindowsEnvironmentPath(normalized))
        return true;
    if (isProtectedLinuxPath(normalized))
        return true;

    for (const QString &protectedPath : protectedHomePaths()) {
        if (isSamePath(normalized, protectedPath))
            return true;
    }
    return false;
}

bool ProtectedLocations::isProtectedRegistryKey(const QString &keyPath)
{
    const QString normalized = normalizedRegistryKey(keyPath);
    if (normalized.isEmpty())
        return true;

    QStringList components = normalized.split(registrySeparator, Qt::SkipEmptyParts);
    if (components.isEmpty())
        return true;

    const QString hive = components.takeFirst();
    if (components.size() < 2)
        return true;

    // Ветки HKCR, HKU и HKCC удалять нельзя, но отдельные ключи внутри HKCR
    // (CLSID, Interface, TypeLib) деинсталлятор вправе убирать.
    int protectedDepth = -1;
    if (hive == QLatin1String("HKCR") || hive == QLatin1String("HKU") ||
        hive == QLatin1String("HKCC")) {
        protectedDepth = 0;
    }
    for (const QStringList &root : protectedRegistryRoots()) {
        if (componentsArePrefix(components, root, true))
            protectedDepth = qMax(protectedDepth, static_cast<int>(root.size()));
    }
    if (protectedDepth < 0)
        return false;

    int exceptionDepth = -1;
    for (const RegistryException &exception : registryExceptions()) {
        if (!componentsArePrefix(components, exception.components, true))
            continue;
        const int depth = static_cast<int>(components.size() - exception.components.size());
        if (depth >= exception.minimumDepth)
            exceptionDepth = qMax(exceptionDepth, static_cast<int>(exception.components.size()));
    }

    return exceptionDepth < protectedDepth;
}

bool ProtectedLocations::isRegistryKey(const QString &location)
{
    const QString trimmed = location.trimmed();
    if (trimmed.isEmpty())
        return false;

    qsizetype separator = trimmed.indexOf(registrySeparator);
    const qsizetype forwardSeparator = trimmed.indexOf(pathSeparator);
    if (separator < 0 || (forwardSeparator >= 0 && forwardSeparator < separator))
        separator = forwardSeparator;
    const QString first = separator < 0 ? trimmed : trimmed.left(separator);
    return !canonicalHive(first).isEmpty();
}

} // namespace electroclean
