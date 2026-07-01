---
name: muduochatserver-resume
description: MuduoChatServer 项目简历写法，含量化数据/精简版/面试话术（2026-06-07 更新）
metadata: 
  node_type: memory
  type: reference
  originSessionId: 99195630-e697-4ac7-8fb8-54d1f31f3356
---

## 面试级项目经历（从零搭建·逐层累加·迭代递进）

**项目名称**：基于 Muduo 的高并发集群聊天服务器

**角色定位**：独立后端开发（从网络层到业务层到数据层到压测体系，全链路独立实现）

**技术栈**：C++11、Muduo Reactor、MySQL 8.0、Redis、nlohmann/json、CMake、多线程编程、网络协议设计

---

### 第一层：网络底座 —— Muduo Reactor TCP 服务骨架

先从零把 TCP 服务跑起来。选用 Muduo 网络库，它的优势是 Reactor 模式封装好了 IO 多路复用，4 个 EventLoop IO 线程 + 1 个主 Reactor。服务端只需注册两个回调：`onConnection` 处理连接建立/断开，`onMessage` 处理数据到达。客户端用原生 socket + 阻塞 recv 实现终端交互式聊天。

定义消息类型枚举 `EnMsgType`（LOGIN_MSG=1, REG_MSG=4, ONE_CHAT_MSG=6, GROUP_CHAT_MSG=14 等），应用层序列化选 nlohmann/json——header-only、不用链接，够轻量。

到这一步，单客户端可以走通 注册→登录→单聊→群聊→注销 的完整业务流程。

---

### 第二层：协议层设计 —— 从分隔符到长度前缀帧

跑起来后发现一个致命缺陷：初版用 `\r\n` / `\n` 分隔符判定消息边界，`onMessage` 回调里先 `findCRLF()`，找不到再 `find('\n')`，都找不到就 `retrieveAllAsString()` + `json::parse()` 尝试完整解析。

这个方案有三个问题：
1. **性能**：每次收消息都要 O(n) 扫描缓冲区找分隔符
2. **正确性**：JSON 聊天内容里嵌了 `\n`（用户多行消息），分隔符扫描会**把一条消息切成两半**，造成 JSON 解析失败
3. **不可靠兜底**：`json::parse()` 试探法纯属侥幸，数据不完整时要么报错要么误判

**设计方案**：定义**长度前缀帧协议（Length-Prefixed Framing）**：

```
+-----------------+---------------------------+
|  4字节 Length    |        Payload            |
|  uint32_t (大端) |   (JSON消息体)             |
+-----------------+---------------------------+
```

服务端 `onMessage()` 重写为：
```cpp
while (buf->readableBytes() >= 4) {
    uint32_t len = buf->peekInt32();               // 读4字节长度（网络序→主机序）
    if (len > kMaxMessageSize) { shutdown; return; } // 防内存攻击
    if (buf->readableBytes() < 4 + len) break;     // 数据不完整，等更多
    buf->retrieve(4);                               // 跳过头
    string msg(buf->peek(), len); buf->retrieve(len); // 取消息体
    processMessage(conn, msg, time);
}
```

封装 `protocol.hpp`，提供两套接口：
- **Raw socket 版**（客户端/压测用）：`sendWithLength(fd, payload)` / `recvWithLength(fd, out)`，内含 `sendAll`/`recvAll` 处理 TCP 部分读写
- **Muduo TcpConnection 版**（服务端用）：`sendWithLength(conn, payload)`，4字节头+载荷合并为单次 `send()` 调用

关键设计决策：**Redis pub/sub 不叠加长度帧**。Redis 是消息队列，不是 TCP 字节流，hiredis 的 `redisCommand` 天然有消息边界。帧包装仅发生在 `TcpConnection::send()` 出口处——收到 Redis 消息后调 `sendWithLength()`，离线消息存储原始 JSON，取回发送时再加帧。

**效果**：粘包处理时间复杂度 O(n)→O(1)，消息内容含任意字符均不会误切割，压测零粘包/半包错误。

---

### 第三层：持久化存储 —— MySQL 接入 + 连接池 + 安全加固

数据库选 MySQL 8.0，用原生 C API 而非 ORM 框架（减少依赖，对底层有掌控力）。封装 4 个 Model 层：`UserModel` / `FriendModel` / `GroupModel` / `OfflineMsgModel`，每个 Model 内部拼 SQL、调 `MySQL` 工具类执行。

直接每次 `connect()` 创建连接的开销太大。实现**单例连接池 `ConnectionPool`**：

- 预建 32 个连接，`queue<MYSQL*>` 管理，`condition_variable` 协调生产-消费
- `acquire(maxWaitMs)`：从池取连接，池空时 `wait_for` 等待
- `acquire(0)`：非阻塞模式，池空立即返回 `nullptr`，调用方 fallback 到独立短连接
- 非阻塞是**关键设计**——IO 线程调用 acquire 绝不能阻塞等待，否则整个 Reactor 循环被卡死

`MySQL` 类析构时根据 `_fromPool` 标记决定 `release()` 归还还是 `mysql_close()` 释放。

**安全加固三个点**：
1. `mysql_real_escape_string` 对所有字符串参数转义，Model 层 `escape()` 后拼 SQL，消除注入
2. `mysql_use_result` → `mysql_store_result`：前者需要逐行取完才能发下一条命令，Model 层提前 return 或抛异常会导致 "Commands out of sync" 错误；后者一次性全部取到客户端内存，彻底解决
3. `state` 字段 DB 存 int（0=离线, 1=在线），代码层映射为 string（"online"/"offline"），ORM 层双向转换

---

### 第四层：并发架构解耦 —— IO 线程与业务线程分离

Muduo 的回调都在 IO 线程执行。如果 `onMessage` 里直接查 MySQL、拼 JSON、调 Redis，一个慢查询会阻塞整个 Reactor 的事件循环，其他连接全部排队。

**解决方案**：实现业务线程池 `FixedThreadPool`：

- 线程数 = `std::thread::hardware_concurrency()`，底层 `SyncQueue<TaskType>` 同步队列
- `SyncQueue` 基于 `deque` + `mutex` + 两个 `condition_variable`（`m_notEmpty` 消费者 / `m_notFull` 生产者），做到有界阻塞队列
- `submit(Func, Args...)` 模板接口：`std::packaged_task` 包装任务 → `std::future` 返回结果，支持带返回值的异步调用
- 关闭策略：`WaitQueueEmptyStop()` 等队列清空再停，避免任务丢失

**`dispatch()` 分发模式**：
```cpp
template <typename Func>
void dispatch(Func &&func) {
    if (m_threadPool) m_threadPool->submit(forward<Func>(func));
    else func();  // 无线程池时直接执行，方便对比调试
}
```

所有 DB 操作、JSON 序列化、响应拼装通过 `dispatch()` 投递到业务线程，完成后通过 `conn->getLoop()->runInLoop()` 安全回写 IO 线程发送响应。`runInLoop` 内部做线程判断——如果已在 IO 线程则直接执行，否则 `queueInLoop` 投递到该连接所属的 IO 线程。

**效果**：线程池模式 vs IO 线程直处理，登录 QPS **49 → 228（4.6x）**，P99 延迟 **1382ms → 536ms（2.6x）**。

---

### 第五层：缓存性能重构 —— Redis Cache-Aside 消除热点查询

跑压测发现登录是绝对瓶颈。分析 `login()` 流程：

```
_userModel.query(id)           → SELECT * FROM user WHERE id = ?
_userModel.updateState(u)      → UPDATE user SET state = 1
_offlineMsgModel.query(id)     → SELECT FROM offlinemessage
_offlineMsgModel.remove(id)    → DELETE FROM offlinemessage
_friendModel.query(id)         → SELECT ... JOIN friend + user
_groupModel.queryGroups(id)    → SELECT groups, 每组再 SELECT members (N+1!)
_redis.subscribe(id)           → Redis SUBSCRIBE
```

一次登录触发 **6+N 次 SQL 查询**（N = 用户群组数）。50 并发时连接池耗尽，P50 飙到 2 秒。

**设计方案**：Cache-Aside 模式，缓存三类热点数据：

| Redis Key | 内容 | TTL | 失效策略 |
|-----------|------|-----|----------|
| `user:{id}` | 用户信息 JSON | 300s | 登录/注销时更新 state 字段 |
| `friends:{id}` | 好友列表 JSON 数组 | 300s | `addFriend` 删双方缓存 |
| `groups:{id}` | 群组+成员嵌套 JSON | 300s | `createGroup`/`addGroup` 删缓存 |

在 `redis.hpp/cpp` 新增三个缓存方法：
- `cacheSet(key, value, ttl)` → `SETEX key ttl value`
- `cacheGet(key)` → `GET key`
- `cacheDel(key)` → `DEL key`

登录流程改造为：`cacheGet` → Hit 跳过 MySQL / Miss → MySQL 查询 → `cacheSet` 回填。离线消息**不缓存**（一次性消费，取完即删）。

**失效策略的细节**：
- `addFriend` → 删双方 `friends:` 缓存（双向好友关系）
- `createGroup` → 删创建者 `groups:` 缓存
- `addGroup` → 删加入者 `groups:` 缓存
- `loginout` / `clientCloseException` → **仅更新 `user` 缓存的 state → "offline"，不删 `friends`/`groups`**

最后这条是关键——断线不改变好友/群组关系，如果删了，下次登录必 miss，直接打穿到 MySQL。只更新 state 保证缓存持续命中。

加完缓存后压测，热缓存命中后登录仍然 ~2s。逐层排查发现瓶颈不在 MySQL——

---

### 第六层：底层源码 Bug 修复 —— hiredis 线程安全与 `_sub_mutex` 锁争用

用日志插桩定位到 `_redis.subscribe(id)` 调用阻塞。追到 `redis.cpp`：

- 服务器持有**一个 Redis 连接** `_subcribe_context` 同时用于 subscribe/unsubscribe 命令（写）和 observer 消息监听（读）
- hiredis 明确规定**单个 context 不是线程安全的**
- observer 线程在 `while(true)` 里循环调 `redisGetReply(ctx, &reply, timeout)` 阻塞等消息，持有 `_sub_mutex`
- 业务线程池在 login 里调 `subscribe(channel)`，内部 `redisAppendCommand` + `redisBufferWrite`，需要**同一把 `_sub_mutex`**

原代码 `redisSetTimeout(_subcribe_context, 2秒)`。结果是：observer 每次持锁最长 2 秒，100 并发登录全部在 `subscribe()` 上排队等锁，5 秒超时后客户端超时失败。

**修复三步**：
1. **超时 2s → 10ms**：持锁时间降低 200 倍，observer 10ms 内未读到数据即释放锁
2. **超时错误处理**：`redisGetReply` 超时返回 `REDIS_ERR`，但 `ctx->err` 被设为非零；需手动 `ctx->err = 0` 清除，否则后续 publish/subscribe 操作会认为连接已断开
3. **缓存层隔离**：`cacheSet`/`cacheGet`/`cacheDel` 使用 `_publish_context` + `_pub_mutex`，与订阅通道完全独立，不会互相阻塞

**效果**：

| 指标 | 修复前 | 修复后 | 提升 |
|------|--------|--------|------|
| 登录 QPS（100并发） | 0.38 | **165.8** | **436x** |
| 登录 P50（热缓存） | 2011ms | **25ms** | **80x** |
| P95 | 3022ms | **839ms** | **3.6x** |
| 100并发登录成功率 | 20% | **100%** | — |

---

### 第七层：自研压测闭环 —— 数据驱动的性能验证

HTTP 压测工具（wrk/ab/hey）无法识别自定义二进制帧协议。需要一个理解项目协议、可灵活配置场景的压测工具。

**ChatBench**（C++ 原生实现，~800 行）：
- `bench_worker.hpp` 核心逻辑：`sendAndRecv()` 按帧协议收发，`recvAll` 读 4 字节长度头 → 读 body 完整字节 → 返回延迟
- 5 种场景：`register` / `login` / `chat` / `groupchat` / `mixed`
- 命令行参数：`--scenario` / `--concurrency`（并发线程）/ `--total`（请求总数）/ `--repeat`（单连接聊天消息数）/ `--warmup`（预热轮次）
- 实时进度条显示 QPS 和失败数
- 输出分位数延迟（P50/P95/P99/P999）+ 按错误类型分类统计（`login_recv_timeout` / `login_business_fail` / `connect_failed`）

**ConnBench**：纯 TCP 建连压测，只 `connect()` 不发消息，`setsockopt(SO_KEEPALIVE)` 保持连接，定位单机 TCP 连接数上限。

**压测矩阵**：

| 场景 | 并发 | 请求数 | QPS | P50 | P95 | P99 | 成功率 |
|------|------|--------|-----|-----|-----|-----|--------|
| 注册 | 50 | 500 | **445** | 35ms | — | — | 90% |
| 登录（串行冷缓存） | 1 | 5 | 5 | 25ms | — | — | 100% |
| 登录（热缓存） | 50 | 200 | **99.5** | 224ms | 463ms | — | 100% |
| 登录（热缓存） | 100 | 500 | **165.8** | 502ms | 839ms | — | 100% |
| TCP 长连接上限 | — | — | — | — | — | — | **28,231** |

---

### 全文总结

```
网络底座 ──→ 协议层设计 ──→ 持久化存储 ──→ 并发架构解耦
(Muduo TCP)   (长度前缀帧)    (MySQL池+安全)   (线程池+dispatch)

    ↓

底层Bug修复 ←── 缓存性能重构 ←── 自研压测闭环
(hiredis争用)   (Redis Cache-Aside)  (ChatBench+ConnBench)
```

**一份代码，7 层递进，每层解决一个实际问题**。核心技术决策（长度前缀 vs 分隔符、Cache-Aside vs 直查、线程池 vs IO 线程直处理、持锁超时 2s vs 10ms）均有量化对比验证。

---

## 精简版（简历直接可用）

> **Muduo 集群聊天服务器** | C++11、Muduo、MySQL、Redis | 独立开发
>
> 从零搭建的高并发集群聊天系统，7 层迭代：网络层→协议层→持久化→并发解耦→缓存重构→底层 Bug 修复→压测闭环。
>
> - 设计**长度前缀帧协议**（4字节大端头+载荷），粘包 O(n)→O(1)，根除 JSON 内含 `\n` 误切割 Bug
> - 实施 **Redis Cache-Aside 缓存 + hiredis 锁争用修复**（observer 超时 2s→10ms），登录 P50 **2011ms→25ms（80x）**，QPS **0.38→165.8（436x）**，成功率 20%→**100%**
> - 实现 **IO/业务线程分离架构**：FixedThreadPool + dispatch 模式 + MySQL 连接池（32连接非阻塞获取），QPS 提升 **4.6x**，P99 降低 **2.6x**
> - 自研 ChatBench/ConnBench 压测工具（5 场景、变并发梯度、分位数延迟+错误分类），单机支撑 **28,000+ 长连接**，注册 QPS **445**

---

## 关键词版

```
C++ Muduo Reactor 协议设计 粘包处理 长度前缀帧 线程池 MySQL连接池 Redis缓存 Cache-Aside hiredis 线程安全 锁争用 性能优化 压测 CMake
```

---

## 面试话术参考

**Q: 这个项目从头到尾怎么做的？**
A: 我是从零一层层加功能的。第一层 Muduo TCP 服务跑通收发消息。第二层发现分隔符粘包有 Bug——JSON 里嵌了 `\n` 会把消息切成两半，就设计了 4 字节长度前缀帧协议替代。第三层接 MySQL 做持久化，写连接池防 IO 线程阻塞，加 `mysql_real_escape_string` 防注入。第四层发现 IO 线程直接查数据库会卡整个事件循环，做了业务线程池把计算和 IO 解耦。第五层压测发现登录一次要 6+ 次 SQL，加了 Redis Cache-Aside 做热点缓存。第六层定位到 hiredis 的 `_sub_mutex` 锁争用 Bug——observer 线程持锁 2 秒等消息，100 个登录的 subscribe 全部排队，把超时降到 10ms 解决。第七层自研了压测工具做数据验证。这七层每一步都是有实际痛点驱动的，不是堆技术。

**Q: 粘包怎么处理的？**
A: 原来用 `\r\n` 分隔符，O(n) 扫描缓冲区的每个字节，而且 JSON 聊天内容里的换行符会被误判为消息边界。我换了长度前缀帧协议：每条消息前 4 字节大端 uint32_t 表示 body 长度。服务端 `onMessage` 里 `peekInt32` 读长度 → 判断 `readableBytes` 够不够 → 够了就 `retrieve` 跳过头部取走完整消息体。O(1) 定长读，不扫描内容。Redis pub/sub 通道不叠加帧头，因为 Redis 是消息队列天然有边界。

**Q: 登录从 2 秒优化到 25ms 怎么做到的？**
A: 两层优化。第一层是缓存：登录要查 user + friends JOIN + groups JOIN + 每组查成员 + offlineMsg，一次 6 次以上 SQL。我用 Redis Cache-Aside 缓存了 user/friends/groups 三个 Key，5 分钟 TTL，变更时精准失效。第二层是个隐蔽的锁争用 Bug：压测发现缓存全命中后还是要 2 秒，定位到 observer 线程的 `redisGetReply` 持着 `_sub_mutex` 阻塞最多 2 秒等 Redis 响应，高并发登录时的 `subscribe()` 全在排队等锁。把超时从 2 秒降到 10 毫秒就解决了。

**Q: 线程池怎么设计的？**
A: 基于条件变量的 FixedThreadPool，`hardware_concurrency` 个线程，底层 `deque` + `mutex` + 两个条件变量做有界阻塞队列。`submit` 用 `packaged_task` + `future` 支持异步带返回值。关键设计是 `dispatch()` 分发模式——有线程池时投递异步执行，没有时直接同步执行，方便 A/B 对比调试。业务逻辑在线程池跑完后，用 `conn->getLoop()->runInLoop()` 安全回写 IO 线程发响应。

**Q: hiredis 的坑怎么发现的？**
A: 加完缓存压测，热缓存命中后还是 2 秒，这就很奇怪了——MySQL 全跳过了啊。打日志发现卡在 `redis.subscribe()`。追进去看到 observer 线程在 `redisGetReply` 里阻塞，拿着 `_sub_mutex`，而 `subscribe` 也需要这把锁。原代码超时设了 2 秒，observer 最长持锁 2 秒，100 并发登录全排上了。改到 10ms 瞬间解决。这个 Bug 之前就有，只是被慢 MySQL 查询掩盖了——MySQL 查 2 秒，锁也等 2 秒，分不清是哪个慢。

**Q: 为什么自己写压测工具？**
A: 我的协议是自定义二进制帧（4 字节长度头），wrk/ab 不认识，发不了包。ChatBench 原生 socket 按帧协议构造消息，支持 5 种场景和变并发，输出 P50/P95/P99 分位数 + 错误分类，改场景不用重新编译。ConnBench 只建连不发数据，专门测连接数上限。

---

## 精简版（简历直接可用，5行）

> **Muduo 集群聊天服务器** | C++14、Muduo、MySQL、Redis、Protobuf | 独立开发
>
> 基于 Muduo Reactor 实现的高并发集群聊天系统，支持 JSON / Protobuf **双协议自适应**。
>
> - 设计**长度前缀帧协议**（4B大端头+1B格式标记），支持 JSON/Protobuf 双格式零开销切换，Protobuf 消息体积缩小 **50%**
> - 实施 **Redis Cache-Aside 缓存层**（user/friends/groups），热缓存登录 QPS 从 0.38 提升至 **165.8（436x）**，P50 从 2011ms 降至 **25ms（80x）**
> - 修复 hiredis `_sub_mutex` 锁争用：observer 超时 2s→10ms，100 并发登录成功率从 20% 恢复至 **100%**
> - 实现 MySQL 连接池（32连接非阻塞获取）+ 业务线程池（dispatch模式），线程池模式 QPS 提升 4.6x
> - 自研 ChatBench/ConnBench 压测工具，覆盖 5 种场景梯度并发测试，单机支撑 **28,000+ 长连接**

---

## 关键词版（招聘平台）

```
C++ Muduo Reactor Protobuf 双协议 高并发 线程池 MySQL连接池 Redis缓存 集群 协议设计 性能优化 CMake
```

---

## 面试话术参考

**Q: 粘包怎么处理的？为什么不用分隔符？**
A: 原来用 `\r\n` 分隔符扫描，O(n) 复杂度，而且 JSON 消息内容里的换行符会被误判为消息边界。我改成了长度前缀帧协议——每条消息前加 4 字节大端长度头，读 4 字节就知道消息边界在哪，O(1) 时间，彻底解决误切割。

**Q: 登录为什么慢？怎么优化的？**
A: 登录一次要查 6 次 MySQL（用户、好友 JOIN、群组 JOIN 及其成员）。我加了 Redis 缓存旁路，user/friends/groups 三个 key 缓存 5 分钟，变更时主动失效。另外发现一个隐蔽问题：observer 线程拿着 `_sub_mutex` 锁阻塞 2 秒等 Redis 响应，高并发时 subscribe 操作全排队。把超时降到 10ms 后，100 并发登录成功率从 20% 恢复到 100%。

**Q: 怎么压测的？**
A: 自己写了 ChatBench，C++ 原生实现，支持登录/注册/单聊/群聊/混合五种场景，可配并发数、请求总量、预热轮次。因为协议是自定义二进制帧，wrk/ab 这类 HTTP 工具用不了。ConnBench 专门测纯 TCP 建连上限。

**Q: 集群和分布式有什么区别？**
A: 我这个是集群——多个相同服务器实例通过 Redis pub/sub 做消息转发，每个实例功能完整。分布式是把不同功能拆到不同服务，有独立的服务发现和 RPC 调用。
