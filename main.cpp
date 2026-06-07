#include <cstdio>
#include <cstdlib>
#include <getopt.h>
#include "webserver.h"
#include "logger.h"

static void usage(const char *prog)
{
    printf("Usage: %s [-p port] [-m mode] [-d doc_root] [-l log_path]\n", prog);
    printf("  -p port     监听端口 (默认 9006)\n");
    printf("  -m mode     触发模式: 0=LT, 1=ET (默认 1=ET)\n");
    printf("  -d doc_root 静态文件根目录 (默认 ../blog/blog/public)\n");
    printf("  -l log_path 访问日志路径 (默认 ../access.log)\n");
}

int main(int argc, char *argv[])
{
    int port = 9006;
    TriggerMode mode = TRIG_ET;
    const char *doc_root = "../blog/blog/public";
    const char *log_path = "../access.log";

    int opt;
    while ((opt = getopt(argc, argv, "p:m:d:l:h")) != -1) {
        switch (opt) {
        case 'p': port = atoi(optarg); break;
        case 'm': mode = (atoi(optarg) == 0) ? TRIG_LT : TRIG_ET; break;
        case 'd': doc_root = optarg; break;
        case 'l': log_path = optarg; break;
        case 'h': usage(argv[0]); return 0;
        default:  usage(argv[0]); return 1;
        }
    }

    // 初始化访问日志
    if (!Logger::instance()->init(log_path)) {
        fprintf(stderr, "Failed to open log file: %s\n", log_path);
        return 1;
    }

    WebServer server;
    if (!server.init(port, mode, doc_root)) {
        fprintf(stderr, "Failed to init server\n");
        return 1;
    }

    server.run();

    Logger::instance()->close();
    return 0;
}
