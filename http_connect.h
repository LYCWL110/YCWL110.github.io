#ifndef HTTP_CONNECT_H
#define HTTP_CONNECT_H

#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <cstdio>
#include <memory>

#include "timer.h"

class HttpPool;

enum TriggerMode { TRIG_LT = 0, TRIG_ET = 1 };

class http_connect {
public:
    // ---- 常量 ----
    static const int READ_BUF_SIZE  = 2048;
    static const int PATH_MAX_LEN   = 512;
    static const int TIMEOUT        = 15;

    // ---- 公开枚举 ----
    enum METHOD   { GET = 0, POST, HEAD, UNKNOWN };
    enum CHECK_STATE { CHECK_STATE_REQUESTLINE = 0, CHECK_STATE_HEADER, CHECK_STATE_CONTENT };
    enum LINE_STATUS  { LINE_OK = 0, LINE_BAD, LINE_OPEN };
    enum HTTP_CODE    { NO_REQUEST, GET_REQUEST, BAD_REQUEST, NO_RESOURCE,
                        FORBIDDEN_REQUEST, FILE_REQUEST, INTERNAL_ERROR };

    // ---- 构造/析构 ----
    http_connect();
    ~http_connect();

    // ---- 初始化 ----
    void init(int sockfd, const sockaddr_in &addr, int epollfd,
              TriggerMode trig_mode, const char *doc_root,
              sort_timer_list *timer_lst, HttpPool *pool,
              bool reg_epoll = true);  // 协程模式传 false

    // ---- 事件处理（主线程调用） ----
    bool handle_epollin();
    bool handle_epollout();

    // ---- 线程池回调 ----
    void process();
    void mark_ready_write();

    // ---- 任务标记（线程池 run() 分发用） ----
    int  improv;     // 0=Proactor(IO已完成), 1=Reactor(自行IO)
    int  m_state;    // 0=读任务, 1=写任务

    // ---- 访问器 ----
    int sockfd() const;
    void set_timer(util_timer *t);
    util_timer *get_timer() const;

    // 回收：完全重置对象以供复用（不释放内存）
    void recycle();
    bool in_use() const;

    // 协程模式：外部传入已读数据
    void copy_read_data(const char *data, ssize_t len);

private:
    void close_conn();

    // ---- 增量解析（实现细节，但需在头文件声明） ----
    LINE_STATUS parse_line();
    char *get_line();
    HTTP_CODE parse_request_line(char *text);
    HTTP_CODE parse_headers(char *text);
    HTTP_CODE parse_content(char *text);
    HTTP_CODE process_read();
    HTTP_CODE do_request();

    // ---- 响应构建 ----
    bool process_write(HTTP_CODE code);
    bool serve_file(const char *path);
    bool build_response(int status, const char *title, const char *body, size_t body_len);
    static const char *mime_type(const char *path);

    // Pimpl：隐藏所有数据成员
    struct Impl;
    std::unique_ptr<Impl> m;
};

#endif
