#include "core/BlockPipeline.h"

#include <QByteArrayView>

namespace ltfsgui {

BlockWorker::BlockWorker(Work work, int maxQueued)
    : m_work(std::move(work)), m_max(qMax(1, maxQueued))
{
    m_thread = std::thread([this] { loop(); });
}

BlockWorker::~BlockWorker()
{
    abort();
}

void BlockWorker::loop()
{
    while (true) {
        QByteArray block;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_changed.wait(lock, [this] { return m_aborted || !m_queue.empty() || m_closed; });
            if (m_aborted || m_queue.empty())
                return; // aborted, or closed and drained
            block = std::move(m_queue.front());
            m_queue.pop_front();
        }
        m_changed.notify_all(); // room in the queue
        if (!m_work(block)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_failed = true;
            m_queue.clear();
            m_changed.notify_all();
            return;
        }
    }
}

bool BlockWorker::push(const QByteArray &block)
{
    std::unique_lock<std::mutex> lock(m_mutex);
    m_changed.wait(lock, [this] { return m_aborted || m_failed || static_cast<int>(m_queue.size()) < m_max; });
    if (m_aborted || m_failed || m_closed)
        return false;
    m_queue.push_back(block);
    lock.unlock();
    m_changed.notify_all();
    return true;
}

bool BlockWorker::finish()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_closed = true;
    }
    m_changed.notify_all();
    if (!m_joined && m_thread.joinable()) {
        m_thread.join();
        m_joined = true;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_failed && !m_aborted;
}

void BlockWorker::abort()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_aborted = true;
        m_queue.clear();
    }
    m_changed.notify_all();
    if (!m_joined && m_thread.joinable()) {
        m_thread.join();
        m_joined = true;
    }
}

ParallelHash::ParallelHash(const QList<QCryptographicHash::Algorithm> &algorithms, int maxQueued)
{
    for (const QCryptographicHash::Algorithm a : algorithms) {
        m_hashes.push_back(std::make_unique<QCryptographicHash>(a));
        QCryptographicHash *hash = m_hashes.back().get();
        m_workers.push_back(std::make_unique<BlockWorker>(
            [hash](const QByteArray &block) {
                hash->addData(QByteArrayView(block));
                return true;
            },
            maxQueued));
    }
}

ParallelHash::~ParallelHash()
{
    abort();
}

void ParallelHash::addData(const QByteArray &block)
{
    for (auto &w : m_workers)
        w->push(block);
}

QList<QByteArray> ParallelHash::results()
{
    QList<QByteArray> out;
    for (auto &w : m_workers)
        w->finish();
    for (auto &h : m_hashes)
        out << h->result();
    return out;
}

void ParallelHash::abort()
{
    for (auto &w : m_workers)
        w->abort();
}

} // namespace ltfsgui
