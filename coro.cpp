#include "coro.h"
#include "http_connect.h"
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>

// ============================================================
// Awaitable 实现
// ============================================================

void AwaitRead::await_suspend(std::coroutine_handle<> h)  { sched->suspend_read(fd, h); }
void AwaitWrite::await_suspend(std::coroutine_handle<> h) { sched->suspend_write(fd, h); }

// ============================================================
// 调度器
// ============================================================

void CoroScheduler::mod_epoll(int fd, uint32_t events)
{
    epoll_event ev;
    ev.data.fd = fd;
    ev.events  = events | EPOLLONESHOT;  // LT 模式避免数据提前到达丢失
    if (epoll_ctl(m_epollfd, EPOLL_CTL_MOD, fd, &ev) < 0)
        epoll_ctl(m_epollfd, EPOLL_CTL_ADD, fd, &ev);
}

void CoroScheduler::suspend_read(int fd, std::coroutine_handle<> h)
{
    m_readers[fd] = h;
    mod_epoll(fd, EPOLLIN | EPOLLRDHUP);
    ++m_pending;
}

void CoroScheduler::suspend_write(int fd, std::coroutine_handle<> h)
{
    m_writers[fd] = h;
    mod_epoll(fd, EPOLLOUT | EPOLLRDHUP);
    ++m_pending;
}

void CoroScheduler::dispatch(int fd, uint32_t events)
{
    if (events & (EPOLLRDHUP | EPOLLHUP | EPOLLERR)) {
        if (m_readers[fd]) { auto h = m_readers[fd]; m_readers[fd] = nullptr; --m_pending; resume(h); }
        if (m_writers[fd]) { auto h = m_writers[fd]; m_writers[fd] = nullptr; --m_pending; resume(h); }
    } else if (events & EPOLLIN) {
        if (m_readers[fd]) { auto h = m_readers[fd]; m_readers[fd] = nullptr; --m_pending; resume(h); }
    } else if (events & EPOLLOUT) {
        if (m_writers[fd]) { auto h = m_writers[fd]; m_writers[fd] = nullptr; --m_pending; resume(h); }
    }
}

// ============================================================
// 每连接协程
// ============================================================

Task handle_http(int sockfd, http_connect *conn, CoroScheduler *sched)
{
    char buf[http_connect::READ_BUF_SIZE];

    // ---- 读 ----
    co_await AwaitRead{sockfd, sched};

    ssize_t total = 0;
    while (total < (ssize_t)sizeof(buf) - 1) {
        ssize_t n = recv(sockfd, buf + total, sizeof(buf) - 1 - total, 0);
        if (n > 0) total += n;
        else if (n == 0) co_return;
        else { if (errno == EAGAIN || errno == EWOULDBLOCK) break; else co_return; }
    }
    if (total <= 0) co_return;
    buf[total] = '\0';

    conn->copy_read_data(buf, total);

    // ---- 处理 ----
    conn->process();
    conn->mark_ready_write();

    // ---- 写（EAGAIN 时挂起等待） ----
    // handle_epollout: true=还需继续写, false=全部发送完毕
    for (int i = 0; i < 128; ++i) {
        if (!conn->handle_epollout()) break;
        co_await AwaitWrite{sockfd, sched};
    }

    // 关闭连接（HTTP/1.0 语义），回收对象
    shutdown(sockfd, SHUT_RDWR);
    close(sockfd);
    conn->recycle();
    co_return;
}
