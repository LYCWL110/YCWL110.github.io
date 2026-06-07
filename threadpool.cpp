#include "threadpool.h"
#include "http_connect.h"

// CRTP 回调：线程池 worker 调用
// 根据 improv 标记执行不同任务路径
void HttpPool::run(http_connect *conn)
{
    if (!conn) return;

    // ============================
    // 任务分发：根据 improv 选择路径
    // ============================

    if (conn->improv == 0) {
        // --- Proactor 路径：IO 已完成，直接业务 ---
        conn->process();
        conn->mark_ready_write();
    }
    else {
        // --- Reactor 路径：自行完成 IO + 业务 ---
        if (conn->m_state == 0) {
            // 读任务：先 read，再 process，再 write
            if (conn->handle_epollin()) {
                // handle_epollin 内部已完成 read+process
            } else {
                // IO 失败，标记为需关闭
                conn->improv = -1;
                return;
            }
        }
        else {
            // 写任务：发送响应
            conn->handle_epollout();
        }
    }
}
