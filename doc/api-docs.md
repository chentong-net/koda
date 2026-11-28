# Koda Server API 文档

本文档描述当前 Koda Server 提供的 HTTP 与 Server-Sent Events（SSE）接口。接口定义、字段、默认值、状态码和示例均以当前源码实现为准。

## 目录

- [通用约定](#通用约定)
- [共享数据模型](#共享数据模型)
- [接口总览](#接口总览)
- [Agent 接口](#agent-接口)
- [工作区接口](#工作区接口)
- [模型配置接口](#模型配置接口)
- [提示词配置接口](#提示词配置接口)
- [图片接口](#图片接口)
- [会话接口](#会话接口)
- [SSE 事件参考](#sse-事件参考)
- [典型调用流程](#典型调用流程)

## 通用约定

### 服务地址

Server 默认监听 `127.0.0.1:8080`，本文件中的接口路径均以 `/api` 开头。默认 Base URL 为：

```text
http://127.0.0.1:8080/api
```

监听地址、端口和 CORS 来源可在 Server 工作目录下的 `koda_server_config.toml` 中配置：

```toml
[server]
host = "127.0.0.1"
port = 8080
cors_origin = "*"
log_level = "info"
```

以下示例使用环境变量表示 Base URL：

```bash
export KODA_API_BASE='http://127.0.0.1:8080/api'
```

### 请求格式

- JSON 接口使用 `Content-Type: application/json`。
- JSON 请求体和响应体均使用 UTF-8。
- JSON 请求体必须是对象；空请求体或非对象 JSON 会返回 `422 validation_error`。
- 单个 HTTP 请求体上限为 `64 MiB`。
- 路径参数允许字符集为 `[A-Za-z0-9_-]`。调用方应将 ID 视为不透明字符串，不要依赖其业务含义。
- 当前接口没有应用层认证。Server 默认仅监听本机；如需开放到其他主机，必须在网络层增加访问控制和 TLS，并设置受限的 `cors_origin`。

### 响应格式

成功响应统一使用以下结构：

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

字段说明：

| 字段 | 类型 | 说明 |
|---|---|---|
| `code` | integer | 业务结果码。成功固定为 `0`。 |
| `message` | string | 成功时固定为 `SUCCESS`。 |
| `data` | any | 接口数据。没有返回数据时为空对象 `{}`。 |

错误响应统一使用以下结构：

```json
{
  "code": -1,
  "errorCode": "validation_error",
  "message": "请求体不能为空"
}
```

字段说明：

| 字段 | 类型 | 说明 |
|---|---|---|
| `code` | integer | 失败固定为 `-1`。 |
| `errorCode` | string | 稳定的机器可读错误分类。 |
| `message` | string | 可读错误原因。调用方不应依赖具体文案做流程判断。 |

### HTTP 状态码与错误码

| HTTP 状态码 | `errorCode` | 含义 |
|---|---|---|
| `200 OK` | 无 | 查询、更新、删除或测试完成。 |
| `201 Created` | 无 | 资源创建完成。 |
| `202 Accepted` | 无 | 输入已接收，后续结果通过查询或 SSE 获取。 |
| `204 No Content` | 无 | CORS 预检请求完成。 |
| `400 Bad Request` | `bad_request` | HTTP 请求格式不合法。 |
| `404 Not Found` | `not_found` | 资源、会话或未知接口不存在。 |
| `405 Method Not Allowed` | `method_not_allowed` | 当前路径不支持该 HTTP 方法。 |
| `409 Conflict` | `conflict` | 资源当前状态不允许执行该操作，例如会话运行中修改配置。 |
| `413 Payload Too Large` | `payload_too_large` | 请求体超过 `64 MiB`。 |
| `422 Unprocessable Entity` | `validation_error` | 参数、业务结构或状态校验失败。 |
| `502 Bad Gateway` | `bad_gateway` / `image_error` | 上游模型或图片服务异常。 |
| `500 Internal Server Error` | `internal_error` | 未预期的服务端错误。 |

通用错误示例：

```json
{
  "code": -1,
  "errorCode": "not_found",
  "message": "会话不存在"
}
```

```json
{
  "code": -1,
  "errorCode": "validation_error",
  "message": "pinned 必须是布尔值"
}
```

### 通用响应头

| 响应头 | 说明 |
|---|---|
| `Content-Type` | JSON 为 `application/json; charset=utf-8`；SSE 为 `text/event-stream; charset=utf-8`。 |
| `Access-Control-Allow-Origin` | 取自 Server 配置中的 `cors_origin`，默认 `*`。 |
| `X-Content-Type-Options` | 固定为 `nosniff`。 |
| `Cache-Control` | 普通成功响应默认 `no-store`；SSE 为 `no-cache, no-transform`。 |
| `X-Accel-Buffering` | SSE 响应为 `no`。 |

### CORS 预检

任意 `/api/*` 路径均支持 `OPTIONS`：

```bash
curl --request OPTIONS \
  --url "$KODA_API_BASE/sessions" \
  --header 'Origin: http://localhost:3000' \
  --header 'Access-Control-Request-Method: POST'
```

响应状态为 `204 No Content`，主要响应头如下：

```http
Access-Control-Allow-Origin: *
Access-Control-Allow-Methods: GET,POST,PUT,PATCH,DELETE,OPTIONS
Access-Control-Allow-Headers: Content-Type,Accept
Access-Control-Max-Age: 86400
```

### ID、时间和顺序

- 会话 ID 形如 `ses_<24 位十六进制>`。
- 工作区 ID 形如 `ws_<24 位十六进制>`。
- 输入、消息、审批和问题请求 ID 分别使用 `in_`、`msg_`、`per_`、`q_` 前缀。
- 模型配置和自定义提示词配置 ID 为 32 位十六进制字符串。
- `createdAt`、`updatedAt`、`pinnedAt`、事件 `timestamp` 和 `latencyMs` 均为毫秒。
- SSE 事件的 `seq` 在单个会话内单调递增，可作为断线续传游标。
- 会话列表先返回置顶会话（`pinnedAt` 较新者优先），其余按 `updatedAt` 降序。
- 工作区列表先返回默认工作区；其余置顶工作区按 `pinnedAt` 降序，未置顶工作区按 `createdAt` 升序。

## 共享数据模型

### Session

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 会话 ID。 |
| `title` | string | 会话标题。 |
| `directory` | string | 会话工作目录的绝对、规范化路径。 |
| `agent` | string | Agent ID，当前为 `build`。 |
| `modelConfigID` | string | 当前模型配置 ID。 |
| `promptProfileID` | string | 当前提示词配置 ID。 |
| `model` | string | 当前上游模型名称。 |
| `reasoningEffort` | string | 可选。当前思考强度；未设置时不返回该字段。 |
| `compactionReasoningEffort` | string | 压缩思考强度。未显式设置时返回 `default`。 |
| `createdAt` | integer | 创建时间，毫秒。 |
| `updatedAt` | integer | 最近更新时间，毫秒。 |
| `pinnedAt` | integer | 可选。置顶时间，毫秒；未置顶时不返回该字段。 |
| `usage` | object | 累计 token 用量。 |
| `todos` | array | 当前待办列表。 |

`usage` 对象：

| 字段 | 类型 | 说明 |
|---|---|---|
| `input` | integer | 输入 token 数。 |
| `output` | integer | 输出 token 数。 |
| `reasoning` | integer | 推理 token 数。 |
| `cacheRead` | integer | 缓存读取 token 数。 |
| `cacheWrite` | integer | 缓存写入 token 数。 |

`todos` 数组元素：

| 字段 | 类型 | 说明 |
|---|---|---|
| `content` | string | 待办内容。 |
| `status` | string | `pending`、`in_progress` 或 `completed`。 |

完整示例：

```json
{
  "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
  "title": "修复登录接口",
  "directory": "/Users/example/project",
  "agent": "build",
  "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
  "promptProfileID": "coding",
  "reasoningEffort": "high",
  "compactionReasoningEffort": "default",
  "model": "deepseek-v4",
  "createdAt": 1795910400000,
  "updatedAt": 1795910460000,
  "pinnedAt": 1795910420000,
  "usage": {
    "input": 1280,
    "output": 640,
    "reasoning": 320,
    "cacheRead": 512,
    "cacheWrite": 128
  },
  "todos": [
    {
      "content": "定位登录失败原因",
      "status": "completed"
    },
    {
      "content": "补充回归验证",
      "status": "in_progress"
    }
  ]
}
```

### Workspace

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 工作区 ID。 |
| `name` | string | 工作区名称。默认工作区固定为 `默认工作区`。 |
| `directory` | string | 工作目录的绝对、规范化路径。 |
| `createdAt` | integer | 创建时间，毫秒。 |
| `updatedAt` | integer | 最近更新时间，毫秒。 |
| `pinnedAt` | integer | 可选。置顶时间，毫秒。 |

```json
{
  "id": "ws_7c1f4e8a9b2d4c6e8f0a1b3c",
  "name": "project",
  "directory": "/Users/example/project",
  "createdAt": 1795910400000,
  "updatedAt": 1795910460000,
  "pinnedAt": 1795910410000
}
```

### ModelConfigSummary

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 模型配置 ID。 |
| `revision` | integer | 配置修订号，每次更新递增。 |
| `name` | string | 配置名称。 |
| `model` | string | 上游模型名称。 |
| `contextWindow` | integer | 上下文窗口 token 数。 |
| `maxOutputTokens` | integer | 最大输出 token 数。 |
| `supportedReasoningEfforts` | array | 支持的思考强度列表。 |
| `hasApiKey` | boolean | 是否已配置主 API Key，不返回密钥内容。 |
| `hasExtraHeaders` | boolean | 是否已配置附加请求头，不返回请求头内容。 |
| `createdAt` | integer | 创建时间，毫秒。 |
| `updatedAt` | integer | 最近更新时间，毫秒。 |

### ModelConfigDetail

`ModelConfigDetail` 包含全部 `ModelConfigSummary` 字段，并增加：

| 字段 | 类型 | 说明 |
|---|---|---|
| `baseUrl` | string | OpenAI 兼容接口地址。 |
| `temperature` | number | 可选。采样温度。 |
| `webSearchProvider` | string | 可选。联网搜索服务商。 |
| `hasWebSearchApiKey` | boolean | 是否配置了联网搜索 API Key。 |
| `webFetchProvider` | string | 可选。网页抓取服务商。 |
| `hasWebFetchApiKey` | boolean | 是否配置了网页抓取 API Key。 |
| `webTimeoutMs` | integer | 联网请求超时，毫秒。 |
| `webMaxResponseBytes` | integer | 联网响应最大字节数。 |

完整示例：

```json
{
  "id": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
  "revision": 2,
  "name": "DeepSeek 主模型",
  "model": "deepseek-v4",
  "contextWindow": 128000,
  "maxOutputTokens": 8192,
  "supportedReasoningEfforts": [
    "none",
    "low",
    "medium",
    "high"
  ],
  "hasApiKey": true,
  "hasExtraHeaders": false,
  "createdAt": 1795910400000,
  "updatedAt": 1795910460000,
  "baseUrl": "https://api.deepseek.com/v1",
  "temperature": 0.2,
  "webSearchProvider": "tavily",
  "hasWebSearchApiKey": true,
  "webFetchProvider": "tavily",
  "hasWebFetchApiKey": true,
  "webTimeoutMs": 30000,
  "webMaxResponseBytes": 8388608
}
```

### PromptProfileSummary 与 PromptProfileDetail

`PromptProfileSummary`：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 提示词配置 ID。 |
| `name` | string | 配置名称。 |
| `description` | string | 可选。配置描述。 |
| `createdAt` | integer | 创建时间，毫秒。 |
| `updatedAt` | integer | 最近更新时间，毫秒。 |

`PromptProfileDetail` 包含全部摘要字段，并增加：

| 字段 | 类型 | 说明 |
|---|---|---|
| `systemPrompt` | string | 主系统提示词。 |
| `compactionSystemPrompt` | string | 上下文压缩系统提示词。 |
| `compactionHeadings` | array | 压缩摘要必须包含的标题列表。 |

完整示例：

```json
{
  "id": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
  "name": "代码审查",
  "description": "用于代码审查场景的提示词配置",
  "createdAt": 1795910400000,
  "updatedAt": 1795910460000,
  "systemPrompt": "你是代码审查助手，先理解改动，再给出有证据支撑的问题。",
  "compactionSystemPrompt": "将对话压缩为结构化的代码审查工作记忆。",
  "compactionHeadings": [
    "审查目标",
    "发现的问题",
    "待确认事项",
    "下一步"
  ]
}
```

### Message

`GET /api/sessions/{sessionID}/messages` 返回按时间顺序排列的消息数组。不同角色的结构如下。

通用字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 消息 ID。 |
| `role` | string | 角色：`user`、`assistant`、`system` 或 `compaction`。 |
| `createdAt` | integer | 创建时间，毫秒。 |

用户消息额外字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `content` | array | 输入内容片段。文本片段为 `{"type":"text","text":"..."}`。图片接口生成的 `image_url` 或 `file` 片段可原样放入该数组。 |

助手消息额外字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `model` | string | 生成该消息的模型。 |
| `parts` | array | 文本、推理和工具调用片段。 |
| `finish` | string | 结束原因，如 `stop`、`length`、`tool_calls`、`interrupted`、`overflow`、`error` 或 `declined`。 |
| `completedAt` | integer | 完成时间，毫秒。 |
| `usage` | object | 可选。该消息 token 用量。 |
| `error` | string | 可选。异常结束原因。 |

助手消息 `parts` 类型：

```json
{
  "type": "text",
  "text": "已完成修改。"
}
```

```json
{
  "type": "reasoning",
  "text": "先检查入口文件和调用链。"
}
```

```json
{
  "type": "tool",
  "callID": "call_01",
  "name": "read",
  "input": {
    "filePath": "src/main.cpp"
  },
  "state": {
    "status": "pending"
  }
}
```

工具成功状态：

```json
{
  "status": "success",
  "output": "文件内容摘要",
  "content": [
    {
      "type": "text",
      "text": "文件内容"
    }
  ],
  "outputPaths": [],
  "metadata": {}
}
```

工具失败状态：

```json
{
  "status": "error",
  "error": "文件不存在",
  "metadata": {
    "failureKind": "not_found"
  }
}
```

系统消息额外字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `text` | string | 系统上下文变更文本。 |

压缩消息额外字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `text` | string | 对话摘要。 |
| `recentMessageIDs` | array | 压缩后仍保留的近期消息 ID。 |

完整消息列表示例：

```json
[
  {
    "id": "msg_1a2b3c4d5e6f7a8b9c0d1e2f",
    "role": "user",
    "createdAt": 1795910401000,
    "content": [
      {
        "type": "text",
        "text": "修复登录接口失败问题"
      }
    ]
  },
  {
    "id": "msg_2b3c4d5e6f7a8b9c0d1e2f3a",
    "role": "assistant",
    "model": "deepseek-v4",
    "createdAt": 1795910402000,
    "parts": [
      {
        "type": "text",
        "text": "我先阅读登录接口和测试。"
      },
      {
        "type": "tool",
        "callID": "call_01",
        "name": "read",
        "input": {
          "filePath": "src/auth.cpp"
        },
        "state": {
          "status": "success",
          "output": "已读取文件",
          "content": [
            {
              "type": "text",
              "text": "bool validate_token(...)"
            }
          ],
          "outputPaths": [],
          "metadata": {}
        }
      }
    ],
    "finish": "stop",
    "completedAt": 1795910404000,
    "usage": {
      "input": 300,
      "output": 80,
      "reasoning": 20,
      "cacheRead": 0,
      "cacheWrite": 0
    }
  }
]
```

### Task

`GET /api/sessions/{sessionID}/task` 中的任务对象用于表示 Agent 当前任务契约、阶段、预算和结果。

| 字段 | 类型 | 说明 |
|---|---|---|
| `version` | integer | 任务结构版本，当前为 `1`。 |
| `contract` | object | 任务契约。 |
| `phase` | string | 当前阶段：`investigate`、`execute`、`clarify`、`blocked` 或 `finalize`。 |
| `changedPaths` | array | 已修改或新建的文件路径。 |
| `toolCalls` | integer | 已执行工具调用数。 |
| `repeatedToolCalls` | integer | 连续重复工具调用数。 |
| `todoRevision` | integer | 待办列表修订计数。 |
| `lastTodoUpdateToolCall` | integer | 最近更新待办时的工具调用序号。 |
| `lastToolSignature` | string | 可选。最近工具调用签名。 |
| `lastObservation` | string | 可选。最近一次执行观察。 |
| `budget` | object | 步数预算。 |
| `createdAt` | integer | 创建时间，毫秒。 |
| `updatedAt` | integer | 更新时间，毫秒。 |
| `outcome` | object | 可选。任务结束后返回。 |

`contract` 对象：

| 字段 | 类型 | 说明 |
|---|---|---|
| `goal` | string | 用户目标。 |
| `kind` | string | `fix`、`investigate`、`answer` 或 `implement`。 |
| `acceptance` | array | 验收条件。 |
| `constraints` | array | 约束条件。 |

`budget` 对象：

| 字段 | 类型 | 说明 |
|---|---|---|
| `softSteps` | integer | 软步数上限。 |
| `hardSteps` | integer | 硬步数上限。 |
| `checkpointSteps` | integer | 每个步骤窗口的大小。 |
| `totalSteps` | integer | 累计模型步骤数。 |
| `usedSteps` | integer | 当前窗口已用步骤数。 |
| `exhausted` | boolean | 当前窗口是否耗尽。 |
| `extensions` | integer | 已扩展窗口次数。 |

`outcome` 对象：

| 字段 | 类型 | 说明 |
|---|---|---|
| `status` | string | `success`、`partial`、`blocked` 或 `cancelled`。 |
| `summary` | string | 结果摘要。 |
| `completed` | array | 已完成事项。 |
| `remaining` | array | 剩余事项。 |
| `changedPaths` | array | 修改过的文件。 |
| `timestamp` | integer | 完成时间，毫秒。 |

完整示例：

```json
{
  "version": 1,
  "contract": {
    "goal": "修复登录接口失败问题",
    "kind": "fix",
    "acceptance": [
      "定位问题并完成必要修改。"
    ],
    "constraints": [
      "只做完成任务所必需的工作，保留用户已有修改。"
    ]
  },
  "phase": "finalize",
  "changedPaths": [
    "src/auth.cpp"
  ],
  "toolCalls": 4,
  "repeatedToolCalls": 0,
  "todoRevision": 2,
  "lastTodoUpdateToolCall": 3,
  "lastToolSignature": "read:src/auth.cpp",
  "lastObservation": "已找到空 token 未提前返回的问题",
  "budget": {
    "softSteps": 21,
    "hardSteps": 30,
    "checkpointSteps": 30,
    "totalSteps": 3,
    "usedSteps": 3,
    "exhausted": false,
    "extensions": 0
  },
  "createdAt": 1795910401000,
  "updatedAt": 1795910460000,
  "outcome": {
    "status": "success",
    "summary": "已修复空 token 校验并补充错误处理。",
    "completed": [
      "完成用户请求",
      "修改 1 个文件"
    ],
    "remaining": [],
    "changedPaths": [
      "src/auth.cpp"
    ],
    "timestamp": 1795910460000
  }
}
```

### PermissionRequest

待审批请求对象由 SSE 事件 `permission.asked` 投影得到，并包含事件通用字段。

| 字段 | 类型 | 说明 |
|---|---|---|
| `seq` | integer | 事件序号。 |
| `sessionID` | string | 会话 ID。 |
| `type` | string | 固定为 `permission.asked`。 |
| `timestamp` | integer | 事件时间，毫秒。 |
| `requestID` | string | 审批请求 ID。 |
| `callID` | string | 对应工具调用 ID。 |
| `action` | string | 待授权动作，如 `read`、`edit`、`bash`。 |
| `resources` | array | 待访问资源。 |
| `save` | array | 选择 `always` 时可保存的授权模式。 |

```json
{
  "seq": 18,
  "sessionID": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
  "type": "permission.asked",
  "timestamp": 1795910418000,
  "requestID": "per_8d7c6b5a4f3e2d1c0b9a8f7e",
  "callID": "call_01",
  "action": "bash",
  "resources": [
    "npm test"
  ],
  "save": [
    "npm test"
  ]
}
```

### QuestionRequest 与 Answer

`QuestionRequest`：

| 字段 | 类型 | 说明 |
|---|---|---|
| `seq` | integer | 事件序号。 |
| `sessionID` | string | 会话 ID。 |
| `type` | string | 固定为 `question.asked`。 |
| `timestamp` | integer | 事件时间，毫秒。 |
| `requestID` | string | 提问请求 ID。 |
| `source` | string | `tool` 或 `checkpoint`。 |
| `title` | string | 请求标题。 |
| `callID` | string | 可选。工具调用 ID；步骤窗口确认等系统问题可能没有该字段。 |
| `questions` | array | 问题列表。 |

每个问题：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 问题 ID，同一请求内唯一。 |
| `header` | string | 简短标题。 |
| `question` | string | 完整问题。 |
| `multiple` | boolean | 可选。是否允许多选，默认 `false`。 |
| `options` | array | 至少一个选项。 |
| `options[].label` | string | 选项标签。 |
| `options[].description` | string | 可选。选项说明。 |

回答对象：

| 字段 | 类型 | 说明 |
|---|---|---|
| `questionID` | string | 对应问题 ID。 |
| `selected` | array | 已选选项标签。允许为空字符串数组。 |
| `custom` | string | 可选。自由输入。 |
| `skipped` | boolean | 可选。是否跳过该问题。 |

回答约束：

- `answers` 必须覆盖请求中的所有问题，每个问题只能回答一次。
- 单选题最多选择一个 `selected` 标签。
- 非跳过回答必须至少包含一个选项或非空 `custom`。
- 单选题不能同时提交选项和非空 `custom`。

```json
{
  "seq": 22,
  "sessionID": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
  "type": "question.asked",
  "timestamp": 1795910422000,
  "requestID": "q_a4b5c6d7e8f90123456789ab",
  "source": "tool",
  "title": "需要你的确认",
  "callID": "call_02",
  "questions": [
    {
      "id": "q0",
      "header": "实现方案",
      "question": "选择本次修复采用的方案。",
      "multiple": false,
      "options": [
        {
          "label": "最小修复",
          "description": "只修改失败分支"
        },
        {
          "label": "同时重构",
          "description": "扩大修改范围"
        }
      ]
    }
  ]
}
```

## 接口总览

| 分组 | 方法 | 路径 | 成功状态 | 说明 |
|---|---|---|---|---|
| Agent | `GET` | `/api/agents` | `200` | 列出可用 Agent。 |
| 工作区 | `GET` | `/api/workspaces` | `200` | 列出工作区。 |
| 工作区 | `POST` | `/api/workspaces` | `201` | 添加工作区。 |
| 工作区 | `GET` | `/api/workspaces/{workspaceID}` | `200` | 获取工作区。 |
| 工作区 | `PATCH` | `/api/workspaces/{workspaceID}` | `200` | 重命名或置顶工作区。 |
| 工作区 | `DELETE` | `/api/workspaces/{workspaceID}` | `200` | 删除工作区及所属会话。 |
| 模型配置 | `GET` | `/api/model-configs` | `200` | 列出模型配置。 |
| 模型配置 | `POST` | `/api/model-configs` | `201` | 创建模型配置。 |
| 模型配置 | `POST` | `/api/model-config-tests` | `200` | 测试未保存的模型配置。 |
| 模型配置 | `GET` | `/api/model-configs/{modelConfigID}` | `200` | 获取模型配置。 |
| 模型配置 | `PUT` | `/api/model-configs/{modelConfigID}` | `200` | 更新模型配置。 |
| 模型配置 | `DELETE` | `/api/model-configs/{modelConfigID}` | `200` | 删除模型配置。 |
| 模型配置 | `POST` | `/api/model-configs/{modelConfigID}/tests` | `200` | 测试已保存的模型配置。 |
| 提示词配置 | `GET` | `/api/prompt-profiles` | `200` | 列出提示词配置。 |
| 提示词配置 | `POST` | `/api/prompt-profiles` | `201` | 创建提示词配置。 |
| 提示词配置 | `GET` | `/api/prompt-profiles/{promptProfileID}` | `200` | 获取提示词配置。 |
| 提示词配置 | `PUT` | `/api/prompt-profiles/{promptProfileID}` | `200` | 替换自定义提示词配置。 |
| 提示词配置 | `DELETE` | `/api/prompt-profiles/{promptProfileID}` | `200` | 删除自定义提示词配置。 |
| 图片 | `GET` | `/api/images/platforms` | `200` | 列出图片平台。 |
| 图片 | `POST` | `/api/images` | `200` | 将本地图片转换为模型内容片段。 |
| 会话 | `GET` | `/api/sessions` | `200` | 列出会话。 |
| 会话 | `POST` | `/api/sessions` | `201` | 创建会话。 |
| 会话 | `DELETE` | `/api/sessions` | `200` | 批量删除会话。 |
| 会话 | `GET` | `/api/sessions/{sessionID}` | `200` | 获取会话。 |
| 会话 | `PATCH` | `/api/sessions/{sessionID}` | `200` | 重命名或置顶会话。 |
| 会话 | `DELETE` | `/api/sessions/{sessionID}` | `200` | 删除会话。 |
| 会话 | `GET` | `/api/sessions/{sessionID}/messages` | `200` | 获取投影后的消息列表。 |
| 会话 | `GET` | `/api/sessions/{sessionID}/task` | `200` | 获取当前任务状态。 |
| 会话 | `PATCH` | `/api/sessions/{sessionID}/configuration` | `200` | 修改会话运行配置。 |
| 会话 | `POST` | `/api/sessions/{sessionID}/prompts` | `202` | 提交用户输入。 |
| 会话 | `DELETE` | `/api/sessions/{sessionID}/run` | `200` | 中断当前回合。 |
| 会话 | `GET` | `/api/sessions/{sessionID}/events` | `200` | 订阅会话 SSE 事件流。 |
| 会话 | `GET` | `/api/sessions/{sessionID}/permissions` | `200` | 获取待审批请求。 |
| 会话 | `PATCH` | `/api/sessions/{sessionID}/permissions/{requestID}` | `200` | 回复审批请求。 |
| 会话 | `GET` | `/api/sessions/{sessionID}/questions` | `200` | 获取待回答问题。 |
| 会话 | `PATCH` | `/api/sessions/{sessionID}/questions/{requestID}` | `200` | 回答问题。 |

## Agent 接口

### 列出 Agent

`GET /api/agents`

返回 Server 当前注册的 Agent。当前仅包含 `build`。

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/agents" \
  --header 'Accept: application/json'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "id": "build",
      "description": "默认编码助手，可以读写文件、执行命令并管理任务进度"
    }
  ]
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。

## 工作区接口

### 列出工作区

`GET /api/workspaces`

列出默认工作区、已保存工作区以及由会话目录推导出的工作区。默认工作区始终排在第一位。

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/workspaces"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "id": "ws_0a1b2c3d4e5f60718293a4b5",
      "name": "默认工作区",
      "directory": "/Users/example/koda",
      "createdAt": 1795910400000,
      "updatedAt": 1795910400000
    },
    {
      "id": "ws_7c1f4e8a9b2d4c6e8f0a1b3c",
      "name": "project",
      "directory": "/Users/example/project",
      "createdAt": 1795910405000,
      "updatedAt": 1795910460000,
      "pinnedAt": 1795910410000
    }
  ]
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。

### 添加工作区

`POST /api/workspaces`

将本地目录添加到工作区列表。路径支持 `~` 展开，并会被解析为绝对、规范化路径。

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `directory` | string | 是 | 已存在的目录路径；纯空白无效。 |

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/workspaces" \
  --header 'Content-Type: application/json' \
  --data '{
    "directory": "/Users/example/project"
  }'
```

#### 成功响应

状态：`201 Created`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ws_7c1f4e8a9b2d4c6e8f0a1b3c",
    "name": "project",
    "directory": "/Users/example/project",
    "createdAt": 1795910405000,
    "updatedAt": 1795910405000
  }
}
```

如果目录已经存在于工作区列表，接口返回已有工作区，HTTP 状态仍为 `201`。

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `422` | `validation_error` | `directory` 为空、不存在或不是目录。 |

### 获取工作区

`GET /api/workspaces/{workspaceID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `workspaceID` | string | 是 | 工作区 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/workspaces/ws_7c1f4e8a9b2d4c6e8f0a1b3c"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ws_7c1f4e8a9b2d4c6e8f0a1b3c",
    "name": "project",
    "directory": "/Users/example/project",
    "createdAt": 1795910405000,
    "updatedAt": 1795910460000,
    "pinnedAt": 1795910410000
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 工作区不存在。 |

### 更新工作区

`PATCH /api/workspaces/{workspaceID}`

重命名或设置置顶状态。只提交需要修改的字段。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `workspaceID` | string | 是 | 工作区 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `name` | string | 否 | 新名称，不能为空白。默认工作区不能重命名。 |
| `pinned` | boolean | 否 | 是否置顶。默认工作区不能置顶。 |

#### 请求示例

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/workspaces/ws_7c1f4e8a9b2d4c6e8f0a1b3c" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "koda",
    "pinned": true
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ws_7c1f4e8a9b2d4c6e8f0a1b3c",
    "name": "koda",
    "directory": "/Users/example/project",
    "createdAt": 1795910405000,
    "updatedAt": 1795910460000,
    "pinnedAt": 1795910460000
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 工作区不存在。 |
| `422` | `validation_error` | 名称为空、试图重命名或置顶默认工作区、`pinned` 不是布尔值。 |

### 删除工作区

`DELETE /api/workspaces/{workspaceID}`

删除工作区，同时删除目录匹配的全部会话。默认工作区不能删除。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `workspaceID` | string | 是 | 工作区 ID。 |

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/workspaces/ws_7c1f4e8a9b2d4c6e8f0a1b3c"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "deletedSessions": 3
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 工作区不存在。 |
| `422` | `validation_error` | 尝试删除默认工作区。 |

## 模型配置接口

模型配置保存 OpenAI 兼容的模型连接、上下文预算、思考强度和联网工具参数。读取接口不会返回 API Key 或附加请求头的值，仅返回对应的 `has*` 布尔标记。

### 列出模型配置

`GET /api/model-configs`

配置按 `createdAt` 升序排列；创建时间相同时按名称升序排列。

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/model-configs"
```

#### 成功响应

状态：`200 OK`

`data.availableReasoningEfforts` 为全局可接受值：`none`、`minimal`、`low`、`medium`、`high`、`xhigh`、`max`。

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "availableReasoningEfforts": [
      "none",
      "minimal",
      "low",
      "medium",
      "high",
      "xhigh",
      "max"
    ],
    "configs": [
      {
        "id": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
        "revision": 2,
        "name": "DeepSeek 主模型",
        "model": "deepseek-v4",
        "contextWindow": 128000,
        "maxOutputTokens": 8192,
        "supportedReasoningEfforts": [
          "none",
          "low",
          "medium",
          "high"
        ],
        "hasApiKey": true,
        "hasExtraHeaders": false,
        "createdAt": 1795910400000,
        "updatedAt": 1795910460000
      }
    ]
  }
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。单个损坏配置会被跳过，不影响其余配置返回。

### 创建模型配置

`POST /api/model-configs`

#### 请求体参数

| 字段 | 类型 | 必填 | 默认值 | 说明 |
|---|---|---|---|---|
| `name` | string | 是 | 无 | 配置名称，不能为空白。 |
| `baseUrl` | string | 是 | 无 | 合法 HTTP 或 HTTPS URL。 |
| `model` | string | 是 | 无 | 上游模型名称，不能为空白。 |
| `contextWindow` | integer | 是 | 无 | 上下文窗口，必须大于 `0`。 |
| `maxOutputTokens` | integer | 是 | 无 | 最大输出 token 数，必须大于 `0`。 |
| `temperature` | number 或 null | 否 | 不设置 | 采样温度。 |
| `apiKey` | string 或 null | 否 | 空 | 主 API Key。 |
| `extraHeaders` | string 或 null | 否 | 空 | 附加请求头文本。 |
| `supportedReasoningEfforts` | array | 否 | `[]` | 支持的思考强度，不能重复。 |
| `webSearchProvider` | string | 否 | 不设置 | 搜索服务商，可为空、`deepseek`、`glm` 或 `tavily`。 |
| `webSearchApiKey` | string 或 null | 否 | 空 | 搜索服务 API Key。 |
| `webFetchProvider` | string | 否 | 不设置 | 抓取服务商，可为空、`deepseek`、`glm` 或 `tavily`。 |
| `webFetchApiKey` | string 或 null | 否 | 空 | 抓取服务 API Key。 |
| `webTimeoutMs` | integer | 否 | `30000` | 联网超时，范围 `1` 到 `120000` 毫秒。 |
| `webMaxResponseBytes` | integer | 否 | `8388608` | 联网响应上限，范围 `1` 到 `33554432` 字节。 |

`extraHeaders` 使用换行或分号分隔，每项格式为 `Name: Value`。请求头名称必须符合 HTTP token 规则。示例：

```text
X-Organization: koda; X-Tenant: local
```

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/model-configs" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "DeepSeek 主模型",
    "baseUrl": "https://api.deepseek.com/v1",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "temperature": 0.2,
    "apiKey": "sk-example",
    "extraHeaders": "X-Organization: koda",
    "supportedReasoningEfforts": ["none", "low", "medium", "high"],
    "webSearchProvider": "tavily",
    "webSearchApiKey": "tvly-example",
    "webFetchProvider": "tavily",
    "webFetchApiKey": "tvly-example",
    "webTimeoutMs": 30000,
    "webMaxResponseBytes": 8388608
  }'
```

#### 成功响应

状态：`201 Created`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "revision": 1,
    "name": "DeepSeek 主模型",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "supportedReasoningEfforts": [
      "none",
      "low",
      "medium",
      "high"
    ],
    "hasApiKey": true,
    "hasExtraHeaders": true,
    "createdAt": 1795910400000,
    "updatedAt": 1795910400000,
    "baseUrl": "https://api.deepseek.com/v1",
    "temperature": 0.2,
    "webSearchProvider": "tavily",
    "hasWebSearchApiKey": true,
    "webFetchProvider": "tavily",
    "hasWebFetchApiKey": true,
    "webTimeoutMs": 30000,
    "webMaxResponseBytes": 8388608
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `422` | `validation_error` | 必填字段为空、URL 不合法、数值范围错误、思考强度不受支持或重复、服务商不受支持、请求头格式错误。 |

### 测试未保存的模型配置

`POST /api/model-config-tests`

使用请求中的连接参数向模型发送最小连通性请求。不会保存配置。上游失败仍返回 HTTP `200`，应检查 `data.ok`。

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `baseUrl` | string | 是 | 模型接口地址。 |
| `model` | string | 是 | 模型名称。 |
| `apiKey` | string 或 null | 否 | 测试用 API Key。 |
| `extraHeaders` | string 或 null | 否 | 测试用附加请求头。 |
| `name` | string | 否 | 兼容配置结构，但测试不使用。 |
| `contextWindow` | integer | 否 | 兼容配置结构，但测试不使用。 |
| `maxOutputTokens` | integer | 否 | 兼容配置结构，但测试不使用。 |
| `supportedReasoningEfforts` | array | 否 | 兼容配置结构，但测试不使用。 |
| `temperature` | number 或 null | 否 | 兼容配置结构，但测试不使用。 |
| `webSearchProvider` | string | 否 | 兼容配置结构，但测试不使用。 |
| `webSearchApiKey` | string 或 null | 否 | 兼容配置结构，但测试不使用。 |
| `webFetchProvider` | string | 否 | 兼容配置结构，但测试不使用。 |
| `webFetchApiKey` | string 或 null | 否 | 兼容配置结构，但测试不使用。 |
| `webTimeoutMs` | integer | 否 | 兼容配置结构，但测试不使用。 |
| `webMaxResponseBytes` | integer | 否 | 兼容配置结构，但测试不使用。 |

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/model-config-tests" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "临时连接测试",
    "baseUrl": "https://api.deepseek.com/v1",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "apiKey": "sk-example",
    "extraHeaders": "X-Organization: koda"
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "ok": true,
    "latencyMs": 842,
    "model": "deepseek-v4"
  }
}
```

测试失败时 `data.ok` 为 `false`，`data.message` 提供失败原因：

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "ok": false,
    "latencyMs": 15124,
    "model": "deepseek-v4",
    "message": "连接模型服务超时"
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `422` | `validation_error` | 请求体不是 JSON 对象或 `extraHeaders` 格式错误。 |

### 获取模型配置

`GET /api/model-configs/{modelConfigID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `modelConfigID` | string | 是 | 模型配置 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/model-configs/7e52b5b2e6864f6e9f7d4c32a1b0e8d9"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "revision": 2,
    "name": "DeepSeek 主模型",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "supportedReasoningEfforts": [
      "none",
      "low",
      "medium",
      "high"
    ],
    "hasApiKey": true,
    "hasExtraHeaders": false,
    "createdAt": 1795910400000,
    "updatedAt": 1795910460000,
    "baseUrl": "https://api.deepseek.com/v1",
    "temperature": 0.2,
    "webSearchProvider": "tavily",
    "hasWebSearchApiKey": true,
    "webFetchProvider": "tavily",
    "hasWebFetchApiKey": true,
    "webTimeoutMs": 30000,
    "webMaxResponseBytes": 8388608
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 模型配置不存在或不可用。 |
| `422` | `validation_error` | 模型配置 ID 不符合允许字符集。 |

### 更新模型配置

`PUT /api/model-configs/{modelConfigID}`

替换已有配置。`name`、`baseUrl`、`model`、`contextWindow`、`maxOutputTokens` 必须在请求中重新提交。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `modelConfigID` | string | 是 | 模型配置 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 更新语义 |
|---|---|---|---|
| `name` | string | 是 | 替换配置名称。 |
| `baseUrl` | string | 是 | 替换接口地址。 |
| `model` | string | 是 | 替换模型名称。 |
| `contextWindow` | integer | 是 | 替换上下文窗口。 |
| `maxOutputTokens` | integer | 是 | 替换输出上限。 |
| `supportedReasoningEfforts` | array | 否 | 提交时替换；省略时清空。 |
| `temperature` | number 或 null | 否 | 数字替换；`null` 清除；省略保留原值。 |
| `apiKey` | string 或 null | 否 | 字符串替换；`null` 清除；省略保留原值。 |
| `extraHeaders` | string 或 null | 否 | 字符串替换；`null` 清除；省略保留原值。 |
| `webSearchProvider` | string | 否 | 提交时替换；省略或空字符串时移除服务商。 |
| `webSearchApiKey` | string 或 null | 否 | 字符串替换；`null` 清除；省略保留原值。 |
| `webFetchProvider` | string | 否 | 提交时替换；省略或空字符串时移除服务商。 |
| `webFetchApiKey` | string 或 null | 否 | 字符串替换；`null` 清除；省略保留原值。 |
| `webTimeoutMs` | integer | 否 | 省略时重置为 `30000`。 |
| `webMaxResponseBytes` | integer | 否 | 省略时重置为 `8388608`。 |

#### 请求示例

```bash
curl --request PUT \
  --url "$KODA_API_BASE/model-configs/7e52b5b2e6864f6e9f7d4c32a1b0e8d9" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "DeepSeek 主模型",
    "baseUrl": "https://api.deepseek.com/v1",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "temperature": null,
    "apiKey": "sk-updated",
    "extraHeaders": null,
    "supportedReasoningEfforts": ["low", "medium", "high"],
    "webSearchProvider": "tavily",
    "webSearchApiKey": "tvly-example",
    "webFetchProvider": "tavily",
    "webFetchApiKey": "tvly-example",
    "webTimeoutMs": 30000,
    "webMaxResponseBytes": 8388608
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "revision": 3,
    "name": "DeepSeek 主模型",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "supportedReasoningEfforts": [
      "low",
      "medium",
      "high"
    ],
    "hasApiKey": true,
    "hasExtraHeaders": false,
    "createdAt": 1795910400000,
    "updatedAt": 1795910520000,
    "baseUrl": "https://api.deepseek.com/v1",
    "webSearchProvider": "tavily",
    "hasWebSearchApiKey": true,
    "webFetchProvider": "tavily",
    "hasWebFetchApiKey": true,
    "webTimeoutMs": 30000,
    "webMaxResponseBytes": 8388608
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 模型配置不存在。 |
| `422` | `validation_error` | 必填字段缺失、数值或 URL 不合法、服务商或思考强度不合法。 |

### 删除模型配置

`DELETE /api/model-configs/{modelConfigID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `modelConfigID` | string | 是 | 模型配置 ID。 |

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/model-configs/7e52b5b2e6864f6e9f7d4c32a1b0e8d9"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 模型配置不存在。 |

### 测试已保存的模型配置

`POST /api/model-configs/{modelConfigID}/tests`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `modelConfigID` | string | 是 | 已保存的模型配置 ID。 |

#### 请求体参数

无。

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/model-configs/7e52b5b2e6864f6e9f7d4c32a1b0e8d9/tests"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "ok": true,
    "latencyMs": 765,
    "model": "deepseek-v4"
  }
}
```

上游失败仍为 HTTP `200`：

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "ok": false,
    "latencyMs": 3042,
    "model": "deepseek-v4",
    "message": "模型服务返回 HTTP 401"
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 模型配置不存在。 |

## 提示词配置接口

内置配置 ID 为 `coding`，名称固定为“编程”。内置配置始终位于列表第一位；不能通过 API 修改或删除。

### 列出提示词配置

`GET /api/prompt-profiles`

内置配置固定在第一位，自定义配置按名称升序排列。

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/prompt-profiles"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "id": "coding",
      "name": "编程",
      "description": "默认编程与代码修改场景",
      "createdAt": 0,
      "updatedAt": 0
    },
    {
      "id": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
      "name": "代码审查",
      "description": "用于代码审查场景的提示词配置",
      "createdAt": 1795910400000,
      "updatedAt": 1795910460000
    }
  ]
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。单个损坏配置会被跳过，不影响其余配置返回。

### 创建提示词配置

`POST /api/prompt-profiles`

#### 请求体参数

| 字段 | 类型 | 必填 | 约束 |
|---|---|---|---|
| `name` | string | 是 | 非空白，最多 `80` 字符。 |
| `description` | string | 否 | 最多 `500` 字符。 |
| `systemPrompt` | string | 是 | 非空白，最多 `100000` 字符。 |
| `compactionSystemPrompt` | string | 是 | 非空白，最多 `100000` 字符。 |
| `compactionHeadings` | array | 是 | `1` 到 `12` 个非空字符串，每项最多 `100` 字符，不能重复或包含换行。 |

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/prompt-profiles" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "代码审查",
    "description": "用于代码审查场景的提示词配置",
    "systemPrompt": "你是代码审查助手，先理解改动，再给出有证据支撑的问题。",
    "compactionSystemPrompt": "将对话压缩为结构化的代码审查工作记忆。",
    "compactionHeadings": [
      "审查目标",
      "发现的问题",
      "待确认事项",
      "下一步"
    ]
  }'
```

#### 成功响应

状态：`201 Created`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
    "name": "代码审查",
    "description": "用于代码审查场景的提示词配置",
    "createdAt": 1795910400000,
    "updatedAt": 1795910400000,
    "systemPrompt": "你是代码审查助手，先理解改动，再给出有证据支撑的问题。",
    "compactionSystemPrompt": "将对话压缩为结构化的代码审查工作记忆。",
    "compactionHeadings": [
      "审查目标",
      "发现的问题",
      "待确认事项",
      "下一步"
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `422` | `validation_error` | 必填字段缺失、文本长度超限、标题为空/重复/含换行。 |

### 获取提示词配置

`GET /api/prompt-profiles/{promptProfileID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `promptProfileID` | string | 是 | `coding` 或自定义提示词配置 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/prompt-profiles/3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
    "name": "代码审查",
    "description": "用于代码审查场景的提示词配置",
    "createdAt": 1795910400000,
    "updatedAt": 1795910460000,
    "systemPrompt": "你是代码审查助手，先理解改动，再给出有证据支撑的问题。",
    "compactionSystemPrompt": "将对话压缩为结构化的代码审查工作记忆。",
    "compactionHeadings": [
      "审查目标",
      "发现的问题",
      "待确认事项",
      "下一步"
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 提示词配置不存在。 |

### 更新提示词配置

`PUT /api/prompt-profiles/{promptProfileID}`

完整替换自定义提示词配置。字段与创建接口相同，全部必填字段必须在请求中重新提交。内置 `coding` 配置不能修改。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `promptProfileID` | string | 是 | 自定义提示词配置 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 约束 |
|---|---|---|---|
| `name` | string | 是 | 非空白，最多 `80` 字符。 |
| `description` | string | 否 | 最多 `500` 字符。 |
| `systemPrompt` | string | 是 | 非空白，最多 `100000` 字符。 |
| `compactionSystemPrompt` | string | 是 | 非空白，最多 `100000` 字符。 |
| `compactionHeadings` | array | 是 | `1` 到 `12` 个唯一标题。 |

#### 请求示例

```bash
curl --request PUT \
  --url "$KODA_API_BASE/prompt-profiles/3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "严格代码审查",
    "description": "优先报告高风险问题",
    "systemPrompt": "你是严格但客观的代码审查助手，所有结论必须有代码证据。",
    "compactionSystemPrompt": "将审查对话压缩为目标、风险、证据和待确认事项。",
    "compactionHeadings": [
      "审查目标",
      "高风险问题",
      "证据",
      "待确认事项"
    ]
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
    "name": "严格代码审查",
    "description": "优先报告高风险问题",
    "createdAt": 1795910400000,
    "updatedAt": 1795910520000,
    "systemPrompt": "你是严格但客观的代码审查助手，所有结论必须有代码证据。",
    "compactionSystemPrompt": "将审查对话压缩为目标、风险、证据和待确认事项。",
    "compactionHeadings": [
      "审查目标",
      "高风险问题",
      "证据",
      "待确认事项"
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 提示词配置不存在。 |
| `422` | `validation_error` | 尝试修改内置配置或字段校验失败。 |

### 删除提示词配置

`DELETE /api/prompt-profiles/{promptProfileID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `promptProfileID` | string | 是 | 自定义提示词配置 ID。 |

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/prompt-profiles/3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 提示词配置不存在。 |
| `422` | `validation_error` | 尝试删除内置 `coding` 配置。 |

## 图片接口

图片接口将本地图片转换为可直接提交给模型的用户内容片段。它不上传普通 Base64 图片；仅 `deepseek-files` 平台会调用 DeepSeek Files API。

### 列出图片平台

`GET /api/images/platforms`

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/images/platforms"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "defaultPlatform": "base64",
    "platforms": [
      {
        "platform": "base64",
        "displayName": "Base64"
      },
      {
        "platform": "deepseek-files",
        "displayName": "DeepSeek Files API"
      }
    ]
  }
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。

### 准备图片内容

`POST /api/images`

#### 请求体参数

| 字段 | 类型 | 必填 | 默认值 | 说明 |
|---|---|---|---|---|
| `path` | string | 是 | 无 | 本地图片路径，支持 `~` 展开。 |
| `platform` | string 或 null | 否 | `base64` | `base64` 或 `deepseek-files`。未知平台会回退到 Base64。 |
| `modelConfigID` | string | `deepseek-files` 时必填 | 无 | DeepSeek 模型配置 ID。 |

限制：

- 支持 `.png`、`.jpg`、`.jpeg`、`.gif`、`.webp`、`.bmp`。
- 源文件最大 `64 MiB`。
- Base64 输出要求图片不超过 `10 MiB`。
- `deepseek-files` 仅支持模型 `deepseek-flash` 和接口 `https://api.deepseek.com`。

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/images" \
  --header 'Content-Type: application/json' \
  --data '{
    "path": "/Users/example/screenshots/error.png",
    "platform": "base64"
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "adapter": "base64",
    "requestedPlatform": "base64",
    "fallback": false,
    "content": {
      "type": "image_url",
      "image_url": {
        "url": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAusB9Wl2lS8AAAAASUVORK5CYII="
      }
    }
  }
}
```

`deepseek-files` 成功时 `content` 形如：

```json
{
  "type": "file",
  "file_id": "file_1234567890"
}
```

如果 `platform` 省略，响应中 `requestedPlatform` 为 `null` 且 `fallback` 为 `true`；如果提交未知平台，则会以 Base64 适配器处理并令 `fallback` 为 `true`。

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 图片路径不存在或不是普通文件。 |
| `422` | `validation_error` | 路径为空、图片格式不支持、文件大小超限、缺少 DeepSeek 模型配置、模型或接口不符合 DeepSeek Files 要求。 |
| `502` | `bad_gateway` | 无法连接或无法解析 DeepSeek Files API 响应。 |
| `422` 或 `502` | `image_error` | DeepSeek Files API 返回服务错误；上游 4xx 映射为 `422`，其余映射为 `502`。 |

## 会话接口

### 列出会话

`GET /api/sessions`

返回全部可恢复会话。当前接口不支持分页或过滤。

#### 参数

无。

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
      "title": "修复登录接口",
      "directory": "/Users/example/project",
      "agent": "build",
      "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
      "promptProfileID": "coding",
      "reasoningEffort": "high",
      "compactionReasoningEffort": "default",
      "model": "deepseek-v4",
      "createdAt": 1795910400000,
      "updatedAt": 1795910460000,
      "pinnedAt": 1795910420000,
      "usage": {
        "input": 1280,
        "output": 640,
        "reasoning": 320,
        "cacheRead": 512,
        "cacheWrite": 128
      },
      "todos": [
        {
          "content": "定位登录失败原因",
          "status": "completed"
        }
      ]
    }
  ]
}
```

#### 错误

除通用网络或服务端错误外，无接口特定错误。单个无法恢复的会话会被跳过，不影响其余会话返回。

### 创建会话

`POST /api/sessions`

#### 请求体参数

| 字段 | 类型 | 必填 | 默认值 | 说明 |
|---|---|---|---|---|
| `directory` | string | 否 | Koda 默认主目录 | 会话工作目录。为空或省略时使用并创建默认目录；显式提供时目录必须已存在。 |
| `title` | string | 否 | `新会话` | 会话标题。空白值使用默认标题。 |
| `modelConfigID` | string 或 null | 否 | 第一个可用配置 | 模型配置 ID。 |
| `promptProfileID` | string 或 null | 否 | `coding` | 提示词配置 ID。 |
| `reasoningEffort` | string 或 null | 否 | 不设置 | 必须存在于所选模型的 `supportedReasoningEfforts` 中。 |
| `compactionReasoningEffort` | string 或 null | 否 | `default` | 必须受所选模型支持；`default` 表示使用压缩默认策略。 |

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/sessions" \
  --header 'Content-Type: application/json' \
  --data '{
    "directory": "/Users/example/project",
    "title": "修复登录接口",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "coding",
    "reasoningEffort": "high",
    "compactionReasoningEffort": "default"
  }'
```

#### 成功响应

状态：`201 Created`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
    "title": "修复登录接口",
    "directory": "/Users/example/project",
    "agent": "build",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "coding",
    "reasoningEffort": "high",
    "compactionReasoningEffort": "default",
    "model": "deepseek-v4",
    "createdAt": 1795910400000,
    "updatedAt": 1795910400000,
    "usage": {
      "input": 0,
      "output": 0,
      "reasoning": 0,
      "cacheRead": 0,
      "cacheWrite": 0
    },
    "todos": []
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 指定的模型配置或提示词配置不存在。 |
| `422` | `validation_error` | 工作目录无效、没有可用模型配置、思考强度不受支持、可选 ID 不是字符串。 |

### 批量删除会话

`DELETE /api/sessions`

该接口单独使用请求体指定待删除会话，而不是路径参数。

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionIDs` | array | 是 | 非空字符串数组。重复 ID 只处理一次。 |

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/sessions" \
  --header 'Content-Type: application/json' \
  --data '{
    "sessionIDs": [
      "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
      "ses_8a2b4c6d8e0f1a3b5c7d9e2f"
    ]
  }'
```

#### 成功响应

状态：`200 OK`

单个会话删除失败不会导致整个请求失败，失败项记录在 `failed` 中。

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "deleted": [
      "ses_4f7a9c2e6b1d8a3f5c0e7d2b"
    ],
    "failed": [
      {
        "sessionID": "ses_8a2b4c6d8e0f1a3b5c7d9e2f",
        "error": "会话不存在"
      }
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `422` | `validation_error` | `sessionIDs` 缺失、不是数组、为空或包含非字符串元素。 |

### 获取会话

`GET /api/sessions/{sessionID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
    "title": "修复登录接口",
    "directory": "/Users/example/project",
    "agent": "build",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "coding",
    "reasoningEffort": "high",
    "compactionReasoningEffort": "default",
    "model": "deepseek-v4",
    "createdAt": 1795910400000,
    "updatedAt": 1795910460000,
    "pinnedAt": 1795910420000,
    "usage": {
      "input": 1280,
      "output": 640,
      "reasoning": 320,
      "cacheRead": 512,
      "cacheWrite": 128
    },
    "todos": [
      {
        "content": "定位登录失败原因",
        "status": "completed"
      }
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 更新会话

`PATCH /api/sessions/{sessionID}`

重命名或设置会话置顶状态。只提交需要修改的字段。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `title` | string | 否 | 新标题，不能为空白。 |
| `pinned` | boolean | 否 | 是否置顶。 |

#### 请求示例

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b" \
  --header 'Content-Type: application/json' \
  --data '{
    "title": "修复登录鉴权",
    "pinned": true
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
    "title": "修复登录鉴权",
    "directory": "/Users/example/project",
    "agent": "build",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "coding",
    "reasoningEffort": "high",
    "compactionReasoningEffort": "default",
    "model": "deepseek-v4",
    "createdAt": 1795910400000,
    "updatedAt": 1795910480000,
    "pinnedAt": 1795910480000,
    "usage": {
      "input": 1280,
      "output": 640,
      "reasoning": 320,
      "cacheRead": 512,
      "cacheWrite": 128
    },
    "todos": [
      {
        "content": "定位登录失败原因",
        "status": "completed"
      }
    ]
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |
| `422` | `validation_error` | 标题为空或 `pinned` 不是布尔值。 |

### 删除会话

`DELETE /api/sessions/{sessionID}`

删除单个会话。如果会话正在运行，会先请求中断，再删除会话数据。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 获取会话消息

`GET /api/sessions/{sessionID}/messages`

返回由事件日志投影得到的用户、助手、系统和压缩消息。返回按发生顺序排列；等待执行、尚未提升为用户消息的输入不在该列表中。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/messages"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "id": "msg_1a2b3c4d5e6f7a8b9c0d1e2f",
      "role": "user",
      "createdAt": 1795910401000,
      "content": [
        {
          "type": "text",
          "text": "修复登录接口失败问题"
        }
      ]
    },
    {
      "id": "msg_2b3c4d5e6f7a8b9c0d1e2f3a",
      "role": "assistant",
      "model": "deepseek-v4",
      "createdAt": 1795910402000,
      "parts": [
        {
          "type": "text",
          "text": "已修复空 token 校验。"
        }
      ],
      "finish": "stop",
      "completedAt": 1795910404000,
      "usage": {
        "input": 300,
        "output": 80,
        "reasoning": 20,
        "cacheRead": 0,
        "cacheWrite": 0
      }
    }
  ]
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 获取会话任务

`GET /api/sessions/{sessionID}/task`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/task"
```

#### 成功响应

状态：`200 OK`

存在任务时，`data.task` 为完整 Task 对象：

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "task": {
      "version": 1,
      "contract": {
        "goal": "修复登录接口失败问题",
        "kind": "fix",
        "acceptance": [
          "定位问题并完成必要修改。"
        ],
        "constraints": [
          "只做完成任务所必需的工作，保留用户已有修改。"
        ]
      },
      "phase": "execute",
      "changedPaths": [
        "src/auth.cpp"
      ],
      "toolCalls": 2,
      "repeatedToolCalls": 0,
      "todoRevision": 1,
      "lastTodoUpdateToolCall": 1,
      "budget": {
        "softSteps": 21,
        "hardSteps": 30,
        "checkpointSteps": 30,
        "totalSteps": 2,
        "usedSteps": 2,
        "exhausted": false,
        "extensions": 0
      },
      "createdAt": 1795910401000,
      "updatedAt": 1795910410000
    }
  }
}
```

没有任务时：

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "task": null
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 更新会话运行配置

`PATCH /api/sessions/{sessionID}/configuration`

修改模型配置、提示词配置或思考强度。会话运行期间返回 `409 conflict`。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 更新语义 |
|---|---|---|---|
| `modelConfigID` | string 或 null | 否 | 字符串替换模型配置；`null` 或省略表示不修改。 |
| `promptProfileID` | string 或 null | 否 | 字符串替换提示词配置；`null` 或省略表示不修改。 |
| `reasoningEffort` | string 或 null | 否 | 字符串设置；`null` 清除；省略保留。 |
| `compactionReasoningEffort` | string 或 null | 否 | 字符串设置；`null` 或 `default` 清除为默认策略；省略保留。 |

如果更换模型且未显式提交思考强度，新模型不支持的原值会被清除。如果新模型不声明任何思考强度，会话的两个思考强度都会被清除。

#### 请求示例

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/configuration" \
  --header 'Content-Type: application/json' \
  --data '{
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
    "reasoningEffort": "medium",
    "compactionReasoningEffort": "default"
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "id": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
    "title": "修复登录接口",
    "directory": "/Users/example/project",
    "agent": "build",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "3c6f8a1d5e204f9b8a7c6d5e4f3a2b1c",
    "reasoningEffort": "medium",
    "compactionReasoningEffort": "default",
    "model": "deepseek-v4",
    "createdAt": 1795910400000,
    "updatedAt": 1795910500000,
    "usage": {
      "input": 1280,
      "output": 640,
      "reasoning": 320,
      "cacheRead": 512,
      "cacheWrite": 128
    },
    "todos": []
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话、模型配置或提示词配置不存在。 |
| `409` | `conflict` | 会话正在运行。 |
| `422` | `validation_error` | 配置 ID 类型错误或思考强度不受支持。 |

### 提交会话输入

`POST /api/sessions/{sessionID}/prompts`

接收一次用户输入。接口返回 `202 Accepted` 仅表示输入已写入事件日志，不等待模型执行完成。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 默认值 | 说明 |
|---|---|---|---|---|
| `text` | string | 条件必填 | 空 | 用户文本。会进行首尾空白裁剪。 |
| `content` | array | 条件必填 | `[]` | 结构化内容片段。提交时追加在 `text` 之后。 |
| `delivery` | string | 否 | `steer` | `steer` 尽快注入当前回合；`queue` 等当前任务结束后开始下一回合。 |

`text` 与 `content` 不能同时为空。

文本示例：

```json
{
  "text": "检查登录失败的原因",
  "delivery": "steer"
}
```

图片内容示例，`content[0]` 来自 `POST /api/images` 的 `data.content`：

```json
{
  "text": "分析这张报错截图",
  "content": [
    {
      "type": "image_url",
      "image_url": {
        "url": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAusB9Wl2lS8AAAAASUVORK5CYII="
      }
    }
  ],
  "delivery": "steer"
}
```

#### 请求示例

```bash
curl --request POST \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/prompts" \
  --header 'Content-Type: application/json' \
  --data '{
    "text": "检查登录失败的原因",
    "delivery": "steer"
  }'
```

#### 成功响应

状态：`202 Accepted`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {
    "inputID": "in_9b8a7c6d5e4f3a2b1c0d9e8f",
    "status": "accepted"
  }
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话或会话引用的模型/提示词配置不存在。 |
| `422` | `validation_error` | `content` 不是数组、`delivery` 非法、输入内容为空或会话配置失效。 |

### 中断会话回合

`DELETE /api/sessions/{sessionID}/run`

请求中断当前运行回合。接口调用后会触发中断事件；最终状态通过 `GET /api/sessions/{sessionID}/events` 的 `run.interrupted`、`message.ended` 和 `run.idle` 等事件确认。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求体参数

无。

#### 请求示例

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/run"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

即使会话当前没有运行，接口仍返回成功。

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |
### 订阅会话事件

`GET /api/sessions/{sessionID}/events`

建立长连接 SSE 事件流。连接建立后先补发 `seq > after` 的历史事件，再持续推送该会话的新事件。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 查询参数

| 参数 | 类型 | 必填 | 默认值 | 说明 |
|---|---|---|---|---|
| `after` | integer | 否 | `0` | 仅返回 `seq` 大于该值的持久化事件，必须是非负整数。 |

#### 请求头

| 请求头 | 建议值 | 说明 |
|---|---|---|
| `Accept` | `text/event-stream` | 明确请求 SSE。 |

当前实现不读取 `Last-Event-ID` 请求头，断线续传应使用 `after` 查询参数。

#### 请求示例

```bash
curl --no-buffer \
  --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/events?after=42" \
  --header 'Accept: text/event-stream'
```

#### 成功响应

状态：`200 OK`

响应使用分块传输：

```http
Content-Type: text/event-stream; charset=utf-8
Cache-Control: no-cache, no-transform
X-Accel-Buffering: no
```

示例流：

```text
: connected

event: run.started
data: {"seq":43,"sessionID":"ses_4f7a9c2e6b1d8a3f5c0e7d2b","type":"run.started","timestamp":1795910403000}

event: input.promoted
data: {"seq":44,"sessionID":"ses_4f7a9c2e6b1d8a3f5c0e7d2b","type":"input.promoted","timestamp":1795910403100,"inputID":"in_9b8a7c6d5e4f3a2b1c0d9e8f","messageID":"msg_1a2b3c4d5e6f7a8b9c0d1e2f"}

event: message.started
data: {"seq":45,"sessionID":"ses_4f7a9c2e6b1d8a3f5c0e7d2b","type":"message.started","timestamp":1795910403200,"messageID":"msg_2b3c4d5e6f7a8b9c0d1e2f3a","model":"deepseek-v4"}

event: part.text
data: {"seq":46,"sessionID":"ses_4f7a9c2e6b1d8a3f5c0e7d2b","type":"part.text","timestamp":1795910403400,"messageID":"msg_2b3c4d5e6f7a8b9c0d1e2f3a","index":0,"text":"我先定位失败原因。"}
```

SSE 细节：

- 每个事件的 `event:` 值等于 JSON 中的 `type`。
- `data:` 是一行 JSON；JSON 内的 `seq` 是该会话的持久化事件序号。
- 建立连接后立即发送注释 `: connected`。
- 空闲约 `15` 秒时发送心跳注释，如 `: ping 1795910415000`。
- 流默认长期保持，不因一次 Agent 回合结束而关闭；`run.idle` 表示当前执行回合结束，而不是连接结束。
- 重连时，调用方应保存已处理的最大 `seq`，并作为下一次 `after`。
- 事件按 `seq` 顺序补发；同一会话内的新事件保持单调递增。

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |
| `422` | `validation_error` | `after` 不是整数或为负数。 |

如果读取历史事件失败，服务端返回 HTTP `500`，响应体为：

```json
{
  "code": -1,
  "message": "无法建立事件流"
}
```

### 获取待审批请求

`GET /api/sessions/{sessionID}/permissions`

返回当前尚未处理的权限请求，按事件 `seq` 升序排列。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/permissions"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "seq": 18,
      "sessionID": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
      "type": "permission.asked",
      "timestamp": 1795910418000,
      "requestID": "per_8d7c6b5a4f3e2d1c0b9a8f7e",
      "callID": "call_01",
      "action": "bash",
      "resources": [
        "npm test"
      ],
      "save": [
        "npm test"
      ]
    }
  ]
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 回复权限请求

`PATCH /api/sessions/{sessionID}/permissions/{requestID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |
| `requestID` | string | 是 | 待审批请求 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `reply` | string | 是 | `once` 仅本次允许，`always` 记住授权，`reject` 拒绝。 |
| `feedback` | string 或 null | 否 | 拒绝或审批的补充说明。 |

`always` 优先保存事件中 `save` 列出的模式；如果 `save` 为空，则保存具体 `resources`。

#### 请求示例

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/permissions/per_8d7c6b5a4f3e2d1c0b9a8f7e" \
  --header 'Content-Type: application/json' \
  --data '{
    "reply": "once",
    "feedback": "仅本次允许运行测试"
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在，审批请求不存在或已处理。 |
| `422` | `validation_error` | `reply` 不是 `once`、`always`、`reject` 之一，或 `feedback` 不是字符串/null。 |

### 获取待回答问题

`GET /api/sessions/{sessionID}/questions`

返回当前尚未处理的问题请求，按事件 `seq` 升序排列。

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |

#### 请求示例

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/questions"
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": [
    {
      "seq": 22,
      "sessionID": "ses_4f7a9c2e6b1d8a3f5c0e7d2b",
      "type": "question.asked",
      "timestamp": 1795910422000,
      "requestID": "q_a4b5c6d7e8f90123456789ab",
      "source": "tool",
      "title": "需要你的确认",
      "callID": "call_02",
      "questions": [
        {
          "id": "q0",
          "header": "实现方案",
          "question": "选择本次修复采用的方案。",
          "multiple": false,
          "options": [
            {
              "label": "最小修复",
              "description": "只修改失败分支"
            },
            {
              "label": "同时重构",
              "description": "扩大修改范围"
            }
          ]
        }
      ]
    }
  ]
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在。 |

### 回答问题

`PATCH /api/sessions/{sessionID}/questions/{requestID}`

#### 路径参数

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `sessionID` | string | 是 | 会话 ID。 |
| `requestID` | string | 是 | 待回答问题请求 ID。 |

#### 请求体参数

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `answers` | array | 是 | 问题回答数组，必须覆盖请求中的全部问题。 |
| `answers[].questionID` | string | 是 | 对应问题 ID。 |
| `answers[].selected` | array | 是 | 已选标签数组，可为空。 |
| `answers[].custom` | string | 否 | 自由输入。 |
| `answers[].skipped` | boolean | 否 | 是否跳过，默认 `false`。 |

#### 请求示例

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/questions/q_a4b5c6d7e8f90123456789ab" \
  --header 'Content-Type: application/json' \
  --data '{
    "answers": [
      {
        "questionID": "q0",
        "selected": [
          "最小修复"
        ],
        "custom": "",
        "skipped": false
      }
    ]
  }'
```

#### 成功响应

状态：`200 OK`

```json
{
  "code": 0,
  "message": "SUCCESS",
  "data": {}
}
```

#### 错误

| 状态码 | `errorCode` | 条件 |
|---|---|---|
| `404` | `not_found` | 会话不存在，问题请求不存在或已处理。 |
| `422` | `validation_error` | 回答缺失、重复、引用未知问题、选项非法或违反单选规则。 |

## SSE 事件参考

所有事件均包含以下公共字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `seq` | integer | 会话内单调递增的事件序号。 |
| `sessionID` | string | 会话 ID。 |
| `type` | string | 事件类型，同时作为 SSE `event:`。 |
| `timestamp` | integer | 事件产生时间，毫秒。 |

下表仅列出各事件在公共字段之外携带的字段。可选字段用“可选”标记。

| 事件类型 | 附加字段 | 说明 |
|---|---|---|
| `session.created` | `session` | 创建后的完整 Session。 |
| `session.updated` | `title`、`model`、`modelConfigID`、`promptProfileID`、`reasoningEffort`、`compactionReasoningEffort`、`usage`、`pinnedAt`（按变更选择性携带） | 会话属性变更。 |
| `session.todos` | `todos`；可选 `reason` | 替换会话待办列表。`reason` 目前可能出现 `run.completed`。 |
| `session.failed` | `message` | 回合或上下文压缩出现不可恢复错误。 |
| `input.admitted` | `inputID`、`text`、`content`、`delivery` | 用户输入已写入事件日志。 |
| `input.promoted` | `inputID`、`messageID` | 输入已提升为用户消息，进入模型上下文。 |
| `run.started` | 无 | Agent 回合开始。 |
| `run.interrupted` | 无 | 已接受中断请求。 |
| `run.idle` | 无 | 当前 Agent 回合结束，SSE 连接仍保持。 |
| `task.updated` | `task` | 完整任务状态被创建或替换。 |
| `message.started` | `messageID`、`model` | 助手消息开始。 |
| `part.text` | `messageID`、`index`、`text` | 助手文本片段；`index` 对应消息 `parts` 数组位置。 |
| `part.reasoning` | `messageID`、`index`、`text` | 助手推理片段。 |
| `tool.called` | `messageID`、`index`、`callID`、`name`、`input` | 模型发起工具调用。 |
| `tool.settled` | `callID`、`status`；可选 `output`、`content`、`outputPaths`、`error`、`metadata` | 工具调用完成。`status` 为 `success` 或 `error`。 |
| `message.ended` | `messageID`、`finish`；可选 `error`、`usage` | 助手消息结束。 |
| `compaction.started` | `compactionID`、`reason`、`beforeTokens`、`promptProfileID`、`reasoningEffort` | 上下文压缩开始。 |
| `compaction.failed` | `compactionID`、`reason`、`message` | 上下文压缩失败。 |
| `compaction.ended` | `messageID`、`text`、`recentMessageIDs`、`reason`、`beforeTokens`、`afterTokens`、`promptProfileID` | 上下文压缩完成并生成压缩消息。 |
| `context.updated` | `messageID`、`text` | 工作目录或日期等系统上下文发生变化。 |
| `permission.asked` | `requestID`、`callID`、`action`、`resources`、`save` | 需要用户审批工具操作。 |
| `permission.replied` | `requestID`、`reply`；可选 `feedback` | 审批已回复或失效。 |
| `question.asked` | `requestID`、`source`、`title`、`questions`；可选 `callID` | Agent 请求用户回答问题。 |
| `question.replied` | `requestID`、`answers` | 用户已回答问题。 |
| `question.cancelled` | `requestID`、`reason` | 问题请求被取消或因进程重启失效。 |

事件消费建议：

- 不要只依赖轮询 `messages` 或 `task`，实时界面应连接 SSE。
- 处理每个事件后保存最大 `seq`，断线重连时传入 `after`。
- 收到 `permission.asked` 后渲染审批 UI，并通过权限回复接口处理；收到 `permission.replied` 后关闭对应 UI。
- 收到 `question.asked` 后渲染问题 UI，并通过问题回复接口提交完整答案；收到 `question.replied` 或 `question.cancelled` 后关闭对应 UI。
- 收到 `run.idle` 表示当前回合完成，可重新读取会话、消息和任务状态。

## 典型调用流程

以下流程展示创建模型配置、创建会话、订阅事件、提交任务和处理交互请求的完整顺序。

### 1. 创建模型配置

```bash
curl --request POST \
  --url "$KODA_API_BASE/model-configs" \
  --header 'Content-Type: application/json' \
  --data '{
    "name": "DeepSeek 主模型",
    "baseUrl": "https://api.deepseek.com/v1",
    "model": "deepseek-v4",
    "contextWindow": 128000,
    "maxOutputTokens": 8192,
    "apiKey": "sk-example",
    "supportedReasoningEfforts": ["low", "medium", "high"]
  }'
```

从响应中保存 `data.id` 作为 `MODEL_CONFIG_ID`。

### 2. 创建会话

```bash
curl --request POST \
  --url "$KODA_API_BASE/sessions" \
  --header 'Content-Type: application/json' \
  --data '{
    "directory": "/Users/example/project",
    "title": "修复登录接口",
    "modelConfigID": "7e52b5b2e6864f6e9f7d4c32a1b0e8d9",
    "promptProfileID": "coding",
    "reasoningEffort": "high"
  }'
```

从响应中保存 `data.id` 作为 `SESSION_ID`。

### 3. 先订阅 SSE

在提交任务前建立事件流，避免丢失快速产生的 `run.started` 等事件：

```bash
curl --no-buffer \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/events?after=0" \
  --header 'Accept: text/event-stream'
```

### 4. 提交任务

```bash
curl --request POST \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/prompts" \
  --header 'Content-Type: application/json' \
  --data '{
    "text": "修复登录接口失败问题，并说明验证过程。",
    "delivery": "steer"
  }'
```

### 5. 根据事件处理流程

```text
input.admitted
  -> run.started
  -> input.promoted
  -> task.updated
  -> message.started
  -> part.text / part.reasoning / tool.called
  -> permission.asked 或 question.asked（按需）
  -> tool.settled
  -> message.ended
  -> task.updated
  -> run.idle
```

审批和问题处理：

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/permissions/per_8d7c6b5a4f3e2d1c0b9a8f7e" \
  --header 'Content-Type: application/json' \
  --data '{"reply":"once"}'
```

```bash
curl --request PATCH \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/questions/q_a4b5c6d7e8f90123456789ab" \
  --header 'Content-Type: application/json' \
  --data '{
    "answers": [
      {
        "questionID": "q0",
        "selected": ["最小修复"]
      }
    ]
  }'
```

### 6. 读取最终状态

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/messages"
```

```bash
curl --request GET \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/task"
```

如需提前终止执行：

```bash
curl --request DELETE \
  --url "$KODA_API_BASE/sessions/ses_4f7a9c2e6b1d8a3f5c0e7d2b/run"
```
