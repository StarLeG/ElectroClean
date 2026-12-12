// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programlistloader.cpp
 * @brief Загрузка списка программ вне интерфейсного потока.
 */

#include "programlistloader.h"

#include <QtConcurrent>

namespace electroclean {

ProgramListLoader::ProgramListLoader(IPlatformBackend *backend, QObject *parent)
    : QObject(parent)
    , m_backend(backend)
{
}

void ProgramListLoader::load()
{
    if (m_watcher || !m_backend)
        return;

    // Указатель захватывается по значению: бэкенд загрузчику не принадлежит
    // и должен пережить это чтение, что гарантирует деструктор.
    IPlatformBackend *backend = m_backend;
    auto future = QtConcurrent::run([backend] { return backend->installedPrograms(); });

    m_watcher = new QFutureWatcher<QList<InstalledProgram>>(this);
    connect(m_watcher, &QFutureWatcherBase::finished, this, [this] {
        const QList<InstalledProgram> programs = m_watcher->result();
        m_watcher->deleteLater();
        m_watcher = nullptr;
        emit loaded(programs);
    });
    m_watcher->setFuture(future);
}

ProgramListLoader::~ProgramListLoader()
{
    if (!m_watcher)
        return;
    // Дожидаемся чтения до уничтожения бэкенда, которым оно пользуется.
    m_watcher->waitForFinished();
}

} // namespace electroclean
