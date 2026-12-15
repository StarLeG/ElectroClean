// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file appxcatalog.cpp
 * @brief Чтение Appx через Windows.Management.Deployment без запуска оболочки.
 */

#include "appxcatalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>

namespace electroclean {

namespace {

/**
 * @brief Возвращает текст WinRT без промежуточного преобразования в UTF-8.
 * @param[in] value Строка из WinRT.
 * @return Строка Qt, владеющая копией данных.
 */
QString fromWinrt(const winrt::hstring &value)
{
    return QString::fromWCharArray(value.c_str(), value.size());
}

/**
 * @brief Читает необязательное свойство, которое может быть недоступно отдельно от пакета.
 * @tparam Getter Тип операции чтения.
 * @param[in] read Операция чтения одного поля.
 * @return Значение свойства или пустое значение его типа при отказе WinRT.
 */
template <typename Getter>
auto optionalProperty(Getter read) -> decltype(read())
{
    try {
        return read();
    } catch (const winrt::hresult_error &) {
        return {};
    }
}

/**
 * @brief Сопоставляет архитектуру пакета с обозначением в таблице.
 * @param[in] architecture Значение PackageId.Architecture.
 * @return Техническое обозначение или пустая строка для неизвестной архитектуры.
 */
QString architectureName(winrt::Windows::System::ProcessorArchitecture architecture)
{
    using Architecture = winrt::Windows::System::ProcessorArchitecture;
    switch (architecture) {
    case Architecture::X86:
        return QStringLiteral("x86");
    case Architecture::X64:
        return QStringLiteral("x64");
    case Architecture::Arm:
        return QStringLiteral("ARM");
    case Architecture::Arm64:
        return QStringLiteral("ARM64");
    case Architecture::X86OnArm64:
        return QStringLiteral("x86/ARM64");
    case Architecture::Neutral:
        return QStringLiteral("neutral");
    default:
        return {};
    }
}

/**
 * @brief Находит файл логотипа в каталоге пакета, в том числе с квалификатором масштаба.
 * @param[in] info Сведения о пакете.
 * @return Локальный путь к значку или пустая строка для недоступного ресурса.
 */
QString packageIconPath(const AppxPackageInfo &info)
{
    const QString root = QDir::fromNativeSeparators(info.installLocation);
    if (!QDir::isAbsolutePath(root) || root.startsWith(QStringLiteral("//")) ||
        !info.logo.isValid() || !info.logo.host().isEmpty())
        return {};

    QString path;
    if (info.logo.isLocalFile())
        path = info.logo.toLocalFile();
    else if (info.logo.scheme() == QStringLiteral("ms-appx"))
        path = QDir(root).filePath(info.logo.path().mid(1));
    else
        return {};

    path = QDir::cleanPath(path);
    if (!path.startsWith(root + QLatin1Char('/'), Qt::CaseInsensitive))
        return {};
    const QFileInfo file(path);
    if (file.isFile())
        return path;

    /** Для логического имени Logo.png манифест может содержать только Logo.scale-100.png. */
    const QString filter = file.completeBaseName() + QStringLiteral(".scale-*.") + file.suffix();
    const auto variants = file.dir().entryList({filter}, QDir::Files, QDir::Name);
    return variants.isEmpty() ? QString() : file.dir().filePath(variants.first());
}

/**
 * @brief Получает данные пакета, даже если его ресурсы локализации недоступны.
 * @param[in] package Основной пакет текущего пользователя.
 * @return Снимок для преобразования в строку таблицы.
 */
AppxPackageInfo readPackage(const winrt::Windows::ApplicationModel::Package &package)
{
    const auto id = package.Id();
    const auto version = id.Version();
    AppxPackageInfo info;
    info.fullName = fromWinrt(id.FullName());
    info.name = fromWinrt(id.Name());
    info.familyName = fromWinrt(id.FamilyName());
    info.architecture = architectureName(id.Architecture());
    info.version = {version.Major, version.Minor, version.Build, version.Revision};
    info.displayName = optionalProperty([&] { return fromWinrt(package.DisplayName()); });
    info.publisher = optionalProperty([&] { return fromWinrt(package.PublisherDisplayName()); });
    if (info.publisher.isEmpty())
        info.publisher = optionalProperty([&] { return fromWinrt(id.Publisher()); });
    info.installLocation = optionalProperty([&] {
        const auto location = package.InstalledLocation();
        return location ? fromWinrt(location.Path()) : QString();
    });
    info.logo = optionalProperty([&] {
        const auto logo = package.Logo();
        return logo ? QUrl(fromWinrt(logo.AbsoluteUri())) : QUrl();
    });
    info.installDate = optionalProperty([&] {
        const auto date = package.InstalledDate();
        if (date.time_since_epoch().count() <= 0)
            return QDate();
        return QDateTime::fromSecsSinceEpoch(winrt::clock::to_time_t(date)).date();
    });
    return info;
}

} // namespace

InstalledProgram programFromAppx(const AppxPackageInfo &info)
{
    InstalledProgram program;
    program.packageFullName = info.fullName;
    program.identifier = info.familyName.isEmpty() ? info.name : info.familyName;
    program.name = info.displayName.trimmed();
    if (program.name.isEmpty() ||
        program.name.startsWith(QStringLiteral("ms-resource:"), Qt::CaseInsensitive))
        program.name = info.name;
    program.publisher = info.publisher;
    program.architecture = info.architecture;
    program.version = QStringLiteral("%1.%2.%3.%4")
                          .arg(info.version[0])
                          .arg(info.version[1])
                          .arg(info.version[2])
                          .arg(info.version[3]);
    program.installDate = info.installDate;
    program.installLocation = info.installLocation;
    program.iconPath = packageIconPath(info);
    program.group = ProgramGroup::Store;
    program.source = QStringLiteral("appx");
    return program;
}

QList<InstalledProgram> appxPrograms(const std::atomic_bool &cancelled, QString &error)
{
    error.clear();
    QList<InstalledProgram> programs;
    if (cancelled.load())
        return programs;

    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        const auto cleanup = qScopeGuard([] { winrt::uninit_apartment(); });
        using namespace winrt::Windows::Management::Deployment;
        const PackageManager manager;
        /** Пустой SID означает текущего пользователя и не требует прав администратора. */
        const auto packages = manager.FindPackagesForUserWithPackageTypes(L"", PackageTypes::Main);
        for (const auto &package : packages) {
            if (cancelled.load())
                break;
            try {
                programs.append(programFromAppx(readPackage(package)));
            } catch (const winrt::hresult_error &failure) {
                /** Между перечислением и чтением пакет могли обновить или удалить. */
                if (error.isEmpty())
                    error = fromWinrt(failure.message());
            }
        }
    } catch (const winrt::hresult_error &failure) {
        error = fromWinrt(failure.message());
    }
    return programs;
}

bool matchesAppxPackage(const InstalledProgram &program, const QString &familyName,
                        const QString &fullName)
{
    return program.group == ProgramGroup::Store && program.source == QStringLiteral("appx") &&
           !fullName.isEmpty() && !familyName.isEmpty() && program.packageFullName == fullName &&
           program.identifier == familyName;
}

QString removeAppxPackage(const InstalledProgram &program)
{
    const auto unavailable = QCoreApplication::translate("Appx", "Пакет не найден или обновлён.");
    if (!matchesAppxPackage(program, program.identifier, program.packageFullName))
        return unavailable;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        const auto cleanup = qScopeGuard([] { winrt::uninit_apartment(); });
        using namespace winrt::Windows::Management::Deployment;
        const PackageManager manager;
        const auto packages = manager.FindPackagesForUserWithPackageTypes(L"", PackageTypes::Main);
        for (const auto &package : packages) {
            const auto id = package.Id();
            if (!matchesAppxPackage(program, fromWinrt(id.FamilyName()), fromWinrt(id.FullName())))
                continue;
            const auto result = manager.RemovePackageAsync(id.FullName()).get();
            winrt::check_hresult(result.ExtendedErrorCode());
            return fromWinrt(result.ErrorText());
        }
    } catch (const winrt::hresult_error &failure) {
        return QCoreApplication::translate("Appx", "Ошибка Windows (%1): %2")
            .arg(failure.code().value)
            .arg(fromWinrt(failure.message()));
    }
    return unavailable;
}

} // namespace electroclean
