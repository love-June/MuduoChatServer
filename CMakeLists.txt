cmake_minimum_required(VERSION 3.5)
project(ChatServer)

# 编译选项
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_FLAGS ${CMAKE_CXX_FLAGS} -g)

# 可执行文件输出路径
set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)

# 头文件搜索路径
include_directories(${PROJECT_SOURCE_DIR}/include)
include_directories(${PROJECT_SOURCE_DIR}/include/server)
include_directories(${PROJECT_SOURCE_DIR}/include/server/db)
include_directories(${PROJECT_SOURCE_DIR}/include/server/model)
include_directories(${PROJECT_SOURCE_DIR}/include/server/redis)
include_directories(${PROJECT_SOURCE_DIR}/include/client)
include_directories(${PROJECT_SOURCE_DIR}/thirdparty)
include_directories(${PROJECT_SOURCE_DIR}/include/server/threadpool)

# MySQL 头文件
include_directories(/usr/include/mysql)

# Muduo 网络库（WSL 本地编译）
set(MUDUO_DIR $ENV{HOME}/release-install-cpp11)
include_directories(${MUDUO_DIR}/include)
link_directories(${MUDUO_DIR}/lib)

# 加载子目录
add_subdirectory(src)
add_subdirectory(example)