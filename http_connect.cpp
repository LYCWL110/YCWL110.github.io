#include "http_connect.h"
#include "threadpool.h"
#include "logger.h"
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <strings.h>

// ============================================================
// Impl：所有实现细节 + 重试逻辑
// ============================================================

struct http_connect::Impl {
    int          sockfd;
    int          epollfd;
    TriggerMode  trig_mode;
    const char  *doc_root;
    sockaddr_in  address;
    HttpPool    *pool;
    util_timer  *timer;
    bool         in_use;

    // 读缓冲 + 三个解析位置变量
    char   read_buf[http_connect::READ_BUF_SIZE];
    long   read_idx;
    long   checked_idx;
    long   start_line;

    http_connect::CHECK_STATE check_state;

    http_connect::METHOD      method;
    char   path[http_connect::PATH_MAX_LEN];
    char   version[16];
    char  *host_ptr;
    long   content_length;
    bool   keep_alive;
    http_connect::HTTP_CODE   response_code;

    static const int WRITE_BUF_SIZE = 2048;
    char    write_buf[WRITE_BUF_SIZE];
    long    write_idx;
    ssize_t sent_bytes;

    char   *file_addr;
    size_t  file_size;
    struct iovec iv[2];
    int     iv_count;
    ssize_t bytes_to_send;
    ssize_t bytes_have_send;

    // 重试上限
    static const int MAX_RETRY = 128;

    void reset_state()
    {
        in_use          = false;
        file_addr       = nullptr;
        file_size       = 0;
        read_idx        = 0;
        checked_idx     = 0;
        start_line      = 0;
        write_idx       = 0;
        sent_bytes      = 0;
        bytes_to_send   = 0;
        bytes_have_send = 0;
        check_state     = http_connect::CHECK_STATE_REQUESTLINE;
        method          = http_connect::GET;
        content_length  = 0;
        keep_alive      = false;
        host_ptr        = nullptr;
        iv_count        = 0;
        path[0]         = '\0';
        version[0]      = '\0';
        memset(read_buf,  0, sizeof(read_buf));
        memset(write_buf, 0, sizeof(write_buf));
        memset(iv, 0, sizeof(iv));
    }

    // ET 重试读：循环直到 EAGAIN 或上限
    ssize_t retry_read()
    {
        ssize_t total = 0;
        for (int i = 0; i < MAX_RETRY && read_idx + total < (long)sizeof(read_buf) - 1; ++i) {
            ssize_t n = recv(sockfd, read_buf + read_idx + total,
                             sizeof(read_buf) - 1 - read_idx - total, 0);
            if (n > 0) total += n;
            else if (n == 0) return (total > 0) ? total : 0;
            else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) return total;
                return -1;
            }
        }
        return total;
    }

    // ET 重试写：循环直到 EAGAIN 或上限
    ssize_t retry_write()
    {
        ssize_t total = 0;
        for (int i = 0; i < MAX_RETRY && bytes_to_send > 0; ++i) {
            ssize_t n = writev(sockfd, iv, iv_count);
            if (n > 0) {
                total           += n;
                bytes_have_send += n;
                bytes_to_send   -= n;
                if (bytes_have_send >= (ssize_t)iv[0].iov_len) {
                    iv[0].iov_len = 0;
                    iv[1].iov_base = file_addr + (bytes_have_send - write_idx);
                    iv[1].iov_len  = bytes_to_send;
                } else {
                    iv[0].iov_base = write_buf + bytes_have_send;
                    iv[0].iov_len -= n;
                }
            } else if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) return total;
                return -1;
            }
        }
        return total;
    }

    static int set_nonblocking(int fd)
    {
        int flags = fcntl(fd, F_GETFL, 0);
        return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    void mod_epoll(uint32_t events)
    {
        epoll_event ev;
        ev.data.fd = sockfd;
        ev.events  = events | EPOLLONESHOT;
        epoll_ctl(epollfd, EPOLL_CTL_MOD, sockfd, &ev);
    }

    static void add_epoll(int epfd, int fd, uint32_t events, bool oneshot)
    {
        epoll_event ev;
        ev.data.fd = fd;
        ev.events  = events | (oneshot ? EPOLLONESHOT : 0);
        epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev);
    }
};

// ============================================================
// 构造 / 析构
// ============================================================

http_connect::http_connect()
    : improv(0), m_state(0), m(new Impl())
{
    m->sockfd    = -1;
    m->epollfd   = -1;
    m->trig_mode = TRIG_ET;
    m->doc_root  = nullptr;
    m->pool      = nullptr;
    m->timer     = nullptr;
    m->address   = {};
    m->reset_state();
}

http_connect::~http_connect() { close_conn(); }

int http_connect::sockfd() const            { return m->sockfd; }
void http_connect::set_timer(util_timer *t)  { m->timer = t; }
util_timer *http_connect::get_timer() const  { return m->timer; }

// ============================================================
// 初始化
// ============================================================

void http_connect::init(int sockfd, const sockaddr_in &addr, int epollfd,
                        TriggerMode trig_mode, const char *doc_root,
                        sort_timer_list *timer_lst, HttpPool *pool,
                        bool reg_epoll)
{
    m->reset_state();
    m->sockfd    = sockfd;
    m->address   = addr;
    m->epollfd   = epollfd;
    m->trig_mode = trig_mode;
    m->doc_root  = doc_root;
    m->pool      = pool;
    m->in_use    = true;

    Impl::set_nonblocking(m->sockfd);

    m->timer = new util_timer();
    m->timer->user_data         = new client_data();
    m->timer->user_data->sockfd  = m->sockfd;
    m->timer->user_data->address = m->address;
    m->timer->user_data->timer   = m->timer;
    m->timer->cb_func = timer_callback;
    m->timer->expire  = time(nullptr) + TIMEOUT;
    timer_lst->add_timer(m->timer);

    // 协程模式不由主 epoll 管理 fd
    if (reg_epoll) {
        uint32_t events = EPOLLIN | EPOLLRDHUP;
        if (m->trig_mode == TRIG_ET) events |= EPOLLET;
        Impl::add_epoll(m->epollfd, m->sockfd, events, true);
    }
}

// ============================================================
// 事件处理
// ============================================================

bool http_connect::handle_epollin()
{
    m->read_idx = 0;
    ssize_t n = (m->trig_mode == TRIG_ET)
        ? m->retry_read()
        : recv(m->sockfd, m->read_buf, READ_BUF_SIZE - 1, 0);

    if (n <= 0) return false;
    m->read_idx = n;
    m->read_buf[n] = '\0';

    if (!strstr(m->read_buf, "\r\n\r\n")) {
        if (m->read_idx >= READ_BUF_SIZE - 1) return false;
        m->mod_epoll(EPOLLIN | EPOLLRDHUP |
                     (m->trig_mode == TRIG_ET ? EPOLLET : 0));
        return true;
    }

    improv  = 0;
    m_state = 0;
    if (m->pool) {
        m->pool->push(this);    // 阻塞，队列满时内部重试等待
    } else {
        process();
        mark_ready_write();
    }
    return true;
}

bool http_connect::handle_epollout()
{
    if (m->bytes_to_send > 0) {
        ssize_t sent;
        if (m->trig_mode == TRIG_ET) {
            sent = m->retry_write();
        } else {
            sent = writev(m->sockfd, m->iv, m->iv_count);
            if (sent > 0) {
                m->bytes_have_send += sent;
                m->bytes_to_send   -= sent;
                // 调整 iovec（LT 模式可能多次进入）
                if (m->bytes_have_send >= (ssize_t)m->iv[0].iov_len) {
                    m->iv[0].iov_len = 0;
                    m->iv[1].iov_base = m->file_addr + (m->bytes_have_send - m->write_idx);
                    m->iv[1].iov_len  = m->bytes_to_send;
                } else {
                    m->iv[0].iov_base = m->write_buf + m->bytes_have_send;
                    m->iv[0].iov_len -= sent;
                }
            }
        }
        if (sent <= 0) return false;

        if (m->bytes_to_send > 0) {
            m->mod_epoll(EPOLLOUT | EPOLLRDHUP |
                         (m->trig_mode == TRIG_ET ? EPOLLET : 0));
            return true;
        }
    }

    if (m->keep_alive) {
        m->reset_state();
        m->mod_epoll(EPOLLIN | EPOLLRDHUP |
                     (m->trig_mode == TRIG_ET ? EPOLLET : 0));
        return true;
    }
    return false;
}

// ============================================================
// 线程池回调
// ============================================================

void http_connect::process()
{
    m->response_code = process_read();
    if (m->response_code == NO_REQUEST)
        m->response_code = BAD_REQUEST;

    process_write(m->response_code);

    {
        const char *result; int status;
        switch (m->response_code) {
        case FILE_REQUEST:       status = 200; result = "OK";             break;
        case BAD_REQUEST:        status = 400; result = "BadRequest";     break;
        case NO_RESOURCE:        status = 404; result = "NotFound";       break;
        case FORBIDDEN_REQUEST:  status = 403; result = "Forbidden";      break;
        case INTERNAL_ERROR:     status = 500; result = "InternalError";  break;
        default:                 status = 500; result = "Unknown";        break;
        }
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &m->address.sin_addr, ip, sizeof(ip));
        Logger::instance()->log(ip, status, result, m->path);
    }
}

void http_connect::mark_ready_write()
{
    m->mod_epoll(EPOLLOUT | EPOLLRDHUP |
                 (m->trig_mode == TRIG_ET ? EPOLLET : 0));
}

void http_connect::recycle()
{
    if (m->sockfd != -1) {
        epoll_ctl(m->epollfd, EPOLL_CTL_DEL, m->sockfd, nullptr);
        close(m->sockfd);
    }
    if (m->file_addr && m->file_addr != MAP_FAILED) {
        munmap(m->file_addr, m->file_size);
    }
    m->timer     = nullptr;
    m->sockfd    = -1;
    improv       = 0;
    m_state      = 0;
    m->reset_state();
}

bool http_connect::in_use() const { return m->in_use; }

void http_connect::copy_read_data(const char *data, ssize_t len)
{
    if (len > 0 && len < (ssize_t)sizeof(m->read_buf)) {
        memcpy(m->read_buf, data, len);
        m->read_idx = len;
        m->read_buf[len] = '\0';
    }
}

// ============================================================
// 增量解析（透过 m-> 访问缓冲区和状态）
// ============================================================

http_connect::LINE_STATUS http_connect::parse_line()
{
    char temp;
    for (; m->checked_idx < m->read_idx; ++m->checked_idx) {
        temp = m->read_buf[m->checked_idx];
        if (temp == '\r') {
            if (m->checked_idx + 1 == m->read_idx) return LINE_OPEN;
            if (m->read_buf[m->checked_idx + 1] == '\n') {
                m->read_buf[m->checked_idx++] = '\0';
                m->read_buf[m->checked_idx++] = '\0';
                return LINE_OK;
            }
            return LINE_BAD;
        }
        if (temp == '\n') {
            if (m->checked_idx > 0 && m->read_buf[m->checked_idx - 1] == '\r') {
                m->read_buf[m->checked_idx - 1] = '\0';
                m->read_buf[m->checked_idx++]   = '\0';
                return LINE_OK;
            }
            return LINE_BAD;
        }
    }
    return LINE_OPEN;
}

char *http_connect::get_line() { return m->read_buf + m->start_line; }

http_connect::HTTP_CODE http_connect::parse_request_line(char *text)
{
    char *p = strpbrk(text, " \t");
    if (!p) return BAD_REQUEST;
    *p++ = '\0';
    if (strcasecmp(text, "GET") == 0)      m->method = GET;
    else if (strcasecmp(text, "POST") == 0) m->method = POST;
    else return BAD_REQUEST;

    p += strspn(p, " \t");
    char *url = p;
    p = strpbrk(p, " \t");
    if (!p) return BAD_REQUEST;
    *p++ = '\0';

    if (strncasecmp(url, "http://", 7) == 0) {
        url += 7; url = strchr(url, '/');
        if (!url) return BAD_REQUEST;
    }
    if (!url || url[0] != '/') return BAD_REQUEST;
    if (strlen(url) == 1) strncat(url, "index.html", PATH_MAX_LEN - 2);
    strncpy(m->path, url, PATH_MAX_LEN - 1);
    p += strspn(p, " \t");
    strncpy(m->version, p, 15);
    m->check_state = CHECK_STATE_HEADER;
    return NO_REQUEST;
}

http_connect::HTTP_CODE http_connect::parse_headers(char *text)
{
    if (text[0] == '\0') {
        if (m->content_length != 0) { m->check_state = CHECK_STATE_CONTENT; return NO_REQUEST; }
        return GET_REQUEST;
    }
    if (strncasecmp(text, "Connection:", 11) == 0) {
        text += 11; text += strspn(text, " \t");
        if (strcasecmp(text, "keep-alive") == 0) m->keep_alive = true;
    } else if (strncasecmp(text, "Content-Length:", 15) == 0) {
        text += 15; text += strspn(text, " \t");
        m->content_length = atol(text);
    } else if (strncasecmp(text, "Host:", 5) == 0) {
        text += 5; text += strspn(text, " \t");
        m->host_ptr = text;
    }
    return NO_REQUEST;
}

http_connect::HTTP_CODE http_connect::parse_content(char *text)
{
    if (m->read_idx >= (m->content_length + m->checked_idx)) {
        text[m->content_length] = '\0';
        return GET_REQUEST;
    }
    return NO_REQUEST;
}

http_connect::HTTP_CODE http_connect::process_read()
{
    LINE_STATUS line_status = LINE_OK;
    HTTP_CODE   ret = NO_REQUEST;
    char *text = nullptr;
    m->checked_idx = 0;
    m->start_line  = 0;
    m->check_state = CHECK_STATE_REQUESTLINE;
    m->host_ptr    = nullptr;

    while ((m->check_state == CHECK_STATE_CONTENT && line_status == LINE_OK)
           || (line_status = parse_line()) == LINE_OK)
    {
        text = get_line();
        m->start_line = m->checked_idx;
        switch (m->check_state) {
        case CHECK_STATE_REQUESTLINE:
            ret = parse_request_line(text);
            if (ret == BAD_REQUEST) return BAD_REQUEST;
            break;
        case CHECK_STATE_HEADER:
            ret = parse_headers(text);
            if (ret == BAD_REQUEST) return BAD_REQUEST;
            if (ret == GET_REQUEST) return do_request();
            break;
        case CHECK_STATE_CONTENT:
            ret = parse_content(text);
            if (ret == GET_REQUEST) return do_request();
            line_status = LINE_OPEN;
            break;
        default: return INTERNAL_ERROR;
        }
    }
    return NO_REQUEST;
}

http_connect::HTTP_CODE http_connect::do_request()
{
    char full_path[PATH_MAX_LEN + 256];
    snprintf(full_path, sizeof(full_path), "%s%s", m->doc_root, m->path);

    struct stat st;
    if (stat(full_path, &st) < 0) return NO_RESOURCE;
    if (!(st.st_mode & S_IROTH)) return FORBIDDEN_REQUEST;

    if (S_ISDIR(st.st_mode)) {
        size_t len = strlen(full_path);
        snprintf(full_path + len, sizeof(full_path) - len,
                 full_path[len-1] == '/' ? "index.html" : "/index.html");
        if (stat(full_path, &st) < 0) return NO_RESOURCE;
        if (!(st.st_mode & S_IROTH)) return FORBIDDEN_REQUEST;
    }

    int fd = open(full_path, O_RDONLY);
    if (fd < 0) return FORBIDDEN_REQUEST;

    m->file_addr = (char *)mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m->file_addr == MAP_FAILED) {
        m->file_addr = (char *)mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    }
    close(fd);
    if (m->file_addr == MAP_FAILED) return INTERNAL_ERROR;
    m->file_size = st.st_size;
    return FILE_REQUEST;
}

// ============================================================
// 响应
// ============================================================

bool http_connect::process_write(HTTP_CODE code)
{
    switch (code) {
    case INTERNAL_ERROR:     return build_response(500, "Internal Error", "Internal Server Error", 21);
    case BAD_REQUEST:        return build_response(400, "Bad Request", "Bad Request", 11);
    case NO_RESOURCE:        return build_response(404, "Not Found", "Not Found", 9);
    case FORBIDDEN_REQUEST:  return build_response(403, "Forbidden", "Forbidden", 9);
    case FILE_REQUEST:       return serve_file(m->path);
    default: return false;
    }
}

bool http_connect::serve_file(const char *)
{
    const char *mime = mime_type(m->path);
    m->write_idx = snprintf(m->write_buf, Impl::WRITE_BUF_SIZE,
        "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
        "Connection: %s\r\nServer: mini-http\r\n\r\n",
        mime, m->file_size, m->keep_alive ? "keep-alive" : "close");

    m->iv[0].iov_base = m->write_buf;
    m->iv[0].iov_len  = m->write_idx;
    m->iv[1].iov_base = m->file_addr;
    m->iv[1].iov_len  = m->file_size;
    m->iv_count        = 2;
    m->bytes_to_send   = m->write_idx + m->file_size;
    m->bytes_have_send = 0;
    return true;
}

bool http_connect::build_response(int status, const char *title,
                                  const char *body, size_t body_len)
{
    m->write_idx = snprintf(m->write_buf, Impl::WRITE_BUF_SIZE,
        "HTTP/1.1 %d %s\r\nContent-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %zu\r\nConnection: close\r\nServer: mini-http\r\n\r\n",
        status, title, body_len);
    memcpy(m->write_buf + m->write_idx, body, body_len);
    m->write_idx += body_len;
    m->iv[0].iov_base = m->write_buf;
    m->iv[0].iov_len  = m->write_idx;
    m->iv[1].iov_base = nullptr;
    m->iv[1].iov_len  = 0;
    m->iv_count        = 1;
    m->bytes_to_send   = m->write_idx;
    m->bytes_have_send = 0;
    m->file_addr  = nullptr;
    m->file_size  = 0;
    m->keep_alive = false;
    return true;
}

const char *http_connect::mime_type(const char *path)
{
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (!strcasecmp(ext, ".html") || !strcasecmp(ext, ".htm")) return "text/html; charset=utf-8";
    if (!strcasecmp(ext, ".css"))   return "text/css; charset=utf-8";
    if (!strcasecmp(ext, ".js"))    return "application/javascript; charset=utf-8";
    if (!strcasecmp(ext, ".json"))  return "application/json";
    if (!strcasecmp(ext, ".xml"))   return "application/xml";
    if (!strcasecmp(ext, ".png"))   return "image/png";
    if (!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")) return "image/jpeg";
    if (!strcasecmp(ext, ".gif"))   return "image/gif";
    if (!strcasecmp(ext, ".ico"))   return "image/x-icon";
    if (!strcasecmp(ext, ".svg"))   return "image/svg+xml";
    if (!strcasecmp(ext, ".mp4"))   return "video/mp4";
    if (!strcasecmp(ext, ".pdf"))   return "application/pdf";
    if (!strcasecmp(ext, ".txt"))   return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

void http_connect::close_conn()
{
    if (m->sockfd != -1) {
        epoll_ctl(m->epollfd, EPOLL_CTL_DEL, m->sockfd, nullptr);
        close(m->sockfd);
        m->sockfd = -1;
    }
    if (m->file_addr && m->file_addr != MAP_FAILED) {
        munmap(m->file_addr, m->file_size);
        m->file_addr = nullptr;
    }
    m->timer = nullptr;
}
