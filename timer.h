#ifndef TIMER_H
#define TIMER_H

#include <sys/socket.h>
#include <netinet/in.h>
#include <ctime>
#include <csignal>
#include <cstdio>

class util_timer;

// 每个连接的定时器数据
struct client_data {
    sockaddr_in address;
    int         sockfd;
    util_timer *timer;
};

// 定时器节点（双向链表）
class util_timer {
public:
    util_timer() : expire(0), cb_func(nullptr), user_data(nullptr), prev(nullptr), next(nullptr) {}

    time_t           expire;      // 绝对超时时间
    void           (*cb_func)(client_data *);
    client_data     *user_data;
    util_timer      *prev;
    util_timer      *next;
};

// 升序双向链表定时器容器
class sort_timer_list {
public:
    sort_timer_list() : head(nullptr), tail(nullptr) {}
    ~sort_timer_list();

    void add_timer(util_timer *timer);
    void adjust_timer(util_timer *timer);   // 延长超时
    void del_timer(util_timer *timer);
    void tick();                             // 心跳：清理超时连接

private:
    void add_timer(util_timer *timer, util_timer *lst_head);

    util_timer *head;
    util_timer *tail;
};

// 定时器回调：关闭超时连接
void timer_callback(client_data *data);

#endif
