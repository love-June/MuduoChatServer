# 集群聊天服务器

基于 C++ Muduo 网络库实现的**高并发、可集群部署**的聊天服务器，支持用户注册登录、一对一聊天、好友管理、群组管理、离线消息、跨服务器消息转发等完整功能。

---

## 运行效果

> **建议在此处放一张终端截图**：左半边是服务端启动日志（Redis 连接成功 + MySQL 连接池就绪 + 端口监听），右半边是客户端登录后的主菜单，展示好友列表、群组列表和命令提示。

```
# 服务端启动示例
$ ./ChatServer 127.0.0.1 8000
connect redis-server success!
>>> Mode: WITH ThreadPool (size=16), DB pool=32
ChatServer started at 127.0.0.1:8000

# 客户端登录示例
$ ./ChatClient 127.0.0.1 8000
========================
1. login
2. register
3. quit
========================
choice:1
userid:1
userpassword:123456
======================login user======================
current login user => id:1 name:alice
----------------------friend list---------------------
2 bob online
----------------------group list----------------------
1 C++学习群 一起学C++
======================================================
show command list >>>
help : 显示所有支持的命令，格式help
chat : 一对一聊天，格式chat:friendid:message
addfriend : 添加好友，格式addfriend:friendid
creategroup : 创建群组，格式creategroup:groupname:groupdesc
addgroup : 加入群组，格式addgroup:groupid
groupchat : 群聊，格式groupchat:groupid:message
loginout : 注销，格式loginout
```

---

## 目录结构

```
├── autobuild.sh                 # 一键编译脚本
├── CMakeLists.txt               # 顶层 CMake 配置
├── Dockerfile                   # Docker 部署文件
├── include/
│   ├── public.hpp               # 公共定义（消息类型枚举等）
│   ├── protocol.hpp             # 长度前缀帧协议（发送/接收工具函数）
│   └── server/
│       ├── chatserver.hpp       # 聊天服务器（Muduo TcpServer）
│       ├── chatservice.hpp      # 业务逻辑层（消息分发 + 用户管理）
│       ├── db/
│       │   ├── db.h             # MySQL 数据库操作类
│       │   └── connectionpool.hpp  # MySQL 连接池
│       ├── model/
│       │   ├── user.hpp         # 用户实体
│       │   ├── usermodel.hpp    # 用户数据访问层
│       │   ├── friendmodel.hpp  # 好友关系 DAO
│       │   ├── group.hpp        # 群组实体
│       │   ├── groupuser.hpp    # 群组成员实体
│       │   ├── groupmodel.hpp   # 群组 DAO
│       │   └── offlinemessagemodel.hpp  # 离线消息 DAO
│       ├── redis/
│       │   └── redis.hpp        # Redis 发布订阅 + 缓存
│       └── threadpool/
│           ├── FixedThreadPool.hpp  # 固定线程池（业务异步执行）
│           └── syncQueue_2.hpp      # 线程安全队列
├── src/
│   ├── CMakeLists.txt
│   ├── client/
│   │   ├── CMakeLists.txt
│   │   └── main.cpp             # 客户端主程序
│   └── server/
│       ├── CMakeLists.txt
│       ├── main.cpp             # 服务端入口
│       ├── chatserver.cpp       # 服务端网络层实现
│       ├── chatservice.cpp      # 业务逻辑实现
│       ├── db/
│       │   └── db.cpp           # MySQL 操作实现
│       ├── model/
│       │   ├── friendmodel.cpp
│       │   ├── groupmodel.cpp
│       │   ├── offlinemessagemodel.cpp
│       │   └── usermodel.cpp
│       └── redis/
│           └── redis.cpp        # Redis 操作实现
├── example/
│   ├── bench_main.cpp           # 压力测试主程序
│   ├── conn_bench.cpp           # 连接压测
│   └── bench_worker.hpp         # 压测工具
├── thirdparty/
│   └── json.hpp                 # nlohmann/json (header-only)
├── run_chat_test.sh             # 聊天功能测试
├── run_bench.sh                 # 快速压测
├── run_bench_full.sh            # 完整压测矩阵
├── soak_test.sh                 # 长时间浸泡测试
├── BENCHMARK_DATA.md            # 压测详细报告
├── DATABASE_SCHEMA.md           # 数据库表结构文档
├── LEARN_GUIDE.md               # 学习指南
└── RESUME.md                    # 简历要点
```

> `bin/`、`build/`、`build_wsl/` 是编译产物目录，由 `.gitignore` 忽略，不纳入版本控制。

---

## 技术栈

| 类别 | 技术 |
|------|------|
| 语言 | C++14 |
| 网络库 | Muduo (Reactor 模式) |
| 数据库 | MySQL 8.0+ (InnoDB) |
| 缓存/消息队列 | Redis (发布订阅 + Cache-Aside) |
| 序列化 | nlohmann/json |
| 构建 | CMake >= 3.5 |
| 线程池 | 自研 FixedThreadPool（固定线程数 + 同步队列） |
| 设计模式 | 单例模式、观察者模式、连接池模式 |

---

## 功能列表

- [x] 用户注册 / 登录 / 退出
- [x] 一对一聊天（实时 + 离线消息）
- [x] 好友添加 / 查询
- [x] 创建群组 / 加入群组
- [x] 群组聊天
- [x] 离线消息存储与推送
- [x] 多服务器集群部署（Redis Pub/Sub 跨服务器转发）
- [x] 服务器异常下线自动处理
- [x] 长度前缀帧协议（解决 TCP 粘包/半包）
- [x] MySQL 连接池
- [x] 业务线程池（可关闭，`--no-pool`）
- [x] 压力测试 + 浸泡测试
- [x] Docker 部署

---

## 快速开始

### 1. 环境要求

| 依赖 | 版本要求 | 说明 |
|------|---------|------|
| GCC | >= 7.0 (支持 C++14) | 或 Clang >= 5.0 |
| CMake | >= 3.5 | 构建工具 |
| Muduo | 本地编译安装 | 参见下方安装步骤 |
| MySQL | >= 8.0 | 数据持久化 |
| Redis | >= 5.0 | 发布订阅 + 缓存 |
| hiredis | >= 0.14 | Redis C 客户端库 |
| OpenSSL | 任意版本 | libssl + libcrypto |

### 2. 安装 Muduo

```bash
# 克隆并编译 Muduo（C++11 版本）
git clone https://github.com/chenshuo/muduo.git
cd muduo
./build.sh release
./build.sh install
# 默认安装到 ~/release-install-cpp11/
```

### 3. 安装 Redis + hiredis

```bash
# Redis Server
sudo apt install redis-server
sudo systemctl start redis

# hiredis
sudo apt install libhiredis-dev
```

### 4. 安装 MySQL

```bash
sudo apt install mysql-server libmysqlclient-dev
sudo systemctl start mysql
```

### 5. 初始化数据库

```bash
# 登录 MySQL，执行建库建表
sudo mysql < sql/init.sql
```

> 完整 SQL 见 [DATABASE_SCHEMA.md](./DATABASE_SCHEMA.md)，包含所有 5 张表的建表语句。

### 6. 编译项目

```bash
chmod +x autobuild.sh
./autobuild.sh
```

编译产物在 `bin/` 目录下：
- `bin/ChatServer` — 服务端
- `bin/ChatClient` — 客户端

### 7. 启动服务

```bash
# 启动服务端（默认开启业务线程池）
./bin/ChatServer 127.0.0.1 8000

# 集群部署：在不同终端开多个端口
./bin/ChatServer 127.0.0.1 8001
./bin/ChatServer 127.0.0.1 8002

# 关闭业务线程池（IO 线程直接执行业务逻辑）
./bin/ChatServer 127.0.0.1 8000 --no-pool
```

### 8. 启动客户端

```bash
# 连接到指定服务器
./bin/ChatClient 127.0.0.1 8000
```

### 9. 客户端命令

登录后支持以下命令：

| 命令 | 格式 | 说明 |
|------|------|------|
| `help` | `help` | 显示所有命令 |
| `chat` | `chat:friendid:消息` | 一对一聊天 |
| `addfriend` | `addfriend:friendid` | 添加好友 |
| `creategroup` | `creategroup:群名:描述` | 创建群组 |
| `addgroup` | `addgroup:groupid` | 加入群组 |
| `groupchat` | `groupchat:groupid:消息` | 群聊 |
| `loginout` | `loginout` | 退出登录 |

---

## 配置说明

当前数据库和 Redis 连接信息**硬编码在源码中**，如需修改：

| 配置项 | 文件位置 | 默认值 |
|--------|---------|--------|
| MySQL host | `src/server/db/db.cpp` | `127.0.0.1` |
| MySQL port | `src/server/db/db.cpp` | `3306` |
| MySQL user | `src/server/db/db.cpp` | `root` |
| MySQL password | 环境变量 `MYSQL_PASSWORD` 或默认值 | `001003` |
| MySQL database | `src/server/db/db.cpp` | `chat` |
| Redis host | `src/server/redis/redis.cpp` | `127.0.0.1` |
| Redis port | `src/server/redis/redis.cpp` | `6379` |
| 连接池大小 | `src/server/main.cpp` | 32 (with pool) / 4 (no pool) |

> **密码安全**：MySQL 密码支持通过环境变量 `MYSQL_PASSWORD` 设置，避免敏感信息提交到代码仓库。

---

## 架构概述

```
┌─────────────────────────────────────────────────────┐
│                     ChatClient                       │
│  (main 线程发送 + 子线程接收, JSON 长度前缀帧协议)      │
└──────────────┬──────────────────────────────────────┘
               │  TCP
┌──────────────▼──────────────────────────────────────┐
│                    ChatServer                        │
│  Muduo TcpServer (Reactor + 多事件循环)               │
│  ├── 连接回调: on_connection()                        │
│  └── 消息回调: on_message() → ChatService 分发         │
└──────────────┬──────────────────────────────────────┘
               │
┌──────────────▼──────────────────────────────────────┐
│                   ChatService                        │
│  消息 ID → Handler 映射表                             │
│  用户连接映射: userid ↔ TcpConnection                  │
│  ┌─────────────────────────────────────────────┐     │
│  │        FixedThreadPool (业务线程池)          │     │
│  │  dispatch() 投递业务逻辑，避免阻塞 IO 线程     │     │
│  └─────────────────────────────────────────────┘     │
└──────┬──────────────────────┬───────────────────────┘
       │                      │
┌──────▼──────┐     ┌────────▼────────┐
│    MySQL    │     │     Redis       │
│  UserModel  │     │  Pub/Sub 跨服务器│
│ FriendModel │     │  Cache-Aside 缓存│
│ GroupModel  │     │  离线消息缓存     │
│ OfflineMsg  │     └────────────────┘
│ 连接池(单例) │
└─────────────┘
```

---

## 压力测试

```bash
# 快速压测（4 配置对比）
./run_bench.sh

# 完整压测矩阵（约 4 分钟）
./run_bench_full.sh

# 长时间浸泡（30 分钟 × 2 轮）
./soak_test.sh
```

详细压测数据见 [BENCHMARK_DATA.md](./BENCHMARK_DATA.md)。

---

## Docker 部署

```bash
# 构建镜像
docker build -t chat-server .

# 运行容器
docker run -d --name chat \
  --network host \
  -e MYSQL_PASSWORD=your_pwd \
  chat-server
```

---

## 相关文档

| 文档 | 说明 |
|------|------|
| [DATABASE_SCHEMA.md](./DATABASE_SCHEMA.md) | 数据库表结构 + 建表 SQL |
| [BENCHMARK_DATA.md](./BENCHMARK_DATA.md) | 压测数据报告 |
| [LEARN_GUIDE.md](./LEARN_GUIDE.md) | 学习指南 |
| [RESUME.md](./RESUME.md) | 简历要点 |
| [单例模式与核心概念Q&A.md](./单例模式与核心概念Q%26A.md) | 设计模式面试 Q&A |
