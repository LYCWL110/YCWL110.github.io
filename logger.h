#ifndef LOGGER_H
#define LOGGER_H

#include <cstdio>
#include <ctime>
#include <cstdarg>
#include <string>
#include <mutex>

// 线程安全的访问日志：记录每个请求的 IP / 时间 / 状态码 / 路径
class Logger {
public:
    static Logger *instance();

    bool init(const char *filepath);

    void log(const char *ip, int status, const char *result, const char *path);
    void info(const char *fmt, ...);
    void close();

private:
    Logger();
    ~Logger();

    FILE        *m_fp;
    char         m_buf[512];
    std::mutex   m_mutex;       // 保护日志写入

    void write_timestamp();
};

#endif
