#ifndef THREADPOOL_H
#define THREADPOOL_H

#include <queue>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <type_traits>
#include <memory>

// ============================================================
// CRTP 线程池 — Pimpl 封装，双条件变量生产者-消费者模型
//
// m_cond_not_empty — 工作线程等待  → push() 唤醒
// m_cond_not_full  — 生产者等待    → worker消费后唤醒
// ============================================================

template <typename Derived, typename Task>
class ThreadPoolBase {
public:
    explicit ThreadPoolBase(int num = 8, int max_queue = 10000);
    ~ThreadPoolBase();

    // 禁止拷贝
    ThreadPoolBase(const ThreadPoolBase &) = delete;
    ThreadPoolBase &operator=(const ThreadPoolBase &) = delete;

    // 阻塞投递：队列满时等待
    bool push(Task *task);

    // 非阻塞投递：队列满时立即返回 false
    bool try_push(Task *task);

    int queue_size();
    int idle_count();

private:
    void worker_loop();

    // Pimpl：所有实现细节隐藏在 Impl 中
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// ============================================================
// Impl 定义（模板需在头文件中可见，但对调用者不透明）
// ============================================================

template <typename Derived, typename Task>
struct ThreadPoolBase<Derived, Task>::Impl {
    Impl(int num, int max_queue)
        : m_stop(false), m_max_queue(max_queue), m_idle(0)
    {
        // 工作线程在 ThreadPoolBase 构造函数中创建
    }

    std::vector<std::thread>  m_threads;
    std::queue<Task *>        m_queue;
    std::mutex                m_mutex;
    std::condition_variable   m_cond_not_empty;
    std::condition_variable   m_cond_not_full;
    bool                      m_stop;
    int                       m_max_queue;
    int                       m_idle;
};

// ============================================================
// 方法实现
// ============================================================

template <typename Derived, typename Task>
ThreadPoolBase<Derived, Task>::ThreadPoolBase(int num, int max_queue)
    : m_impl(new Impl(num, max_queue))
{
    static_assert(std::is_base_of<ThreadPoolBase<Derived, Task>, Derived>::value,
                  "Derived must inherit from ThreadPoolBase");

    for (int i = 0; i < num; ++i)
        m_impl->m_threads.emplace_back(&ThreadPoolBase::worker_loop, this);
}

template <typename Derived, typename Task>
ThreadPoolBase<Derived, Task>::~ThreadPoolBase()
{
    {
        std::lock_guard<std::mutex> lock(m_impl->m_mutex);
        m_impl->m_stop = true;
    }
    m_impl->m_cond_not_empty.notify_all();
    m_impl->m_cond_not_full.notify_all();

    for (auto &t : m_impl->m_threads) {
        if (t.joinable()) t.join();
    }
}

template <typename Derived, typename Task>
bool ThreadPoolBase<Derived, Task>::push(Task *task)
{
    std::unique_lock<std::mutex> lock(m_impl->m_mutex);

    while (!m_impl->m_stop && (int)m_impl->m_queue.size() >= m_impl->m_max_queue)
        m_impl->m_cond_not_full.wait(lock);

    if (m_impl->m_stop) return false;

    m_impl->m_queue.push(task);
    m_impl->m_cond_not_empty.notify_one();
    return true;
}

template <typename Derived, typename Task>
bool ThreadPoolBase<Derived, Task>::try_push(Task *task)
{
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    if ((int)m_impl->m_queue.size() >= m_impl->m_max_queue)
        return false;
    m_impl->m_queue.push(task);
    m_impl->m_cond_not_empty.notify_one();
    return true;
}

template <typename Derived, typename Task>
int ThreadPoolBase<Derived, Task>::queue_size()
{
    std::lock_guard<std::mutex> lock(m_impl->m_mutex);
    return (int)m_impl->m_queue.size();
}

template <typename Derived, typename Task>
int ThreadPoolBase<Derived, Task>::idle_count()
{
    return m_impl->m_idle;
}

template <typename Derived, typename Task>
void ThreadPoolBase<Derived, Task>::worker_loop()
{
    while (true) {
        Task *task = nullptr;
        {
            std::unique_lock<std::mutex> lock(m_impl->m_mutex);

            ++m_impl->m_idle;

            m_impl->m_cond_not_empty.wait(lock, [this] {
                return m_impl->m_stop || !m_impl->m_queue.empty();
            });

            if (m_impl->m_stop && m_impl->m_queue.empty()) {
                --m_impl->m_idle;
                return;
            }

            task = m_impl->m_queue.front();
            m_impl->m_queue.pop();
            --m_impl->m_idle;

            m_impl->m_cond_not_full.notify_one();
        }

        if (task)
            static_cast<Derived *>(this)->run(task);
    }
}

// ============================================================
// HTTP 线程池
// ============================================================

class http_connect;

class HttpPool : public ThreadPoolBase<HttpPool, http_connect> {
public:
    explicit HttpPool(int num = 8)
        : ThreadPoolBase<HttpPool, http_connect>(num) {}

    void run(http_connect *conn);
};

#endif
