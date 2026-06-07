#include "webserver.h"

int WebServer::s_pipefd[2] = { -1, -1 };

WebServer::WebServer()
    : m_listenfd(-1), m_epollfd(-1), m_trig_mode(TRIG_ET),
      m_doc_root(nullptr), m_coro_sched(nullptr), m_running(false)
{
    memset(m_clients,    0, sizeof(m_clients));
    memset(m_timer_data, 0, sizeof(m_timer_data));
    m_pipefd[0] = m_pipefd[1] = -1;

    // 预分配所有连接对象，避免运行时 malloc
    for (int i = 0; i < MAX_FD; ++i) {
        m_clients[i] = new http_connect();
    }
    printf("[webserver] pre-allocated %d http_connect objects (%.1f MB)\n",
           MAX_FD, (double)(MAX_FD * sizeof(http_connect)) / (1024 * 1024));
}

WebServer::~WebServer()
{
    if (m_listenfd != -1) close(m_listenfd);
    if (m_epollfd  != -1) close(m_epollfd);
    if (m_pipefd[0] != -1) close(m_pipefd[0]);
    if (m_pipefd[1] != -1) close(m_pipefd[1]);
    delete m_coro_sched;
    for (int i = 0; i < MAX_FD; ++i) {
        delete m_clients[i];
        if (m_timer_data[i]) {
            delete m_timer_data[i];
        }
    }
}

// ---------- 信号处理（SIGALRM 驱动定时器） ----------

void WebServer::sig_handler(int sig)
{
    // 通过管道通知事件循环
    int saved_errno = errno;
    send(WebServer::s_pipefd[1], (char *)&sig, 1, 0);
    errno = saved_errno;
}

void WebServer::setup_signal(int sig)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sig_handler;
    sa.sa_flags   = SA_RESTART;
    sigfillset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);
}

void WebServer::timer_tick()
{
    m_timer_list.tick();
    alarm(TIMESLOT);  // 重新定时
}

// ---------- 初始化 ----------

bool WebServer::init(int port, TriggerMode trig_mode, const char *doc_root)
{
    m_trig_mode = trig_mode;
    m_doc_root  = doc_root;

    if (!create_listen_socket(port, trig_mode))
        return false;

    m_epollfd = epoll_create1(0);
    if (m_epollfd < 0) {
        perror("epoll_create1");
        return false;
    }
    m_coro_sched = new CoroScheduler(m_epollfd);

    // 信号管道
    if (socketpair(PF_UNIX, SOCK_STREAM, 0, m_pipefd) < 0) {
        perror("socketpair");
        return false;
    }
    s_pipefd[0] = m_pipefd[0];
    s_pipefd[1] = m_pipefd[1];
    fcntl(m_pipefd[0], F_SETFL, O_NONBLOCK);
    fcntl(m_pipefd[1], F_SETFL, O_NONBLOCK);

    // listenfd 加入 epoll
    epoll_event ev;
    ev.data.fd = m_listenfd;
    ev.events  = EPOLLIN;
    if (trig_mode == TRIG_ET)
        ev.events |= EPOLLET;
    epoll_ctl(m_epollfd, EPOLL_CTL_ADD, m_listenfd, &ev);

    // pipefd[0] 加入 epoll 接收信号通知
    ev.data.fd = m_pipefd[0];
    ev.events  = EPOLLIN;
    epoll_ctl(m_epollfd, EPOLL_CTL_ADD, m_pipefd[0], &ev);

    // 信号设置
    signal(SIGPIPE, SIG_IGN);
    setup_signal(SIGALRM);
    setup_signal(SIGTERM);
    alarm(TIMESLOT);

    printf("[webserver] port=%d trigger=%s root=%s timeout=%ds\n",
           port, trig_mode == TRIG_ET ? "ET" : "LT", doc_root, http_connect::TIMEOUT);
    return true;
}

bool WebServer::create_listen_socket(int port, TriggerMode /*trig_mode*/)
{
    m_listenfd = socket(AF_INET, SOCK_STREAM, 0);
    if (m_listenfd < 0) { perror("socket"); return false; }

    int opt = 1;
    setsockopt(m_listenfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    int flags = fcntl(m_listenfd, F_GETFL, 0);
    fcntl(m_listenfd, F_SETFL, flags | O_NONBLOCK);

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons(port);

    if (bind(m_listenfd, (sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind"); return false;
    }
    if (listen(m_listenfd, SOMAXCONN) < 0) {
        perror("listen"); return false;
    }
    return true;
}

// ---------- 事件循环 ----------

void WebServer::run()
{
    m_running = true;
    printf("[webserver] event loop started\n");

    bool timeout = false;
    bool stop    = false;

    while (!stop) {
        int n = epoll_wait(m_epollfd, m_events, MAX_EVENTS, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            break;
        }

        for (int i = 0; i < n; ++i) {
            int fd = m_events[i].data.fd;

            if (fd == m_listenfd) {
                accept_connections();
            } else if (fd == m_pipefd[0] && (m_events[i].events & EPOLLIN)) {
                char sigbuf[16];
                ssize_t ret = recv(m_pipefd[0], sigbuf, sizeof(sigbuf), 0);
                if (ret <= 0) continue;
                for (ssize_t j = 0; j < ret; ++j) {
                    switch (sigbuf[j]) {
                    case SIGALRM: timeout = true; break;
                    case SIGTERM: stop = true; break;
                    }
                }
            } else {
                m_coro_sched->dispatch(fd, m_events[i].events);
            }
        }

        if (timeout) {
            timer_tick();
            timeout = false;
        }
    }
}

void WebServer::accept_connections()
{
    while (true) {
        sockaddr_in addr;
        socklen_t len = sizeof(addr);
        int connfd = accept(m_listenfd, (sockaddr *)&addr, &len);

        if (connfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            continue;
        }
        if (connfd >= MAX_FD) { close(connfd); continue; }
        if (m_clients[connfd]->in_use()) { close(connfd); continue; }

        // 非阻塞
        fcntl(connfd, F_SETFL, fcntl(connfd, F_GETFL, 0) | O_NONBLOCK);

        // 复用预分配对象，初始化（init 内部已创建定时器并add）
        m_clients[connfd]->init(connfd, addr, m_epollfd,
                                m_trig_mode, m_doc_root,
                                &m_timer_list, &m_pool, false);  // 协程管理 epoll

        // 为每个连接生成协程，协程负责读→处理→写
        handle_http(connfd, m_clients[connfd], m_coro_sched);
    }
}

void WebServer::close_client(int fd)
{
    if (fd < 0 || fd >= MAX_FD || !m_clients[fd]) return;

    // 从定时器链表中移除
    util_timer *t = m_clients[fd]->get_timer();
    if (t) {
        m_timer_list.del_timer(t);
        if (t->user_data) {
            delete t->user_data;
            t->user_data = nullptr;
        }
        delete t;
    }

    // 回收复用（不 delete，不置 nullptr）
    m_clients[fd]->recycle();
}
