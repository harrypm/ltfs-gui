#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QList>

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

// Copying and hashing on several cores. A file is read in one thread; the
// blocks it reads go to other threads at the same time: one that writes them
// (the copy) and one per hash algorithm. A file then copies at the speed of
// its slowest step instead of the sum of all of them. One hash of one file
// cannot itself be split over cores (every block depends on the one before),
// but two algorithms run side by side.
//
// Blocks are QByteArrays the reader does not touch again after handing them
// over (a new one per read), so they are shared between threads, not copied.
namespace ltfsgui {

// One thread that handles blocks in order. Its queue holds at most
// maxQueued blocks: a reader faster than this thread waits.
class BlockWorker {
public:
    // work: false stops the worker (an error); later blocks are dropped.
    using Work = std::function<bool(const QByteArray &block)>;
    BlockWorker(Work work, int maxQueued = 4);
    ~BlockWorker(); // aborts and waits for the thread
    BlockWorker(const BlockWorker &) = delete;
    BlockWorker &operator=(const BlockWorker &) = delete;

    // Waits while the queue is full; false once the worker has stopped.
    bool push(const QByteArray &block);
    // No more blocks: waits until every block is handled. True when work
    // never returned false (and nothing was aborted).
    bool finish();
    // Drops what is queued and stops the thread.
    void abort();

private:
    void loop();

    Work m_work;
    int m_max;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::deque<QByteArray> m_queue;
    bool m_closed = false;
    bool m_aborted = false;
    bool m_failed = false;
    bool m_joined = false;
    std::thread m_thread;
};

// The same blocks hashed with one or more algorithms, each in its own thread.
class ParallelHash {
public:
    explicit ParallelHash(const QList<QCryptographicHash::Algorithm> &algorithms, int maxQueued = 4);
    ~ParallelHash();
    void addData(const QByteArray &block);
    // After the last block: one digest per algorithm, in the order given.
    QList<QByteArray> results();
    void abort();

private:
    std::vector<std::unique_ptr<QCryptographicHash>> m_hashes;
    std::vector<std::unique_ptr<BlockWorker>> m_workers;
};

} // namespace ltfsgui
