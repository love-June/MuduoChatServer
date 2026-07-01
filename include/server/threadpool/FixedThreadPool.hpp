// 用来把任务投递到线程池中，线程池中的线程会从任务队列中取出任务并执行
#include "syncQueue_2.hpp"
#include <functional>
#include <thread>
#include <list>
#include <atomic>
#include <future>
#include <memory>
#include <iostream>

#ifndef FIXED_THREAD_POOL
#define FIXED_THREAD_POOL

namespace pool
{
    using TaskType = std::function<void(void)>;
    class FixedThreadPool
    {
    private:
        pool::SyncQueue<TaskType> m_queue;
        std::list<std::shared_ptr<std::thread>> m_threadgroup;
        std::atomic_bool m_running;
        std::once_flag m_flag;
        void Start(int numThreads)
        {
            m_running = true;
            for (int i = 0; i < numThreads; ++i)
            {
                m_threadgroup.push_back(std::make_shared<std::thread>(&FixedThreadPool::RunThread, this));
            }
        }
        void RunThread()
        {
            while (m_running)
            {
                TaskType task;
                m_queue.Task(&task);
                if (task)
                {
                    task();
                }
            }
        }
        void StopThreadGroup()
        {
            m_queue.WaitQueueEmptyStop();
            m_running = false;

            for (auto &tha : m_threadgroup)
            {
                if (tha->joinable())
                {
                    tha->join();
                }
            }
            m_threadgroup.clear();
        }

    public:
        FixedThreadPool(const size_t taskquesize = 2000, int numthreads = std::thread::hardware_concurrency())
            : m_queue(taskquesize), m_running(false)
        {
            Start(numthreads);
        }
        ~FixedThreadPool()
        {
            if (m_running)
            {
                Stop();
            }
        }

        void Stop()
        {
            std::call_once(m_flag, [this]() -> void
                           { StopThreadGroup(); });
        }
        void AddTask(const TaskType &task)
        {
            if (m_queue.Put(task) != 0)
            {
                std::cerr << "AddTask failed!" << std::endl;
                task();
            }
        }
        void AddTask(TaskType &&task)
        {
            if (m_queue.Put(std::move(task)) != 0)
            {
                std::cerr << "AddTask failed!" << std::endl;
                task();
            }
        }
        template <class Func, class... Args>
        auto submit(Func &&func, Args &&...args)
        {
            using RetType = decltype(func(args...));
            auto task = std::make_shared<std::packaged_task<RetType()>>(
                std::bind(std::forward<Func>(func), std::forward<Args>(args)...));
            std::future<RetType> result = task->get_future();
            if (m_queue.Put([task]() mutable
                            { (*task)(); }) != 0)
            {
                std::cerr << "submit failed!" << std::endl;
                (*task)();
            }
            return result;
        }
    };

}
#endif
