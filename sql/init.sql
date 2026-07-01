-- ============================================================
-- MuduoChatServer 数据库初始化脚本
-- ============================================================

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
