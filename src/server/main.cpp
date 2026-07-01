#include "chatserver.hpp"
#include "chatservice.hpp"
#include "FixedThreadPool.hpp"
#include "connectionpool.hpp"
#include <iostream>
#include <signal.h>
#include <string.h>
#include <memory>
using namespace std;

// unique_ptr 管理线程池生命周期，避免裸指针指向栈变量
std::unique_ptr<pool::FixedThreadPool> g_pool;

void resetHandler(int)
{
    ChatService::instance()->reset();
    if (g_pool) g_pool->Stop();
    exit(0);
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        cerr << "command invalid! example: ./ChatServer 127.0.0.1 6000 [--no-pool]" << endl;
        exit(-1);
    }

    char *ip = argv[1];
    uint16_t port = atoi(argv[2]);

    // 解析可选参数：--no-pool 禁用业务线程池，业务直接在 IO 线程执行
    bool usePool = true;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--no-pool") == 0) {
            usePool = false;
        }
    }

    // 初始化 MySQL 连接池（根据是否用线程池调整大小）
    int poolSize = usePool ? 32 : 4;
    ConnectionPool::instance()->init("127.0.0.1", "root", "001003", "chat", 3306, poolSize);

    if (usePool)
    {
        g_pool = std::make_unique<pool::FixedThreadPool>(5000, thread::hardware_concurrency());
        ChatService::instance()->setThreadPool(g_pool.get());
        cout << ">>> Mode: WITH ThreadPool (size=" << thread::hardware_concurrency() << "), DB pool=" << poolSize << endl;

        signal(SIGINT, resetHandler);

        EventLoop loop;
        InetAddress addr(ip, port);
        ChatServer server(&loop, addr, "ChatServer");
        server.start();
        loop.loop();
    }
    else
    {
        cout << ">>> Mode: NO ThreadPool (IO threads only), DB pool=" << poolSize << endl;

        signal(SIGINT, resetHandler);

        EventLoop loop;
        InetAddress addr(ip, port);
        ChatServer server(&loop, addr, "ChatServer");
        server.start();
        loop.loop();
    }

    return 0;
}
