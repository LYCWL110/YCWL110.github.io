#include "logger.h"
#include <cstring>
#include <sys/time.h>

Logger *Logger::instance()
{
    static Logger inst;
    return &inst;
}

Logger::Logger() : m_fp(nullptr) { memset(m_buf, 0, sizeof(m_buf)); }

Logger::~Logger() { close(); }

bool Logger::init(const char *filepath)
{
    m_fp = fopen(filepath, "a");
    if (!m_fp) return false;

    info("--- Logger started ---");
    return true;
}

void Logger::close()
{
    if (m_fp) {
        info("--- Logger stopped ---");
        std::lock_guard<std::mutex> lock(m_mutex);
        fclose(m_fp);
        m_fp = nullptr;
    }
}

void Logger::write_timestamp()
{
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    struct tm *t = localtime(&tv.tv_sec);

    int offset = snprintf(m_buf, sizeof(m_buf),
        "[%04d-%02d-%02d %02d:%02d:%02d.%03ld]",
        t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
        t->tm_hour, t->tm_min, t->tm_sec,
        tv.tv_usec / 1000);
    fwrite(m_buf, 1, offset, m_fp);
}

void Logger::log(const char *ip, int status, const char *result, const char *path)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_fp) return;
    write_timestamp();
    fprintf(m_fp, " %-15s %3d %-12s \"%s\"\n", ip, status, result, path);
    fflush(m_fp);
}

void Logger::info(const char *fmt, ...)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_fp) return;
    write_timestamp();
    fputs(" ", m_fp);

    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(m_buf, sizeof(m_buf), fmt, args);
    va_end(args);
    fwrite(m_buf, 1, n, m_fp);
    fputc('\n', m_fp);
    fflush(m_fp);
}
