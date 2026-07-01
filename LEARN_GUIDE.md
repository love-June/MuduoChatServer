# MuduoChatServer 从零学习完全指南

> 基于 Muduo + MySQL + Redis 的高并发集群聊天服务器 **7 层递进架构**

---

## 目录

- [0. 项目概览](#0-项目概览)
- [1. 数据库设计](#1-数据库设计)
- [2. 通信协议设计](#2-通信协议设计)
- [3. 消息类型体系](#3-消息类型体系)
- [4. 源码分层详解](#4-源码分层详解)
  - [第一层：数据实体层 (Entity)](#第一层数据实体层-entity)
  - [第二层：数据库操作层 (DB + ConnectionPool)](#第二层数据库操作层-db--connectionpool)
  - [第三层：线程池层 (ThreadPool)](#第三层线程池层-threadpool)
  - [第四层：Redis 层](#第四层-redis-层)
  - [第五层：数据访问层 (Model)](#第五层数据访问层-model)
  - [第六层：业务核心层 (ChatService)](#第六层业务核心层-chatservice)
  - [第七层：网络层 (ChatServer + main)](#第七层网络层-chatserver--main)
  - [客户端 (Client)](#客户端-client)
- [5. 性能优化之路](#5-性能优化之路)
- [6. 构建与运行](#6-构建与运行)
- [7. 面试话术](#7-面试话术)

---

## 0. 项目概览

### 一句话描述

基于 Muduo Reactor 网络库的 **高并发、可集群部署** 即时通信服务器，支持单聊/群聊/好友管理/离线消息/跨服务器转发。

### 技术栈

| 技术 | 用途 |
|------|------|
| **C++14** | 核心语言 |
| **Muduo** | Reactor 高并发网络库 (IO 多路复用) |
| **MySQL 8.0** | 数据持久化 (用户/好友/群组/离线消息) |
| **Redis** | 发布/订阅 (跨服务器消息) + Cache-Aside 缓存 |
| **nlohmann/json** | JSON 序列化/反序列化 (header-only) |
| **CMake** | 构建系统 |

### 架构总览

```
┌─────────────────────────────────────────────────┐
│                   Client (终端)                    │
│         socket + 长度前缀帧协议 + JSON            │
└──────────────────┬──────────────────────────────┘
                   │ TCP
┌──────────────────▼──────────────────────────────┐
│              ChatServer (网络层)                   │
│  Muduo TcpServer + 4 IO线程 + Reactor事件循环     │
│  ├─ onConnection: 连接/断开回调                    │
│  └─ onMessage: 按长度前缀帧拆包 → processMessage   │
└──────────────────┬──────────────────────────────┘
                   │ msgid → handler dispatch
┌──────────────────▼──────────────────────────────┐
│            ChatService (业务核心层)                │
│  ┌─────────────────────────────────────────┐    │
│  │  _msgHandlerMap: msgid → 处理函数映射     │    │
│  │  _userConnMap:   userid → TcpConnection  │    │
│  │  _connReverseMap: raw_ptr → userid (O(1)) │    │
│  └─────────────────────────────────────────┘    │
│  dispatch(): 有线程池→异步投递 / 无→同步执行       │
└──┬──────────┬──────────┬──────────┬─────────────┘
   │          │          │          │
   ▼          ▼          ▼          ▼
┌──────┐ ┌──────┐ ┌──────┐ ┌──────────┐
│Model │ │Redis │ │Thread│ │Connection│
│层(DB)│ │(缓存+│ │Pool  │ │Pool(MySQL│
│      │ │ Pub) │ │      │ │32连接)   │
└──────┘ └──────┘ └──────┘ └──────────┘
```

### 集群原理

```
Server A ←──Redis Pub/Sub──→ Server B
   │                             │
 用户1                          用户3
 用户2                          用户4

跨服务器流程:
1. 用户1(连A)给用户3(连B)发消息
2. Server A 查本地 _userConnMap → 没找到
3. Server A 通过 Redis PUBLISH channel=userid3 发布消息
4. Server B 的 observer 线程收到订阅消息
5. Server B 查本地 _userConnMap → 找到连接 → 发送
```

---

## 1. 数据库设计

### MySQL 表结构 (chat 库)

```sql
-- 用户表
CREATE TABLE user (
    id    INT PRIMARY KEY AUTO_INCREMENT,
    name  VARCHAR(50) UNIQUE NOT NULL,
    pwd   VARCHAR(50) NOT NULL,
    state INT DEFAULT 0  -- 0=离线, 1=在线
);

-- 好友表 (复合主键, 双向存储)
CREATE TABLE friend (
    userid   INT,
    friendid INT,
    PRIMARY KEY (userid, friendid)
);

-- 群组表
CREATE TABLE `group` (
    id        INT PRIMARY KEY AUTO_INCREMENT,
    groupname VARCHAR(50),
    groupdesc VARCHAR(200)
);

-- 群成员表
CREATE TABLE groupuser (
    id       INT PRIMARY KEY AUTO_INCREMENT,
    groupid  INT,
    userid   INT,
    grouprole VARCHAR(20) DEFAULT 'member'  -- 'creator' 或 'member'
);

-- 离线消息表
CREATE TABLE offlinemessage (
    userid  INT,
    message VARCHAR(1000)
);
```

> **关键设计点**：`friend` 表插入时 `INSERT IGNORE INTO friend VALUES (A,B), (B,A)` 双向存储，A 加 B 好友后 B 也能看到 A。

---

## 2. 通信协议设计

### 长度前缀帧协议 (Length-Prefixed Framing)

```
+-----------------+---------------------------+
|  4字节 Length    |        Payload            |
|  uint32_t (大端) |   (JSON 消息体)            |
+-----------------+---------------------------+
```

- **Length**: 4 字节无符号整数，**网络字节序 (大端)**，值为 Payload 的字节数
- **Payload**: JSON 格式的消息体，如 `{"msgid":1,"id":1,"password":"123"}`
- **最大消息**: `kMaxMessageSize = 64KB`，防止恶意超大长度攻击

### 为什么不用分隔符 (如 `\r\n`)?

| 对比维度 | 分隔符 | 长度前缀帧 ✅ |
|----------|--------|--------------|
| 边界判定 | O(n) 扫描整个缓冲区 | O(1) 读 4 字节 |
| 内容安全 | JSON 内含 `\n` 会被误切割 | 不影响，不扫描内容 |
| 半包处理 | 需要额外判断 | `readableBytes < 4 + len` 即 break |

### 收发流程

**服务端 (Muduo)**：
```cpp
// chatserver.cpp::onMessage
while (buf->readableBytes() >= 4) {
    uint32_t len = buf->peekInt32();          // 1. 读4字节长度 (自动大端→主机序)
    if (len == 0 || len > kMaxMessageSize)    // 2. 合法性检查
        { shutdown; return; }
    if (buf->readableBytes() < 4 + len)       // 3. 不完整 → 等更多数据
        break;
    buf->retrieve(4);                         // 4. 跳过长度头
    string msg(buf->peek(), len);             // 5. 取消息体
    buf->retrieve(len);
    processMessage(conn, msg, time);          // 6. 处理
}
```

**客户端 (Raw socket)**：
```cpp
// protocol.hpp
sendWithLength(fd, payload)    → htonl(size) + sendAll(4字节) + sendAll(payload)
recvWithLength(fd, out)        → recvAll(4字节) → ntohl → recvAll(len字节)
```

> **关键设计**：Redis pub/sub 通道**不叠加**长度帧 — Redis 是消息队列天然有边界，只需要在 TcpConnection::send() 出口处加帧。

---

## 3. 消息类型体系

### 消息 ID 枚举 (`public.hpp`)

| 枚举值 | 数值 | 方向 | 说明 |
|--------|------|------|------|
| `LOGIN_MSG` | 1 | C→S | 登录请求 |
| `LOGIN_MSG_ACK` | 2 | S→C | 登录响应 |
| `LOGINOUT_MSG` | 3 | C→S | 注销请求 |
| `REG_MSG` | 4 | C→S | 注册请求 |
| `REG_MSG_ACK` | 5 | S→C | 注册响应 |
| `ONE_CHAT_MSG` | 6 | C→S→C | 一对一聊天 |
| `ADD_FRIEND_MSG` | 7 | C→S | 添加好友 |
| `ADD_FRIEND_MSG_ACK` | 8 | S→C | 添加好友响应 |
| `CREATE_GROUP_MSG` | 9 | C→S | 创建群组 |
| `ADD_GROUP_MSG` | 10 | C→S | 加入群组 |
| `ADD_GROUP_MSG_ACK` | 11 | S→C | 加入群组响应 |
| `GROUP_CHAT_MSG` | 12 | C→S→C | 群聊消息 |
| `CREATE_GROUP_MSG_ACK` | 13 | S→C | 创建群组响应 |

### 消息流转机制

```
ChatService 构造函数中注册:
_msgHandlerMap[LOGIN_MSG]      → ChatService::login
_msgHandlerMap[REG_MSG]        → ChatService::reg
_msgHandlerMap[ONE_CHAT_MSG]   → ChatService::oneChat
_msgHandlerMap[ADD_FRIEND_MSG] → ChatService::addFriend
... 以此类推

ChatServer::processMessage:
  json::parse(msg) → msgid → getHandler(msgid) → handler(conn, js, time)
```

---

## 4. 源码分层详解

### 第一层：数据实体层 (Entity)

**文件位置**：`include/server/model/`

#### `user.hpp` — User 实体 (ORM 映射 user 表)

```cpp
class User {
    int id;          // 用户ID (主键, 自增)
    string name;     // 用户名 (唯一)
    string password; // 密码
    string state;    // "online" / "offline"
    // getter/setter...
};
```

> **注意**：数据库 `state` 字段是 `int` (0/1)，代码中用 `string` ("online"/"offline")，在 Model 层做双向映射。

#### `group.hpp` — Group 实体

```cpp
class Group {
    int id;                    // 群ID
    string name;               // 群名
    string desc;               // 群描述
    vector<GroupUser> users;   // 群成员列表 (含 role)
};
```

#### `groupuser.hpp` — GroupUser 实体 (继承 User)

```cpp
class GroupUser : public User {
    string role;  // "creator" / "member" — 多出的字段，其余继承自 User
};
```

> **设计要点**：`GroupUser` 通过**继承**复用 `User` 的 id/name/state，只新增 `role` 字段，体现了 OOP 的复用思想。

---

### 第二层：数据库操作层 (DB + ConnectionPool)

#### `db.h / db.cpp` — MySQL 操作封装

**文件位置**：`include/server/db/db.h`, `src/server/db/db.cpp`

```
类: MySQL
├─ connect()     → 优先从连接池获取 (acquire(0) 非阻塞)，失败则直接创建
├─ update(sql)   → 执行 INSERT/UPDATE/DELETE
├─ query(sql)    → 执行 SELECT，返回 MYSQL_RES*
├─ escape(str)   → mysql_real_escape_string 防 SQL 注入
└─ ~MySQL()      → 来自连接池→release归还 / 自建→mysql_close
```

**关键设计点**：

1. **非阻塞获取连接**：`acquire(0)` — IO 线程调用 `connect()` 时不能阻塞等待，否则 Reactor 事件循环被卡死。池空直接 fallback 创建新连接。

2. **`mysql_store_result` 而非 `mysql_use_result`**：`use_result` 需要逐行取完才能发下一条 SQL，Model 层提前 return 会触发 "Commands out of sync" 错误；`store_result` 一次性全部取到客户端内存。

3. **密码从环境变量读取**：`getenv("MYSQL_PASSWORD")`，不存在用默认值。

#### `connectionpool.hpp` — MySQL 连接池 (单例)

**文件位置**：`include/server/db/connectionpool.hpp`

```
类: ConnectionPool (Meyers 单例)
├─ instance()          → static 局部变量，线程安全单例
├─ init(host,user,...) → 预建 poolSize 个连接
├─ acquire(maxWaitMs)  → 从 queue 取连接 (0=非阻塞)
├─ release(conn)       → 归还连接
└─ ~ConnectionPool()   → 逐个 mysql_close
```

**数据结构**：
```cpp
queue<MYSQL*> pool_;            // 连接队列
mutex mtx_;                     // 互斥锁
condition_variable cv_;         // 条件变量 (池空时等待)
```

**使用模式**：
```
Model层 → MySQL::connect()
           → ConnectionPool::acquire(0)  // 非阻塞尝试
              → 拿到了 → _fromPool=true
              → 没拿到 → mysql_init + mysql_real_connect (fallback)
Model层析构 → MySQL::~MySQL()
              → _fromPool ? release(conn) : mysql_close(conn)
```

---

### 第三层：线程池层 (ThreadPool)

#### `syncQueue_2.hpp` — 线程安全同步队列

**文件位置**：`include/server/threadpool/syncQueue_2.hpp`

```
类: pool::SyncQueue<T>
├─ Put(task)          → 生产者入队 (有界阻塞, m_notFull 等待)
├─ Task(&task)        → 消费者出队 (m_notEmpty 等待)
├─ Stop()             → 标记停止，唤醒所有等待线程
├─ WaitQueueEmptyStop() → 等队列清空后再停止
├─ Empty() / Full() / Size()
```

**核心设计**：
- 底层 `deque<T>` + `mutex` + **两个** `condition_variable`
  - `m_notEmpty`：消费者等待队列非空
  - `m_notFull`：生产者等待队列非满 (有界队列)
- `Add()` 方法用 `wait_for` 实现超时，避免死等
- `Task()` 的重载：支持单个取和批量 `swap` 取

#### `FixedThreadPool.hpp` — 固定大小线程池

**文件位置**：`include/server/threadpool/FixedThreadPool.hpp`

```
类: pool::FixedThreadPool
├─ Start(numThreads)    → 创建 numThreads 个工作线程
├─ RunThread()          → 线程主循环: 从队列取任务 → 执行
├─ Stop()               → 等队列清空 → 停止所有线程
├─ AddTask(task)        → 简单投递 (function<void()>)
├─ submit(func, args..) → 带返回值投递 (packaged_task + future)
└─ StopThreadGroup()    → WaitQueueEmptyStop → join所有线程
```

**构造函数默认参数**：
```cpp
FixedThreadPool(
    taskquesize = 2000,                         // 任务队列容量
    numthreads = thread::hardware_concurrency() // 线程数 = CPU 核心数
)
```

**`submit()` 返回 future 的设计**：
```cpp
template <class Func, class... Args>
auto submit(Func&& func, Args&&... args) {
    // 1. packaged_task 包装可调用对象
    auto task = make_shared<packaged_task<RetType()>>(
        bind(forward<Func>(func), forward<Args>(args)...));
    // 2. 获取 future
    future<RetType> result = task->get_future();
    // 3. lambda 捕获 task 投递到队列
    m_queue.Put([task]() { (*task)(); });
    return result;  // 调用方可以 result.get() 阻塞等待返回值
}
```

---

### 第四层：Redis 层

**文件位置**：`include/server/redis/redis.hpp`, `src/server/redis/redis.cpp`

```
类: Redis
├─ connect()          → 创建 publish + subscribe 两个独立连接
├─ publish(ch,msg)    → PUBLISH 命令 (用 _publish_context + _pub_mutex)
├─ subscribe(ch)      → SUBSCRIBE 命令 (用 _subcribe_context + _sub_mutex)
├─ unsubscribe(ch)    → UNSUBSCRIBE 命令
├─ observer_channel_message() → 独立线程循环接收订阅消息
├─ init_notify_handler(fn)    → 注册消息回调
│
├─ cacheSet(k,v,ttl)  → SETEX key ttl value (二进制安全 %b)
├─ cacheGet(k)        → GET key
└─ cacheDel(k)        → DEL key
```

#### 为什么用两个连接？

```
_publish_context  → 用于 PUBLISH + CACHE 操作 (需要互斥锁 _pub_mutex)
_subcribe_context → 用于 SUBSCRIBE/UNSUBSCRIBE + observer 监听 (需要互斥锁 _sub_mutex)

两个连接独立 → publish 和 subscribe 不会互相阻塞
```

#### observer 线程的工作机制

```cpp
// connect() 中启动
thread t([this]() { observer_channel_message(); });
t.detach();

// observer_channel_message():
while (true) {
    {
        lock_guard<mutex> lock(_sub_mutex);  // 持锁
        redisGetReply(_subcribe_context, &reply);  // 阻塞等待消息 (10ms超时)
    }  // 释放锁
    if (reply != nullptr)
        _notify_message_handler(channel, message);  // 回调 ChatService
}
```

#### ⚠️ hiredis 锁争用 Bug（重要！）

**问题**：observer 线程的 `redisGetReply` 在持 `_sub_mutex` 的情况下阻塞等 Redis 响应。原代码超时 **2 秒**，意味着：
- observer 最长持锁 2 秒
- 高并发登录时的 `subscribe()` 全部排队等锁

**修复**：
1. 超时 `2s → 10ms`（`timeval tv = {0, 10000}`）
2. 超时后手动清除错误标记 `ctx->err = 0`
3. 缓存操作使用 `_publish_context` + `_pub_mutex`，与订阅通道隔离

**效果**：
| 指标 | 修复前 | 修复后 | 提升 |
|------|--------|--------|------|
| 登录 QPS | 0.38 | **165.8** | **436x** |
| P50 延迟 | 2011ms | **25ms** | **80x** |
| 100并发成功率 | 20% | **100%** | — |

#### 缓存策略 (Cache-Aside)

| Redis Key | 内容 | TTL | 失效时机 |
|-----------|------|-----|----------|
| `user:{id}` | `{"id":1,"name":"a","pwd":"x","state":"online"}` | 300s | 登录/注销时更新 state |
| `friends:{id}` | `[{"id":2,"name":"b","state":"online"},...]` | 300s | addFriend 删双方缓存 |
| `groups:{id}` | `[{"id":1,"groupname":"g","users":[...]},...]` | 300s | createGroup/addGroup 删除 |

> **关键设计**：注销/断线时**只更新 user 缓存的 state→"offline"**，不删 friends/groups 缓存——因为断线不改变好友关系，删了下次登录必 miss。

---

### 第五层：数据访问层 (Model)

**文件位置**：`include/server/model/*model.hpp`, `src/server/model/*model.cpp`

#### `UserModel` — 用户表操作

| 方法 | SQL | 说明 |
|------|-----|------|
| `insert(user)` | `INSERT INTO user(name,pwd,state) VALUES(...)` | 插入后用 `mysql_insert_id` 回填 id |
| `query(id)` | `SELECT * FROM user WHERE id = ?` | state int→string 映射 |
| `updateState(user)` | `UPDATE user SET state = ? WHERE id = ?` | string→int 映射 |
| `resetState()` | `UPDATE user SET state = 0 WHERE state = 1` | 服务器重启时重置 |
| `isUserExist(name)` | `SELECT * FROM user WHERE name = ?` | 注册时查重 |

#### `FriendModel` — 好友表操作

| 方法 | SQL | 说明 |
|------|-----|------|
| `insert(uid,fid)` | `INSERT IGNORE INTO friend VALUES (A,B), (B,A)` | 双向插入，已存在则忽略 |
| `query(userid)` | `SELECT a.id,a.name,a.state FROM user a JOIN friend b ON b.friendid=a.id WHERE b.userid=?` | JOIN 查好友完整信息 |

#### `GroupModel` — 群组表操作

| 方法 | SQL | 说明 |
|------|-----|------|
| `createGroup(group)` | `INSERT INTO group(groupname,groupdesc) VALUES(...)` | 自增 ID 回填 |
| `addGroup(uid,gid,role)` | `INSERT INTO groupuser(groupid,userid,grouprole) VALUES(...)` | 默认 role="member" |
| `queryGroups(userid)` | 两步：先查群列表 → 对每个群查成员 (N+1) | 返回完整 Group+Users |
| `queryGroupUsers(uid,gid)` | `SELECT userid FROM groupuser WHERE groupid=? AND userid!=?` | 排除自己，用于群发 |

#### `OfflineMsgModel` — 离线消息表

| 方法 | SQL | 说明 |
|------|-----|------|
| `insert(userid,msg)` | `INSERT INTO offlinemessage(userid,message) VALUES(...)` | escape 防注入 |
| `query(userid)` | `SELECT message FROM offlinemessage WHERE userid=?` | 登录时读取 |
| `remove(userid)` | `DELETE FROM offlinemessage WHERE userid=?` | 推送后删除 |

---

### 第六层：业务核心层 (ChatService) ⭐ **最重要**

**文件位置**：`include/server/chatservice.hpp`, `src/server/chatservice.cpp`

#### 单例模式

```cpp
static ChatService* instance() {
    static ChatService service;  // Meyers 单例，C++11 保证线程安全
    return &service;
}
```

#### 核心成员变量

```cpp
// 消息分发映射
unordered_map<int, MsgHandler> _msgHandlerMap;
// msgid → 处理函数，构造函数中用 bind 注册

// 在线用户连接映射 (双Map设计)
unordered_map<int, TcpConnectionPtr> _userConnMap;
// userid → TcpConnection (O(1) 查找用户连接)

unordered_map<const TcpConnection*, int> _connReverseMap;
// raw_ptr → userid (O(1) 反向查找，用于断线处理)

mutex _connMutex;  // 保护以上两个 Map

// Model 层
UserModel _userModel;
OfflineMsgModel _offlineMsgModel;
FriendModel _friendModel;
GroupModel _groupModel;

// 基础设施
Redis _redis;
pool::FixedThreadPool* m_threadPool;  // 可选的业务线程池
```

#### dispatch 分发模式

```cpp
template <typename Func>
void dispatch(Func&& func) {
    if (m_threadPool)
        m_threadPool->submit(forward<Func>(func));  // 有线程池→异步
    else
        func();  // 无线程池→同步 (方便对比调试)
}
```

所有业务方法都通过 `dispatch()` 执行，实现 **IO 线程与业务线程解耦**：

```
onMessage (IO线程)
  → processMessage
    → handler(conn, js, time)
      → dispatch([...]{  // 业务逻辑投递到线程池
            查MySQL → 拼JSON → runInLoop(发送响应)
        })
```

#### 各个业务方法详解

##### 1. `login()` — 登录 (最复杂的方法)

```
流程:
1. 查用户: cacheGet("user:{id}") → Hit跳过 / Miss→MySQL查询→cacheSet回填
2. 验证密码
3. 检查重复登录 (_userConnMap.find(id))
4. 记录连接: _userConnMap[id]=conn, _connReverseMap[conn.get()]=id
5. 订阅Redis通道: _redis.subscribe(id)
6. 更新状态: updateState(user) → "online"
7. 更新用户缓存
8. 查询离线消息 (不缓存，一次性消费)
9. 查好友列表 (cacheGet → Hit跳过 / Miss→MySQL→cacheSet)
10. 查群组列表 (cacheGet → Hit跳过 / Miss→MySQL→cacheSet)
11. 组装响应 JSON → sendResponse(conn, res)
```

##### 2. `reg()` — 注册

```
1. isUserExist(name) → 存在则返回错误
2. UserModel::insert(user) → 返回自增ID
3. 发送 REG_MSG_ACK
```

##### 3. `oneChat()` — 一对一聊天

```
1. 在 _userConnMap 查找 toid
   找到 → runInLoop 直接发送 (本服务器)
   未找到 → 查 user 状态
            online → redis.publish(toid, msg) (转发到其他服务器)
            offline → 存储离线消息
```

> **这就是集群的核心逻辑**：本地找不到连接就通过 Redis pub/sub 广播到其他服务器。

##### 4. `addFriend()` — 添加好友

```
1. FriendModel::insert(userid, friendid) → INSERT IGNORE 双向插入
2. 失效双方好友缓存: cacheDel("friends:A"), cacheDel("friends:B")
```

##### 5. `createGroup()` — 创建群组

```
1. GroupModel::createGroup(group) → INSERT + 回填ID
2. GroupModel::addGroup(userid, groupid, "creator") → 添加创建者
3. 失效创建者群组缓存
4. 返回 groupid
```

##### 6. `groupChat()` — 群聊

```
1. GroupModel::queryGroupUsers(userid, groupid) → 查群成员 (除自己)
2. 遍历成员:
   - 在 _userConnMap → 收集到 localConns
   - 不在 → 收集到 notLocalIds
3. localConns → runInLoop 直接发送
4. notLocalIds → 查 Redis 缓存判断 online/offline
   - online → redis.publish(uid, msg) (跨服务器)
   - offline → 存离线消息
```

> **优化点**：用 Redis 缓存 `user:{uid}` 查状态（缓存旁路），避免对每个非本地用户都做 `SELECT * FROM user WHERE id=?`。

##### 7. `loginout()` / `clientCloseException()` — 注销/断线

```
1. 删除连接映射 (_userConnMap + _connReverseMap)
2. redis.unsubscribe(id) → 取消订阅
3. updateState → "offline"
4. 只更新 user 缓存 state → "offline" (不删 friends/groups 缓存)
```

#### 响应发送机制

```cpp
// sendResponse 确保线程安全回写 IO 线程
void sendResponse(const TcpConnectionPtr& conn, const json& js) {
    string payload = js.dump();
    conn->getLoop()->runInLoop([conn, payload]() {
        if (conn->connected()) sendWithLength(conn, payload);
    });
}
```

> **`runInLoop` 的作用**：如果当前已在 conn 所属 IO 线程 → 直接执行；否则 → `queueInLoop` 投递到该 IO 线程。保证数据发送不发生竞争。

#### Redis 订阅回调

```cpp
void handleRedisSubscribeMessage(int userid, string msg) {
    lock_guard<mutex> lock(_connMutex);
    auto it = _userConnMap.find(userid);
    if (it != _userConnMap.end()) {
        // 找到本地连接 → 直接发送
        conn->getLoop()->runInLoop([conn, msg]() {
            sendWithLength(conn, msg);
        });
        return;
    }
    // 用户已下线 → 存离线消息
    _offlineMsgModel.insert(userid, msg);
}
```

---

### 第七层：网络层 (ChatServer + main)

**文件位置**：`include/server/chatserver.hpp`, `src/server/chatserver.cpp`, `src/server/main.cpp`

#### `ChatServer` — Muduo TcpServer 封装

```cpp
class ChatServer {
    ChatServer(EventLoop* loop, InetAddress& addr, string& name) {
        _server(loop, addr, name);
        _server.setConnectionCallback(onConnection);  // 连接/断开回调
        _server.setMessageCallback(onMessage);        // 数据到达回调
        _server.setThreadNum(4);                      // 4个IO线程
    }
    TcpServer _server;
    EventLoop* _loop;
};
```

**`onConnection`**：连接断开时调用 `ChatService::clientCloseException(conn)` 做清理。

**`onMessage`**：实现**长度前缀帧拆包**逻辑（见上文协议设计），拆出完整消息后调用 `processMessage`。

**`processMessage`**：`json::parse(msg) → 取 msgid → getHandler(msgid) → handler(conn, js, time)`。

#### `main()` — 启动入口

```cpp
int main(int argc, char** argv) {
    // 1. 解析参数: ./ChatServer 127.0.0.1 6000 [--no-pool]
    // 2. 初始化 MySQL 连接池 (32连接 with pool / 4连接 no-pool)
    ConnectionPool::instance()->init(...);
    // 3. 可选: 创建业务线程池
    g_pool = make_unique<FixedThreadPool>(5000, hardware_concurrency());
    ChatService::instance()->setThreadPool(g_pool.get());
    // 4. 启动 Muduo 事件循环
    EventLoop loop;
    ChatServer server(&loop, addr, "ChatServer");
    server.start();
    loop.loop();  // 阻塞，进入事件循环
}
```

---

### 客户端 (Client)

**文件位置**：`src/client/main.cpp`

#### 架构

```
主线程 (发送线程)         子线程 (接收线程)
     │                        │
     ├─ 终端输入命令           ├─ recvWithLength → JSON解析
     ├─ sendWithLength         ├─ 按 msgid 分发处理
     │                        │   ├─ ONE_CHAT_MSG → 打印消息
     │                        │   ├─ GROUP_CHAT_MSG → 打印群消息
     │                        │   ├─ LOGIN_MSG_ACK → doLoginResponse + sem_post
     │                        │   └─ REG_MSG_ACK → doRegResponse + sem_post
     │                        │
     └── sem_wait ←───────────┘ (信号量同步登录/注册结果)
```

#### 用户命令

| 命令 | 格式 | 对应 msgid |
|------|------|-----------|
| `help` | `help` | 显示帮助 |
| `chat` | `chat:friendid:消息` | ONE_CHAT_MSG (6) |
| `addfriend` | `addfriend:friendid` | ADD_FRIEND_MSG (7) |
| `creategroup` | `creategroup:群名:群描述` | CREATE_GROUP_MSG (9) |
| `addgroup` | `addgroup:groupid` | ADD_GROUP_MSG (10) |
| `groupchat` | `groupchat:groupid:消息` | GROUP_CHAT_MSG (12) |
| `loginout` | `loginout` | LOGINOUT_MSG (3) |

#### 线程同步

- 主线程调用 `sem_wait(&rwsem)` 等待登录/注册结果
- 子线程处理完 `LOGIN_MSG_ACK` / `REG_MSG_ACK` 后调用 `sem_post(&rwsem)` 通知主线程
- `g_isLoginSuccess` 原子变量标记登录状态

---

## 5. 性能优化之路

### 7 层递进优化

```
第一层: 网络底座 (Muduo TCP)       → 把服务跑起来
第二层: 协议层 (长度前缀帧)         → 粘包 O(n)→O(1)，根除误切割
第三层: 持久化 (MySQL + 连接池)     → 数据不丢，安全防注入
第四层: 并发解耦 (线程池 + dispatch) → QPS 提升 4.6x，P99 降低 2.6x
第五层: 缓存重构 (Redis Cache-Aside)→ 消除热点查询
第六层: Bug修复 (hiredis锁争用)    → QPS 提升 436x，成功率 20%→100%
第七层: 压测闭环 (自研压测工具)     → 数据驱动验证
```

### 关键性能数据

| 指标 | 优化前 | 优化后 | 提升 |
|------|--------|--------|------|
| 登录 QPS (100并发) | 0.38 | **165.8** | **436x** |
| 登录 P50 (热缓存) | 2011ms | **25ms** | **80x** |
| 登录 P99 | — | **536ms** | — |
| 注册 QPS (50并发) | — | **445** | — |
| 单机长连接数 | — | **28,231** | — |
| 线程池 QPS 提升 | 49 | **228** | **4.6x** |

---

## 6. 构建与运行

### 环境要求

- **WSL2 Ubuntu** (项目在 WSL 中编译运行)
- Muduo 网络库 (本地编译安装于 `~/release-install-cpp11/`)
- MySQL 8.0
- Redis 8.0
- CMake ≥ 3.5
- GCC 支持 C++14

### 编译

```bash
cd MuduoChatServer
chmod +x autobuild.sh
./autobuild.sh
```

产物：
- `bin/ChatServer` — 服务端
- `bin/ChatClient` — 客户端

### 启动

```bash
# 1. 确保 MySQL 和 Redis 已启动

# 2. 初始化数据库 (首次)
mysql -u root -p < chat.sql  # 创建 chat 库和 5 张表

# 3. 启动服务端
cd bin
./ChatServer 127.0.0.1 6000              # 带线程池 (默认)
./ChatServer 127.0.0.1 6000 --no-pool    # 不带线程池 (对比调试)

# 4. 启动客户端
./ChatClient 127.0.0.1 6000
```

### 运行压测

```bash
# 注册压测 (50并发, 500请求)
./ChatBench --scenario=register --concurrency=50 --total=500

# 登录压测 (100并发, 500请求)
./ChatBench --scenario=login --concurrency=100 --total=500

# 聊天压测
./ChatBench --scenario=chat --concurrency=50 --total=1000 --repeat=10

# 连接数压测
./ConnBench 127.0.0.1 6000 --sleep=2000
```

---

## 7. 面试话术

### Q: 项目怎么做的？

> 我是从零一层层加功能的。第一层用 Muduo 跑通 TCP 收发消息。第二层发现 `\r\n` 分隔符会把 JSON 里的换行符误判为消息边界，设计 4 字节长度前缀帧协议替代。第三层接 MySQL 做持久化，写连接池防 IO 线程阻塞。第四层做了业务线程池把 IO 和计算解耦。第五层加 Redis Cache-Aside 做热点缓存。第六层定位到 hiredis 的锁争用 Bug——observer 线程持锁 2 秒等 Redis 响应，100 个登录全部排队，把超时降到 10ms 解决。第七层自研了压测工具做数据验证。

### Q: 粘包怎么处理的？

> 用长度前缀帧协议：每条消息前 4 字节大端 uint32_t 表示 body 长度。服务端 `peekInt32` 读长度 → `readableBytes < 4 + len` 判断 → 够了就取走。O(1) 时间，不扫描内容，JSON 里嵌任何字符都不影响。Redis pub/sub 通道不叠加帧头——Redis 是消息队列，天然有边界。

### Q: 性能优化的关键？

> 两层：缓存 + 锁争用修复。缓存是 Cache-Aside 模式缓存 user/friends/groups 三个 Key。锁争用修复是 observer 线程 `redisGetReply` 超时从 2s 降到 10ms。热缓存后登录 P50 从 2011ms 降到 25ms（80x），QPS 从 0.38 到 165.8（436x）。

### Q: 线程池怎么设计的？

> 有界阻塞队列（`deque` + `mutex` + 两个 `condition_variable`），`hardware_concurrency` 个线程。`submit` 用 `packaged_task` + `future` 支持异步带返回值。`dispatch()` 分发模式——有线程池异步，没有同步执行，方便 A/B 对比。业务在线程池跑完用 `runInLoop` 安全回写 IO 线程。

### Q: 集群怎么实现的？

> Redis 发布/订阅。每个服务器实例启动时 subscribe 自己的用户 ID 通道。发消息时先查本地 `_userConnMap`，找不到就 `redis.publish(channel=targetUserId, msg)`。其他服务器收到后查自己的连接转发给对应用户。本质是 Redis 做消息总线，每个实例功能完整、对等部署。

---

## 附录：文件阅读顺序建议

```
第 1 步: README.md                          （了解项目）
第 2 步: include/public.hpp                 （消息类型枚举）
第 3 步: include/protocol.hpp               （通信协议）
第 4 步: include/server/model/user.hpp      （User 实体）
第 5 步: include/server/model/group.hpp     （Group 实体）
第 6 步: include/server/model/groupuser.hpp （GroupUser 实体）
第 7 步: include/server/db/db.h + .cpp      （MySQL 操作类）
第 8 步: include/server/db/connectionpool.hpp（连接池）
第 9 步: include/server/threadpool/syncQueue_2.hpp（同步队列）
第10 步: include/server/threadpool/FixedThreadPool.hpp（线程池）
第11 步: include/server/redis/redis.hpp + .cpp（Redis 层）
第12 步: include/server/model/usermodel.hpp + .cpp
第13 步: include/server/model/friendmodel.hpp + .cpp
第14 步: include/server/model/groupmodel.hpp + .cpp
第15 步: include/server/model/offlinemessagemodel.hpp + .cpp
 ─────────── 以上为基础设施，以下为核心 ───────────
第16 步: include/server/chatservice.hpp + .cpp  ⭐ 核心
第17 步: include/server/chatserver.hpp + .cpp
第18 步: src/server/main.cpp
第19 步: src/client/main.cpp
第20 步: CMakeLists.txt
```
