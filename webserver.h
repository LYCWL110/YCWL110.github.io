#ifndef WEBSERVER_H
#define WEBSERVER_H

#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cerrno>

#include "http_connect.h"
#include "timer.h"
#include "threadpool.h"
#include "coro.h"

class WebServer {
public:
    static const int MAX_FD      = 65536;
    static const int MAX_EVENTS  = 10000;
    static const int TIMESLOT    = 5;

    WebServer();
    ~WebServer();

    bool init(int port, TriggerMode trig_mode, const char *doc_root);
    void run();
    sort_timer_list *timer_list() { return &m_timer_list; }

private:
    bool create_listen_socket(int port, TriggerMode trig_mode);
    void accept_connections();
    void close_client(int fd);

    static void sig_handler(int sig);
    void setup_signal(int sig);
    void timer_tick();

    int             m_listenfd;
    int             m_epollfd;
    int             m_pipefd[2];
    static int      s_pipefd[2];
    TriggerMode     m_trig_mode;
    const char     *m_doc_root;

    http_connect   *m_clients[MAX_FD];
    client_data    *m_timer_data[MAX_FD];
    epoll_event     m_events[MAX_EVENTS];
    sort_timer_list m_timer_list;
    HttpPool        m_pool;
    CoroScheduler  *m_coro_sched;  // 指针：init 中创建
    bool            m_running;
};

#endif
