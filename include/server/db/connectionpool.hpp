#ifndef CONNECTION_POOL_HPP
#define CONNECTION_POOL_HPP

#include <mysql/mysql.h>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <string>
#include <iostream>

class ConnectionPool {
public:
    static ConnectionPool *instance() {
        static ConnectionPool pool;
        return &pool;
    }

    // 从池中获取一个连接
    // maxWaitMs: 最大等待毫秒数，0 表示不等待立即返回
    MYSQL *acquire(int maxWaitMs = 3000) {
        std::unique_lock<std::mutex> lock(mtx_);
        if (pool_.empty()) {
            if (maxWaitMs == 0) return nullptr;
            cv_.wait_for(lock, std::chrono::milliseconds(maxWaitMs),
                         [this]() { return !pool_.empty(); });
        }
        if (pool_.empty()) return nullptr;
        MYSQL *conn = pool_.front();
        pool_.pop();
        return conn;
    }

    // 归还连接到池中
    void release(MYSQL *conn) {
        if (conn == nullptr) return;
        std::lock_guard<std::mutex> lock(mtx_);
        pool_.push(conn);
        cv_.notify_one();
    }

    // 初始化连接池
    void init(const std::string &host, const std::string &user, const std::string &passwd,
              const std::string &db, int port = 3306, int poolSize = 8) {
        std::lock_guard<std::mutex> lock(mtx_);
        for (int i = 0; i < poolSize; i++) {
            MYSQL *conn = mysql_init(nullptr);
            if (conn == nullptr) {
                std::cerr << "ConnectionPool: mysql_init failed" << std::endl;
                continue;
            }
            // MySQL 8.0+ 默认启用 auto-reconnect，MYSQL_OPT_RECONNECT 已废弃
            mysql_options(conn, MYSQL_SET_CHARSET_NAME, "utf8mb4");

            MYSQL *p = mysql_real_connect(conn, host.c_str(), user.c_str(),
                                          passwd.c_str(), db.c_str(),
                                          port, nullptr, 0);
            if (p != nullptr) {
                pool_.push(p);
            } else {
                std::cerr << "ConnectionPool: connect failed: " << mysql_error(conn) << std::endl;
                mysql_close(conn);
            }
        }
        std::cout << "ConnectionPool initialized: " << pool_.size()
             << " connections ready" << std::endl;
    }

    size_t available() const {
        return pool_.size();
    }

private:
    ConnectionPool() = default;
    ~ConnectionPool() {
        std::lock_guard<std::mutex> lock(mtx_);
        while (!pool_.empty()) {
            MYSQL *conn = pool_.front();
            pool_.pop();
            mysql_close(conn);
        }
    }
    ConnectionPool(const ConnectionPool &) = delete;
    ConnectionPool &operator=(const ConnectionPool &) = delete;

    std::queue<MYSQL *> pool_;
    mutable std::mutex mtx_;
    std::condition_variable cv_;
};

#endif // CONNECTION_POOL_HPP
