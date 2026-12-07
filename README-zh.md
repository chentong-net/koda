# Koda

[English](README.md) | 简体中文

> ❗ **安全警告：本项目不提供认证机制，禁止暴露到公网，仅限本地使用。仅供学习研究，未经安全审计，不保证生产环境可用。**

## 简介

Koda 是一个本地优先的编码 Agent 运行时，提供持久化会话、工具调用和流式事件服务。

当前主分支包含 Koda Core、Koda Tools 与 Koda Server。Core 负责 Agent 会话、模型调用和工具执行，Tools 提供可选的预制工具实现，Server 通过 HTTP 与 SSE 向外部客户端提供服务；本项目不包含客户端 UI。

Server 构建为可执行文件时会同时链接 Core 与 Tools；构建为静态库或动态库时不会捆绑 Tools，调用方可以选择预制工具实现或提供自己的工具实现。

## 核心功能

- 工作区与会话管理，会话内容持久化保存
- 支持 OpenAI 兼容模型配置与连接测试
- 通过 SSE 流式返回 Agent 文本、推理和工具调用事件
- 文件读取、搜索、编辑、命令执行与联网工具
- 工具权限审批和运行中的用户提问
- 任务、待办、上下文压缩与断线续传

## 快速开始

### 环境要求

- CMake 3.20 或更高版本
- C++17

依赖库随项目提供。默认构建会通过 Git submodule 编译 OpenSSL，并启用基于 cpp-httplib 的默认出站 HTTP 客户端。

启用默认 OpenSSL 构建设置时，如果尚未初始化 submodule，请先执行：

```bash
git submodule update --init --recursive
```

### 构建

在项目根目录执行：

```bash
cmake -S . -B build
cmake --build build --parallel
```

`KODA_ENABLE_OPENSSL` 默认为 `ON`。宿主已经提供自己的 `HttpClient`、不需要默认出站客户端时，可以关闭 OpenSSL：

```bash
cmake -S . -B build-no-openssl -DKODA_ENABLE_OPENSSL=OFF
cmake --build build-no-openssl --parallel
```

关闭后不会构建或链接 OpenSSL，也不会编译 `HttplibHttpClient`。Server 仍保留普通 HTTP 与 SSE 的服务实现，但 Core 和 Server 的出站请求必须通过 `CoreOptions` 注入客户端实现。默认的 `koda_server` 可执行程序没有内置平台客户端，因此该构建需要由宿主通过 `koda_server::start` 注入后再启动；未注入时会在 Core 构造阶段返回明确错误。

### 启动

从项目根目录启动 Server：

```bash
./build/server/koda_server
```

Server 默认监听端口 `8080`。首次启动会在当前工作目录生成 `koda_server_config.toml`。

运行数据默认保存在：

```text
$HOME/koda/.koda
```

### 配置

编辑当前工作目录下的 `koda_server_config.toml`：

```toml
[server]
host = "127.0.0.1"
port = 8080
cors_origin = "*"
log_level = "info"
```

### 自定义对外 HTTP 客户端

Core 的对外 HTTP 请求统一通过可注入的 `HttpClient` 发送。启用 OpenSSL 时，默认工厂创建 `HttplibHttpClient`；嵌入式调用方可以在构造 Core 前提供自己的实现：

```cpp
koda::CoreOptions options;
options.http_client_factory = [] {
  return std::make_unique<MyHttpClient>();
};

koda::Core core(std::move(options));
```

工厂会为每个请求创建一次客户端，并可能被并发调用。自定义实现必须通过回调增量交付响应数据，并响应请求取消。相同配置可以作为 `koda_server::start` 的第二个参数传入。

### 自定义图片服务

Core 默认注册 Base64 与 DeepSeek Files 图片服务。嵌入式宿主可以在 Server 开始接收请求前追加其他 `koda::ImageService`：

```cpp
koda_server::start([](koda_server::KodaServer& server) {
  server.config_image_service(make_custom_image_service(config));
});
```

自定义实现提供唯一的 `platform` 标识、`display_name` 和 `prepare()`。已注册平台会出现在 `GET /api/images/platforms` 中；图片请求根据 `platform` 选择对应实现。重复的平台标识会在配置阶段被拒绝。

## API 文档

[完整 API 文档](doc/api-docs.md)
