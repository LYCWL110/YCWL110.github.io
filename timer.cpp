#include "timer.h"
#include <unistd.h>
#include <cstdlib>

sort_timer_list::~sort_timer_list()
{
    util_timer *tmp = head;
    while (tmp) {
        head = tmp->next;
        delete tmp;
        tmp = head;
    }
}

void sort_timer_list::add_timer(util_timer *timer)
{
    if (!timer) return;
    if (!head) {
        head = tail = timer;
        return;
    }
    // 按 expire 升序插入
    if (timer->expire < head->expire) {
        timer->next = head;
        head->prev = timer;
        head = timer;
        return;
    }
    add_timer(timer, head);
}

void sort_timer_list::add_timer(util_timer *timer, util_timer *lst_head)
{
    util_timer *prev = lst_head;
    util_timer *tmp  = prev->next;
    while (tmp) {
        if (timer->expire < tmp->expire) {
            prev->next = timer;
            timer->prev = prev;
            timer->next = tmp;
            tmp->prev = timer;
            return;
        }
        prev = tmp;
        tmp = tmp->next;
    }
    // 插入尾部
    prev->next = timer;
    timer->prev = prev;
    timer->next = nullptr;
    tail = timer;
}

void sort_timer_list::adjust_timer(util_timer *timer)
{
    if (!timer) return;
    // 从链表中取出，以新 expire 重新插入
    if (timer->next)
        timer->next->prev = timer->prev;
    if (timer->prev)
        timer->prev->next = timer->next;
    if (timer == head) {
        head = timer->next;
        if (head) head->prev = nullptr;
    }
    if (timer == tail)
        tail = timer->prev;

    timer->prev = timer->next = nullptr;
    add_timer(timer);
}

void sort_timer_list::del_timer(util_timer *timer)
{
    if (!timer) return;
    // 只有一个节点
    if (timer == head && timer == tail) {
        head = tail = nullptr;
    } else if (timer == head) {
        head = head->next;
        if (head) head->prev = nullptr;
    } else if (timer == tail) {
        tail = tail->prev;
        if (tail) tail->next = nullptr;
    } else {
        timer->prev->next = timer->next;
        timer->next->prev = timer->prev;
    }
}

void sort_timer_list::tick()
{
    if (!head) return;
    time_t cur = time(nullptr);

    while (head && head->expire <= cur) {
        // 超时，触发回调
        util_timer *tmp = head;
        head = head->next;
        if (head) head->prev = nullptr;
        if (tmp->cb_func)
            tmp->cb_func(tmp->user_data);
        delete tmp;
    }
    if (!head) tail = nullptr;
}

void timer_callback(client_data *data)
{
    if (!data) return;
    // 关闭超时连接，epoll 会自动清理
    shutdown(data->sockfd, SHUT_RDWR);
}
