#include <deque>
#include <mutex>
#include <assert.h>
#include <utility>
#include <condition_variable>

#ifndef SYNC_QUEUE_2_HPP
#define SYNC_QUEUE_2_HPP

namespace pool
{
    const size_t MaxTaskCount = 500;
    template <class T>
    class SyncQueue
    {
    private:
        std::deque<T> m_queue;
        mutable std::mutex m_mutex;
        std::condition_variable m_notEmpty;
        std::condition_variable m_notFull;
        std::condition_variable m_waitStop;
        int m_maxsize;
        int m_waitTime;
        bool m_needStop;
        int m_timeout;

        bool IsFull() const
        {
            return m_queue.size() >= m_maxsize;
        }
        bool IsEmpty() const
        {
            return m_queue.empty();
        }
        template <class F>
        int Add(F &&task)
        {
            std::unique_lock<std::mutex> locker(m_mutex);

            if (m_notFull.wait_for(locker, std::chrono::milliseconds(m_timeout), [this]() -> bool
                                   {
                                       return m_needStop || !IsFull();
                                   }) == false)
            {
                return -1;
            }
            if (m_needStop)
                return -2;
            m_queue.push_back(std::forward<F>(task));
            m_notEmpty.notify_all();
            return 0;
        }

    public:
        SyncQueue(int maxsize = MaxTaskCount, int timeout = 1)
            : m_maxsize(maxsize),
              m_timeout(timeout),
              m_waitTime(timeout),
              m_needStop(false)
        {
        }
        ~SyncQueue()
        {
            if (!m_needStop)
            {
                Stop();
            }
        }

        int Put(const T &task)
        {
            return Add(task);
        }
        int Put(T &&task)
        {
            return Add(std::forward<T>(task));
        }

        void Task(std::deque<T> *pdeq)
        {
            assert(pdeq != nullptr);
            std::unique_lock<std::mutex> locker(m_mutex);
            m_notEmpty.wait(locker, [this]() -> bool
                            {
                                return m_needStop || !IsEmpty();
                            });
            if (m_needStop)
                return;
            *pdeq = std::move(m_queue);
            m_notFull.notify_all();
            m_waitStop.notify_all();
        }
        void Task(T *ps)
        {
            assert(ps != nullptr);
            std::unique_lock<std::mutex> locker(m_mutex);
            m_notEmpty.wait(locker, [this]() -> bool
                            {
                return m_needStop||!IsEmpty(); });
            if (m_needStop)
                return;
            *ps = m_queue.front();
            m_queue.pop_front();
            m_notFull.notify_all();
            m_waitStop.notify_all();
        }

        void Stop()
        {
            {
                std::unique_lock<std::mutex> locker(m_mutex);
                m_needStop = true;
            }
            m_notEmpty.notify_all();
            m_notFull.notify_all();
        }
        void WaitQueueEmptyStop()
        {
            std::unique_lock<std::mutex> locker(m_mutex);
            while (!IsEmpty())
            {
                m_waitStop.wait_for(locker, std::chrono::milliseconds(m_waitTime));
            }
            m_needStop = true;
            m_notEmpty.notify_all();
            m_notFull.notify_all();
        }
        bool Empty() const
        {
            std::unique_lock<std::mutex> locker(m_mutex);
            return m_queue.size() == 0;
        }
        bool Full() const
        {
            std::unique_lock<std::mutex> locker(m_mutex);
            return m_queue.size() >= m_maxsize;
        }

        size_t Size() const
        {
            std::unique_lock<std::mutex> locker(m_mutex);
            return m_queue.size();
        }
        size_t Count() const
        {
            std::unique_lock<std::mutex> locker(m_mutex);
            return m_queue.size();
        }
    };
}

#endif
