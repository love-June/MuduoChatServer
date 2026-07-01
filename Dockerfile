FROM ubuntu:22.04

WORKDIR /app

# 只安装运行时依赖（不需要编译！）
RUN apt-get update && apt-get install -y \
    libmysqlclient-dev \
    libboost-all-dev \
    libhiredis-dev \
    && rm -rf /var/lib/apt/lists/*

# 直接拷贝你本地已经编译好的 bin 目录（关键！）
COPY bin/ /app/bin/
COPY include/ /app/include/
COPY thirdparty/ /app/thirdparty/

# 暴露端口
EXPOSE 8000

# 直接运行！
CMD ["/app/bin/ChatServer", "0.0.0.0", "8000"]