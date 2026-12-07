# Koda

English | [简体中文](README-zh.md)

> ❗ **Security warning: This project does not provide an authentication mechanism. Do not expose it to the public internet; use it locally only. It is intended solely for learning and research. It has not been security-audited and is not guaranteed to be suitable for production use.**

## Introduction

Koda is a local-first coding agent runtime that provides persistent sessions, tool execution, and streaming event services.

The current main branch contains Koda Core, Koda Tools, and Koda Server. Core handles agent sessions, model calls, and tool execution, Tools provides optional prebuilt tool implementations, and Server exposes its services to external clients through HTTP and SSE. This project does not include a client UI.

When Server is built as an executable, it links both Core and Tools. Static and shared Server libraries do not bundle Tools; their callers can choose prebuilt tools or provide their own implementations.

## Core Features

- Workspace and session management with persistent session data
- OpenAI-compatible model configuration and connection testing
- Streaming agent text, reasoning, and tool-call events over SSE
- File reading, search, editing, command execution, and web tools
- Tool permission approval and in-run user questions
- Tasks, todos, context compaction, and resumable event streams

## Quick Start

### Requirements

- CMake 3.20 or later
- C++17

Dependencies are bundled with the project. The default build compiles OpenSSL from the Git submodule and enables the cpp-httplib-based default outbound HTTP client.

When the default OpenSSL build is enabled, initialize the submodule if needed:

```bash
git submodule update --init --recursive
```

### Build

From the project root:

```bash
cmake -S . -B build
cmake --build build --parallel
```

`KODA_ENABLE_OPENSSL` defaults to `ON`. Hosts that provide their own `HttpClient` and do not need the default outbound client can disable OpenSSL:

```bash
cmake -S . -B build-no-openssl -DKODA_ENABLE_OPENSSL=OFF
cmake --build build-no-openssl --parallel
```

The disabled configuration does not build or link OpenSSL and does not compile `HttplibHttpClient`. Server retains its plain HTTP and SSE service implementation, but Core and Server outbound requests require an injected client through `CoreOptions`. The default `koda_server` executable does not embed a platform client, so this configuration must be started by a host that injects one through `koda_server::start`; construction fails with a clear error when no implementation is supplied.

### Run

Start Server from the project root:

```bash
./build/server/koda_server
```

Server listens on port `8080` by default. On first startup, it creates `koda_server_config.toml` in the current working directory.

Runtime data is stored by default in:

```text
$HOME/koda/.koda
```

### Configuration

Edit `koda_server_config.toml` in the current working directory:

```toml
[server]
host = "127.0.0.1"
port = 8080
cors_origin = "*"
log_level = "info"
```

### Custom outbound HTTP client

Core routes outbound HTTP requests through an injectable `HttpClient`. With OpenSSL enabled, the default factory creates a `HttplibHttpClient`; embedded callers can provide their own implementation before constructing Core:

```cpp
koda::CoreOptions options;
options.http_client_factory = [] {
  return std::make_unique<MyHttpClient>();
};

koda::Core core(std::move(options));
```

The factory is called once per request and may run concurrently. Implementations must deliver response data incrementally through the callback and honor request cancellation. The same options can be passed as the second argument to `koda_server::start`.

### Custom image services

Core registers the Base64 and DeepSeek Files image services by default. An embedded host can add another `koda::ImageService` before Server starts accepting requests:

```cpp
koda_server::start([](koda_server::KodaServer& server) {
  server.config_image_service(make_custom_image_service(config));
});
```

The implementation provides a unique `platform` identifier, a `display_name`, and `prepare()`. Registered platforms are included in `GET /api/images/platforms`; image requests select the implementation by their `platform` value. Duplicate platform identifiers are rejected during configuration.

## API Documentation

[Complete API documentation](doc/api-docs.md)
