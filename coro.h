#ifndef CORO_H
#define CORO_H

#include <coroutine>
#include <sys/epoll.h>
#include <cstdint>

class CoroScheduler;

// 挂起点类型
struct AwaitRead {
    int fd; CoroScheduler *sched;
    bool await_ready() { return false; }
    void await_suspend(std::coroutine_handle<> h);
    ssize_t await_resume() { return 0; }
};
struct AwaitWrite {
    int fd; CoroScheduler *sched;
    bool await_ready() { return false; }
    void await_suspend(std::coroutine_handle<> h);
    ssize_t await_resume() { return 0; }
};

// 协程任务
struct Task {
    struct promise_type {
        Task get_return_object() { return Task{std::coroutine_handle<promise_type>::from_promise(*this)}; }
        std::suspend_never initial_suspend() { return {}; }
        std::suspend_never final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() {}
    };
    std::coroutine_handle<promise_type> handle;
};

// 调度器：共享 webserver 的 epollfd
class CoroScheduler {
public:
    CoroScheduler(int epollfd) : m_epollfd(epollfd), m_pending(0) {
        for (int i = 0; i < MAX_FD; ++i) { m_readers[i] = m_writers[i] = nullptr; }
    }

    bool has_pending() const { return m_pending > 0; }

    // 由 webserver 事件循环调用：将就绪 fd 分派给挂起的协程
    void dispatch(int fd, uint32_t events);

private:
    friend struct AwaitRead;
    friend struct AwaitWrite;

    void suspend_read(int fd, std::coroutine_handle<> h);
    void suspend_write(int fd, std::coroutine_handle<> h);
    void resume(std::coroutine_handle<> h) { if (h && !h.done()) h.resume(); }
    void mod_epoll(int fd, uint32_t events);

    static const int MAX_FD = 65536;
    int  m_epollfd;
    int  m_pending;
    std::coroutine_handle<> m_readers[MAX_FD];
    std::coroutine_handle<> m_writers[MAX_FD];
};

class http_connect;
Task handle_http(int sockfd, http_connect *conn, CoroScheduler *sched);

#endif
