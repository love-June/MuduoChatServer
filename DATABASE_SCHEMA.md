# MuduoChatServer 数据库结构文档

## 基本信息

| 项目 | 值 |
|------|-----|
| 数据库类型 | MySQL |
| 数据库名 | `chat` |
| 字符集 | `utf8mb4` |
| 主机 | `127.0.0.1:3306` |
| 用户 | `root` |

---

## 数据库：`chat`

共 **5 张表**：

| 序号 | 表名 | 说明 |
|------|------|------|
| 1 | `user` | 用户表 |
| 2 | `friend` | 好友关系表 |
| 3 | `group` | 群组表 |
| 4 | `groupuser` | 群组成员表 |
| 5 | `offlinemessage` | 离线消息表 |

---

## 1. `user` — 用户表

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `id` | `INT` | PRIMARY KEY, AUTO_INCREMENT | 用户ID |
| `name` | `VARCHAR(50)` | UNIQUE, NOT NULL | 用户名 |
| `pwd` | `VARCHAR(50)` | NOT NULL | 密码 |
| `state` | `INT` | DEFAULT 0 | 在线状态：`0`=离线, `1`=在线 |

> **注意**：代码中 `User` 类的 `state` 字段是 `string` 类型（`"online"`/`"offline"`），但数据库存储的是 `INT`。在 `UserModel` 层做了映射转换。

### 建表 SQL

```sql
CREATE TABLE `user` (
    `id`    INT PRIMARY KEY AUTO_INCREMENT,
    `name`  VARCHAR(50) NOT NULL UNIQUE,
    `pwd`   VARCHAR(50) NOT NULL,
    `state` INT DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

---

## 2. `friend` — 好友关系表

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `userid` | `INT` | PRIMARY KEY (复合) | 用户ID |
| `friendid` | `INT` | PRIMARY KEY (复合) | 好友ID |

- **复合主键**：`(userid, friendid)`
- 添加好友时**双向插入**：`INSERT IGNORE INTO friend VALUES(A, B), (B, A)`

### 建表 SQL

```sql
CREATE TABLE `friend` (
    `userid`   INT NOT NULL,
    `friendid` INT NOT NULL,
    PRIMARY KEY (`userid`, `friendid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

---

## 3. `group` — 群组表

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `id` | `INT` | PRIMARY KEY, AUTO_INCREMENT | 群ID |
| `groupname` | `VARCHAR(50)` | NOT NULL | 群名称 |
| `groupdesc` | `VARCHAR(200)` | NOT NULL | 群描述 |

> **注意**：`group` 是 MySQL 保留字，SQL 中需用反引号包裹：`` `group` ``。

### 建表 SQL

```sql
CREATE TABLE `group` (
    `id`        INT PRIMARY KEY AUTO_INCREMENT,
    `groupname` VARCHAR(50) NOT NULL,
    `groupdesc` VARCHAR(200) NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

---

## 4. `groupuser` — 群组成员表

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `id` | `INT` | PRIMARY KEY, AUTO_INCREMENT | 记录ID |
| `groupid` | `INT` | NOT NULL | 群ID |
| `userid` | `INT` | NOT NULL | 用户ID |
| `grouprole` | `VARCHAR(20)` | DEFAULT `"member"` | 群内角色（如 `"creator"`, `"member"`） |

### 建表 SQL

```sql
CREATE TABLE `groupuser` (
    `id`        INT PRIMARY KEY AUTO_INCREMENT,
    `groupid`   INT NOT NULL,
    `userid`    INT NOT NULL,
    `grouprole` VARCHAR(20) DEFAULT 'member'
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

---

## 5. `offlinemessage` — 离线消息表

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `userid` | `INT` | NOT NULL | 接收者用户ID |
| `message` | `VARCHAR(1000)` | NOT NULL | 离线消息内容（JSON格式） |

- 用户上线后批量推送并**删除**该用户的所有离线消息。
- 消息内容是 **JSON 字符串**，包含发送者、消息体、时间等信息。

### 建表 SQL

```sql
CREATE TABLE `offlinemessage` (
    `userid`  INT NOT NULL,
    `message` VARCHAR(1000) NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

---

## ER 关系图

```
┌──────────────┐       ┌──────────────────┐
│     user     │       │  offlinemessage  │
├──────────────┤       ├──────────────────┤
│ id (PK)      │◄──────│ userid           │
│ name (UNI)   │       │ message          │
│ pwd          │       └──────────────────┘
│ state        │
└──────┬───────┘
       │
       │◄──────────┐
       │           │
┌──────┴───────┐   │   ┌──────────────────┐
│    friend    │   │   │    groupuser     │
├──────────────┤   │   ├──────────────────┤
│ userid (PK)  │   │   │ id (PK)          │
│ friendid(PK) ├───┘   │ groupid          │──► group
└──────────────┘       │ userid           │
                       │ grouprole        │
                       └──────────────────┘
                              │
                              ▼
                       ┌──────────────┐
                       │    group     │
                       ├──────────────┤
                       │ id (PK)      │
                       │ groupname    │
                       │ groupdesc    │
                       └──────────────┘
```

---

## 一键建库建表脚本

可以直接在 MySQL 中执行以下 SQL 初始化数据库：

```sql
-- 创建数据库
CREATE DATABASE IF NOT EXISTS `chat` DEFAULT CHARSET utf8mb4 COLLATE utf8mb4_general_ci;
USE `chat`;

-- 用户表
CREATE TABLE IF NOT EXISTS `user` (
    `id`    INT PRIMARY KEY AUTO_INCREMENT,
    `name`  VARCHAR(50) NOT NULL UNIQUE,
    `pwd`   VARCHAR(50) NOT NULL,
    `state` INT DEFAULT 0
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 好友关系表
CREATE TABLE IF NOT EXISTS `friend` (
    `userid`   INT NOT NULL,
    `friendid` INT NOT NULL,
    PRIMARY KEY (`userid`, `friendid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 群组表
CREATE TABLE IF NOT EXISTS `group` (
    `id`        INT PRIMARY KEY AUTO_INCREMENT,
    `groupname` VARCHAR(50) NOT NULL,
    `groupdesc` VARCHAR(200) NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 群组成员表
CREATE TABLE IF NOT EXISTS `groupuser` (
    `id`        INT PRIMARY KEY AUTO_INCREMENT,
    `groupid`   INT NOT NULL,
    `userid`    INT NOT NULL,
    `grouprole` VARCHAR(20) DEFAULT 'member'
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 离线消息表
CREATE TABLE IF NOT EXISTS `offlinemessage` (
    `userid`  INT NOT NULL,
    `message` VARCHAR(1000) NOT NULL
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```
