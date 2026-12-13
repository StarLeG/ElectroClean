// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file programlistloader.cpp
 * @brief Загрузка списка программ вне интерфейсного потока.
 */

#include "programlistloader.h"

#include <QtConcurrentRun>

namespace electroclean {

ProgramListLoader::ProgramListLoader(IPlatformBackend *backend, QObject *parent)
    : QObject(parent), m_backend(backend)
{
}

void ProgramListLoader::load()
{
    if (m_watcher || !m_backend)
        return;

    m_cancelRequested = false;
    auto future = QtConcurrent::run([this] {
        Result result;
        result.programs = m_backend->loadPrograms(m_cancelRequested, result.warning);
        return result;
    });

    m_watcher = new QFutureWatcher<Result>(this);
    connect(m_watcher, &QFutureWatcherBase::finished, this, [this] {
        const Result result = m_watcher->result();
        m_watcher->deleteLater();
        m_watcher = nullptr;
        if (m_cancelRequested) {
            emit cancelled();
            return;
        }
        m_warning = result.warning;
        emit loaded(result.programs);
    });
    m_watcher->setFuture(future);
}

void ProgramListLoader::cancel()
{
    m_cancelRequested = true;
}

ProgramListLoader::~ProgramListLoader()
{
    cancel();
    if (!m_watcher)
        return;
    // Дожидаемся чтения до уничтожения бэкенда, которым оно пользуется.
    m_watcher->waitForFinished();
}

} // namespace electroclean
