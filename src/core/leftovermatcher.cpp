// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file leftovermatcher.cpp
 * @brief Оценка уверенности сопоставления остатка с установленной программой.
 */

#include "leftovermatcher.h"

#include "protectedlocations.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace electroclean {

namespace {

/** @brief Переводит объяснение для показа пользователю. */
QString reasonText(const char *text)
{
    return QCoreApplication::translate("LeftoverMatcher", text);
}

/**
 * @brief Приводит путь или ключ к списку компонентов.
 * @param[in] location Путь либо ключ в любом написании.
 * @return Компоненты без пустых элементов.
 */
QStringList locationComponents(const QString &location)
{
    QString text = location.trimmed();
    text.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return text.split(QLatin1Char('/'), Qt::SkipEmptyParts);
}

/**
 * @brief Возвращает короткое имя ветки реестра.
 * @param[in] hive Первый компонент ключа.
 * @return HKLM, HKCU, HKCR, HKU или HKCC; пустая строка для чужого имени.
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
    return upper;
}

/**
 * @brief Приводит ключ реестра к компонентам с канонической веткой.
 * @param[in] location Ключ реестра.
 * @return Компоненты, где первым идёт HKLM, HKCU, HKCR, HKU или HKCC.
 */
QStringList registryComponents(const QString &location)
{
    QString text = location.trimmed();
    text.replace(QLatin1Char('/'), QLatin1Char('\\'));
    QStringList components = text.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
    if (!components.isEmpty())
        components[0] = canonicalHive(components.first());
    return components;
}

/**
 * @brief Проверяет, что путь записан в стиле Windows.
 * @param[in] location Путь.
 * @return true для пути с буквой диска.
 */
bool isWindowsPath(const QString &location)
{
    const QString trimmed = location.trimmed();
    return trimmed.size() >= 2 && trimmed.at(0).isLetter() && trimmed.at(1) == QLatin1Char(':');
}

/**
 * @brief Проверяет, равен ли один список компонентов началу другого.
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
 * @brief Проверяет, что расположение равно корню или лежит ниже него.
 * @param[in] candidate Проверяемое расположение.
 * @param[in] base Ожидаемый корень.
 * @param[in] caseInsensitive Сравнивать без учёта регистра.
 * @return true, если candidate совпадает с base или вложен в него.
 */
bool isSameOrBelow(const QStringList &candidate, const QStringList &base, bool caseInsensitive)
{
    return componentsArePrefix(candidate, base, caseInsensitive);
}

/**
 * @brief Проверяет, лежит ли путь в каталоге установки.
 * @param[in] location Найденный путь.
 * @param[in] installLocation Каталог установки из записи программы.
 * @return true, если путь совпадает с каталогом или вложен в него.
 */
bool isInsideInstallLocation(const QString &location, const QString &installLocation)
{
    if (installLocation.trimmed().isEmpty())
        return false;

    const bool caseInsensitive = isWindowsPath(location) || isWindowsPath(installLocation);
    return isSameOrBelow(locationComponents(location), locationComponents(installLocation),
                         caseInsensitive);
}

/**
 * @brief Проверяет, совпадает ли ключ с записью Uninstall или вложен в неё.
 * @param[in] location Найденный ключ реестра.
 * @param[in] registryPath Ключ Uninstall из записи программы.
 * @return true, если ключ принадлежит этой записи.
 */
bool isInsideRegistryRecord(const QString &location, const QString &registryPath)
{
    if (registryPath.trimmed().isEmpty())
        return false;
    return isSameOrBelow(registryComponents(location), registryComponents(registryPath), true);
}

/**
 * @brief Извлекает коды продуктов (GUID) из произвольного текста.
 * @param[in] text Текст с путём, ключом или командной строкой.
 * @return Уникальные коды в нижнем регистре без скобок.
 */
QSet<QString> productCodes(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\{?([0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12})\\}?"));

    QSet<QString> codes;
    QRegularExpressionMatchIterator iterator = pattern.globalMatch(text);
    while (iterator.hasNext())
        codes.insert(iterator.next().captured(1).toLower());
    return codes;
}

/**
 * @brief Проверяет общий код продукта у программы и найденного расположения.
 * @param[in] program Проверяемая программа.
 * @param[in] location Найденный путь или ключ.
 * @return true, если коды пересекаются.
 */
bool sharesProductCode(const InstalledProgram &program, const QString &location)
{
    const QSet<QString> candidateCodes = productCodes(location);
    if (candidateCodes.isEmpty())
        return false;

    const QSet<QString> programCodes = productCodes(program.identifier)
                                           .unite(productCodes(program.registryPath))
                                           .unite(productCodes(program.uninstallString));
    for (const QString &code : candidateCodes) {
        if (programCodes.contains(code))
            return true;
    }
    return false;
}

/**
 * @brief Приводит текст к нижнему регистру и оставляет только слова.
 *
 * Знаки товарных марок и прочая пунктуация становятся разделителями, поэтому
 * «Vendor App™» и «Vendor App» дают одинаковый результат.
 * @param[in] text Исходный текст.
 * @return Слова, разделённые одиночными пробелами.
 */
QString folded(const QString &text)
{
    const QString lowered = text.toLower();
    QString result;
    bool needsSeparator = false;
    for (const QChar character : lowered) {
        if (character.isLetterOrNumber()) {
            if (needsSeparator && !result.isEmpty())
                result.append(QLatin1Char(' '));
            result.append(character);
            needsSeparator = false;
        } else {
            needsSeparator = true;
        }
    }
    return result;
}

/**
 * @brief Убирает из названия уточнения в скобках, например «(x64)».
 * @param[in] name Название программы.
 * @return Название без групп в скобках.
 */
QString withoutParenthesizedGroups(const QString &name)
{
    static const QRegularExpression groups(QStringLiteral("\\([^)]*\\)"));
    QString result = name;
    result.remove(groups);
    return result;
}

/**
 * @brief Возвращает варианты нормализованного названия программы.
 * @param[in] name Название программы.
 * @return Полное название и название без уточнений в скобках.
 */
QStringList nameVariants(const QString &name)
{
    QStringList variants;
    const QString full = folded(name);
    if (!full.isEmpty())
        variants.append(full);

    const QString withoutGroups = folded(withoutParenthesizedGroups(name));
    if (!withoutGroups.isEmpty() && !variants.contains(withoutGroups))
        variants.append(withoutGroups);
    return variants;
}

/**
 * @brief Нормализует имя файла, отбрасывая известные расширения.
 * @param[in] component Компонент пути.
 * @return Нормализованное имя без расширения ярлыка или программы.
 */
QString foldedComponent(const QString &component)
{
    QString value = component;
    const QString lowered = value.toLower();
    static const QStringList suffixes = {
        QStringLiteral(".lnk"), QStringLiteral(".url"),     QStringLiteral(".exe"),
        QStringLiteral(".ico"), QStringLiteral(".desktop"),
    };
    for (const QString &suffix : suffixes) {
        if (lowered.endsWith(suffix)) {
            value.chop(suffix.size());
            break;
        }
    }
    return folded(value);
}

/**
 * @brief Проверяет, совпадает ли компонент пути с названием программы.
 * @param[in] location Найденный путь или ключ.
 * @param[in] variants Варианты нормализованного названия.
 * @return true, если какой-то компонент совпал с вариантом названия.
 */
bool componentMatchesName(const QString &location, const QStringList &variants)
{
    for (const QString &component : locationComponents(location)) {
        if (variants.contains(foldedComponent(component)))
            return true;
    }
    return false;
}

/**
 * @brief Проверяет, совпадает ли компонент пути с издателем.
 * @param[in] location Найденный путь или ключ.
 * @param[in] publisher Издатель программы.
 * @return true, если компонент равен нормализованному имени издателя.
 */
bool componentMatchesPublisher(const QString &location, const QString &publisher)
{
    const QString foldedPublisher = folded(publisher);
    if (foldedPublisher.isEmpty())
        return false;

    for (const QString &component : locationComponents(location)) {
        if (foldedComponent(component) == foldedPublisher)
            return true;
    }
    return false;
}

/**
 * @brief Ищет частичное совпадение названия внутри компонента пути.
 * @param[in] location Найденный путь или ключ.
 * @param[in] variants Варианты нормализованного названия.
 * @return true, если все слова названия встречаются в одном компоненте.
 */
bool componentContainsNameWords(const QString &location, const QStringList &variants)
{
    for (const QString &variant : variants) {
        const QStringList words = variant.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words.size() < 2)
            continue;

        for (const QString &component : locationComponents(location)) {
            const QStringList componentWords =
                foldedComponent(component).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            bool containsAll = true;
            for (const QString &word : words) {
                if (!componentWords.contains(word)) {
                    containsAll = false;
                    break;
                }
            }
            if (containsAll)
                return true;
        }
    }
    return false;
}

} // namespace

Leftover LeftoverMatcher::evaluate(const InstalledProgram &program, const QString &location)
{
    Leftover leftover;
    leftover.path = location;

    const QString trimmed = location.trimmed();
    if (trimmed.isEmpty()) {
        leftover.reason = reasonText("Путь не задан.");
        return leftover;
    }
    if (ProtectedLocations::isProtected(trimmed)) {
        leftover.reason = reasonText("Защищённый системный путь или ключ реестра.");
        return leftover;
    }

    if (ProtectedLocations::isRegistryKey(trimmed)) {
        if (isInsideRegistryRecord(trimmed, program.registryPath)) {
            leftover.confidence = MatchConfidence::High;
            leftover.reason = reasonText("Ключ реестра принадлежит программе.");
            leftover.isRelated = true;
            return leftover;
        }
    } else if (isInsideInstallLocation(trimmed, program.installLocation)) {
        leftover.confidence = MatchConfidence::High;
        leftover.reason = reasonText("Находится в каталоге установки.");
        leftover.isRelated = true;
        return leftover;
    }

    if (sharesProductCode(program, trimmed)) {
        leftover.confidence = MatchConfidence::High;
        leftover.reason = reasonText("Содержит код продукта из записи установки.");
        leftover.isRelated = true;
        return leftover;
    }

    const QStringList variants = nameVariants(program.name);
    if (componentMatchesName(trimmed, variants)) {
        leftover.confidence = MatchConfidence::Medium;
        leftover.reason = reasonText("Совпадает с названием программы.");
        leftover.isRelated = true;
        return leftover;
    }
    if (componentMatchesPublisher(trimmed, program.publisher)) {
        leftover.reason = reasonText("Совпадает только с издателем.");
        leftover.isRelated = true;
        return leftover;
    }
    if (componentContainsNameWords(trimmed, variants)) {
        leftover.reason = reasonText("Частично совпадает с названием программы.");
        leftover.isRelated = true;
        return leftover;
    }

    leftover.reason = reasonText("Совпадений с программой не найдено.");
    return leftover;
}

bool LeftoverMatcher::isCheckedByDefault(MatchConfidence confidence)
{
    return confidence != MatchConfidence::Low;
}

bool LeftoverMatcher::nameMatches(const InstalledProgram &program, const QString &text)
{
    if (text.trimmed().isEmpty())
        return false;
    const QStringList variants = nameVariants(program.name);
    return componentMatchesName(text, variants) || componentContainsNameWords(text, variants);
}

} // namespace electroclean
