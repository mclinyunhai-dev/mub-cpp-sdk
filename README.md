# MUB C++ SDK（Qt）

凌云海用户数据托管（MUB）通用 C++ 客户端 SDK，版本 `1.0.0`，面向 Qt 5.15 及以上 / Qt 6 项目（CLI、老项目、Qt Widgets）。

- 对接地址：`https://api.mclinyunhai.com/mub/v1`（全部经 API 网关，SDK 不直连站点内部接口）
- 运行环境：C++17，依赖 Qt Core 与 Qt Network（仅用 Qt 自带模块，无第三方库）
- 覆盖全部对外接口：终端用户认证、数据表记录、头像上传、授权码与授权状态、沙箱；免费版到旗舰版的所有接口一视同仁，套餐与配额由服务端校验
- 同步 API（内部 `QEventLoop`），返回响应套壳里的 `data`（`QJsonObject`，`data` 为 `null` 时返回空对象），业务失败抛出 `mub::MubException`

## 构建与接入

CMake 工程（静态库目标 `mub-cpp-sdk`，别名 `mub::cpp`）：

```bash
cmake -S mub-cpp-sdk -B build
cmake --build build --config Release
```

作为子目录接入现有 CMake 项目：

```cmake
add_subdirectory(path/to/mub-cpp-sdk)
target_link_libraries(your_app PRIVATE mub::cpp)
```

老式 `.pro` 工程（qmake）直接加入两个源文件：

```qmake
QT += core network
INCLUDEPATH += path/to/mub-cpp-sdk/src
SOURCES += path/to/mub-cpp-sdk/src/mub_client.cpp
HEADERS += path/to/mub-cpp-sdk/src/mub_client.h
CONFIG += c++17
```

## 快速开始

```cpp
#include <QCoreApplication>
#include <QDebug>
#include "mub_client.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    try {
        mub::MubClient client(QStringLiteral("app_xxxxxxxxxxxxxxxxxx"),
                              QStringLiteral("ak_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"));

        // 注册并自动保存 token
        mub::RegisterParams reg;
        reg.email = QStringLiteral("user@example.com");
        reg.username = QStringLiteral("demo_user");
        reg.password = QStringLiteral("Passw0rd!");
        const QJsonObject registered = client.auth().registerUser(reg);
        const QString token = registered.value(QStringLiteral("token")).toString();

        // 登录后接口自动携带 Authorization: Bearer <token>
        const QJsonObject me = client.auth().me();

        // 写入与查询自定义表记录
        mub::DataApi notes = client.data(QStringLiteral("notes"));
        QJsonObject fields;
        fields.insert(QStringLiteral("title"), QStringLiteral("第一条记录"));
        fields.insert(QStringLiteral("content"), QStringLiteral("hello"));
        notes.create(fields);

        mub::ListQuery query;
        query.page = 1;
        query.per = 20;
        query.sort = QStringLiteral("id:desc");
        const QJsonObject page = notes.list(query);

        // 核销授权码并查询授权状态
        const QJsonObject redeemed = client.license().redeem(QStringLiteral("XXXX-XXXX-XXXX"));
        const QJsonObject status = client.license().getStatus(QStringLiteral("pro"));

        qDebug() << token << me << page << redeemed << status;
    } catch (const mub::MubException &e) {
        qWarning() << "MUB error" << static_cast<int>(e.kind()) << e.code() << e.message() << e.requestId();
    }
    return 0;
}
```

## 线程与事件循环

- 所有方法为同步阻塞调用（内部用 `QEventLoop` 等待 `QNetworkReply::finished`），调用前必须已创建 `QCoreApplication` / `QGuiApplication`。
- GUI 线程中调用会阻塞界面直到响应返回，请放到工作线程（`QThread`、`QtConcurrent::run`、`QThreadPool`）中执行；每个线程使用自己的 `MubClient` 实例。
- 超时默认 15 秒（上传至少 30 秒），超时抛出 `ErrorKind::Network` 且 `retryable()` 为 `true`。

## 凭证模式

两种模式二选一，构造时校验，不能混用：

| 模式 | 构造方式 | 请求头 | 地址 |
|:---|:---|:---|:---|
| 正式模式 | `Options` 填 `appId` + `appKey`，或 `MubClient(appId, appKey)` | `X-App-Id`、`X-App-Key`，登录后附 `Authorization: Bearer <token>` | `{baseUrl}/...` |
| 沙箱模式 | `Options` 只填 `sandboxKey`（`sbx_` 开头） | 只发 `X-Sandbox-Key`，登录后附沙箱 token | `{baseUrl}/sandbox/...` |

- 沙箱预置账号：`demo@mclinyunhai.com / Demo123456`；验证码固定 `123456`。
- 沙箱预置表：`notes`（字段 `title` / `content` / `secret`）；预置授权类型 `demo30`，授权码 `SANDBOX-DEMO-30`、`SANDBOX-DEMO-PERM`。
- 切换环境只需换构造参数，业务方法不变；沙箱请求不占配额、不计调用量、不写正式数据。

```cpp
mub::Options opts;
opts.sandboxKey = QStringLiteral("sbx_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
mub::MubClient sandbox(opts);
sandbox.sandbox().reset(); // POST /sandbox/reset，恢复预置示例数据
mub::LoginParams login;
login.account = QStringLiteral("demo@mclinyunhai.com");
login.password = QStringLiteral("Demo123456");
sandbox.auth().login(login);
```

## 通用调用

任何未单独封装或后续新增的接口都可以用 `request` 直接调用，返回值已解出响应套壳里的 `data`：

```cpp
// 无请求体
const QJsonObject me = client.request(QByteArrayLiteral("GET"), QStringLiteral("/auth/me"));

// 带查询参数
const QJsonObject page = client.request(
    QByteArrayLiteral("GET"),
    QStringLiteral("/data/notes/records"),
    {{QStringLiteral("page"), QStringLiteral("1")},
     {QStringLiteral("per"), QStringLiteral("20")},
     {QStringLiteral("where"), QStringLiteral("{\"cf_title\":{\"contains\":\"记录\"}}")},
     {QStringLiteral("sort"), QStringLiteral("id:desc")}});

// 带 JSON 请求体
QJsonObject body;
body.insert(QStringLiteral("title"), QStringLiteral("直接调用"));
body.insert(QStringLiteral("content"), QStringLiteral("..."));
const QJsonObject created = client.request(
    QByteArrayLiteral("POST"),
    QStringLiteral("/data/notes/records"),
    QList<QPair<QString, QString>>(),
    body);
```

- 查询参数值由 SDK 做 URL 编码；JSON 查询参数（如 `where`）请先序列化为字符串再传入。
- 请求体自动按 JSON 发送；沙箱模式自动加 `/sandbox` 前缀。

## 接口方法

### 终端用户认证 `client.auth()`

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `registerUser(RegisterParams)` | `POST /auth/register` | 字段 `email`、`username`、`password`、可选 `code`；成功后保存 token |
| `login(LoginParams)` | `POST /auth/login` | 字段 `account`（邮箱或用户名）、`password`；成功后保存 token |
| `logout()` | `POST /auth/logout` | 当前会话登出，清除本地 token |
| `logoutAll()` | `POST /auth/logout-all` | 登出全部设备，清除本地 token |
| `me()` | `GET /auth/me` | 当前用户对象（内置字段 + 用户表自定义字段） |
| `updateMe(QJsonObject)` | `PATCH /auth/me` | 更新用户表自定义字段，仅接受已定义的字段 |
| `changePassword(ChangePasswordParams)` | `POST /auth/password/change` | 字段 `oldPassword`、`newPassword` |
| `sendEmailCode(SendEmailCodeParams)` | `POST /auth/email-code/send` | 字段 `email`、`scene`（`register` / `login` / `reset_password`） |
| `resetPassword(ResetPasswordParams)` | `POST /auth/password/reset` | 字段 `email`、`code`、`newPassword`；成功后清除本地 token |

### 数据记录 `client.data(table)`

`table` 为表标识（`users` 或自定义表 `table_key`），为空时抛出 `ErrorKind::Config`。所有读写只作用于当前登录用户自己的记录。

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `list(ListQuery = {})` | `GET /data/{table}/records` | `ListQuery` 字段 `page`、`per`（1 至 100）、`where`（JSON 字符串）、`sort`；返回 `{items,page,per,pages,total,has_more}` |
| `create(QJsonObject)` | `POST /data/{table}/records` | 新建记录；`users` 表不支持 |
| `get(id)` | `GET /data/{table}/records/{id}` | 读取单条记录；`users` 表的 `id` 为 `openid`；`id` 支持 `QString` 与 `qint64` |
| `update(id, fields)` | `PATCH /data/{table}/records/{id}` | 部分更新记录 |
| `remove(id)` | `DELETE /data/{table}/records/{id}` | 删除记录；`users` 表不支持 |
| `verifyField(id, field, value)` | `POST /data/{table}/records/{id}/fields/{field}/verify` | 校验加密字段，返回 `{match}`；仅 `encrypted_string` 字段可用 |

记录对象字段为 `cf_` 前缀（如 `cf_title`），系统字段固定为 `id`、`openid`、`created_at`、`updated_at`；`users` 表额外包含 `email`、`username`、`status`。加密字段回显恒为 `null`。

### 文件上传 `client.upload()`

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `avatar(bytes, filename = "avatar", contentType = "")` | `POST /upload/avatar` | 上传头像字节，返回 `{url, size}`；jpg / png / webp，最大 2 MB |
| `avatarFromFile(filePath, contentType = "")` | `POST /upload/avatar` | 读取本地文件上传，按扩展名推断类型 |

```cpp
const QJsonObject uploaded = client.upload().avatarFromFile(QStringLiteral("avatar.png"));
QJsonObject fields;
fields.insert(QStringLiteral("avatar"), uploaded.value(QStringLiteral("url")).toString());
client.auth().updateMe(fields);
```

上传成功后可用 `updateMe` 写入用户资料（`users` 表需先定义 `avatar` 字段）。

### 授权与卡密 `client.license()`

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `redeem(code)` | `POST /license/redeem` | 核销授权码，返回 `{grant}` |
| `listStatus()` | `GET /license/status` | 当前用户全部授权状态 `{items}` |
| `getStatus(typeCode)` | `GET /license/status/{typeCode}` | 指定授权类型状态 `{grant}` |

`grant` 字段：`type_code`、`type_name`、`valid`、`status`（1 有效，0 无效或过期）、`permanent`、`started_at`、`expires_at`。

### 沙箱 `client.sandbox()`

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `reset()` | `POST /sandbox/reset` | 仅沙箱模式可用；重置为预置示例数据并令旧沙箱 token 失效 |

## 配置项（`mub::Options`）

| 字段 | 说明 |
|:---|:---|
| `baseUrl` | 默认 `https://api.mclinyunhai.com/mub/v1`；自建代理或本地联调时覆盖 |
| `appId` / `appKey` | 正式模式必填 |
| `sandboxKey` | 沙箱模式必填，与 `appId` / `appKey` 互斥 |
| `token` | 初始终端用户 token；也可用 `setToken(token)` 设置 |
| `tokenStore` | `std::shared_ptr<TokenStore>`；登录注册自动写入，登出、重置密码、token 失效自动清除 |
| `timeoutMs` | 单次请求超时毫秒数，默认 15000；上传至少 30 秒 |
| `headers` | 附加请求头（不会覆盖鉴权相关头） |

```cpp
mub::Options opts;
opts.appId = QStringLiteral("app_xxx");
opts.appKey = QStringLiteral("ak_xxx");
opts.timeoutMs = 15000;
opts.tokenStore = std::make_shared<mub::FileTokenStore>(QStringLiteral("mub.token"));
mub::MubClient client(opts);
```

内置 `mub::MemoryTokenStore` 与 `mub::FileTokenStore`（明文单行文件，写入失败静默忽略）；也可继承 `mub::TokenStore` 自行实现（如用 Windows 凭据管理器或 QSettings 保存）。

## 错误处理

所有失败抛出 `mub::MubException`（继承 `std::exception`，`what()` 返回 UTF-8 文本）：

| 方法 | 说明 |
|:---|:---|
| `kind()` | `ErrorKind::Api` 业务错误 / `Network` 网络或超时 / `Http` 非标准响应 / `Config` 参数错误 |
| `code()` | 业务错误码，成功为 `0`；网络与配置错误为 `0` |
| `message()` | 错误描述（`QString`） |
| `httpStatus()` | HTTP 状态码 |
| `requestId()` | 请求追踪编号，可在应用「调试日志」检索 |
| `payload()` | 错误响应中的 `data`（字段校验失败时包含 `errors`） |
| `errors()` | `QList<FieldError>`（`field`、`message`），仅字段校验失败时有值 |
| `retryable()` | 是否建议重试：`42901`、`50000` 至 `50301` 与网络错误为 `true` |
| `isValidationError()` | 是否字段校验失败（40002） |
| `isAuthError()` | 是否用户登录态失效（40104 / 40105 / 40106） |

```cpp
try {
    mub::LoginParams login;
    login.account = account;
    login.password = password;
    client.auth().login(login);
} catch (const mub::MubException &e) {
    if (e.isValidationError()) {
        for (const mub::FieldError &fe : e.errors()) {
            qWarning() << fe.field << fe.message;
        }
    } else if (e.isAuthError()) {
        clearLocalSession();
    } else if (e.code() == 42901) {
        // 延后重试
    } else {
        qWarning() << e.code() << e.message() << e.requestId();
    }
}
```

常见错误码：`40002` 字段校验失败、`40100` 账号或密码错误、`40103` AppKey 错误、`40104` 未登录或 token 失效、`40105` token 已撤销、`40303` 未绑定有效套餐、`40311` 存储已满、`40401` 数据表不存在、`40402` 记录不存在、`40901` 唯一字段冲突、`40904` 账号已存在、`40905` 授权码不可核销、`42901` 请求过于频繁、`42902` 套餐日额度用完。完整列表见文档站「API 接口文档 - 错误码」。

## 注意事项

- 应用未绑定有效套餐时只允许只读请求（GET），写操作返回 `40303`；套餐配额由服务端控制，SDK 不做本地拦截。
- `users` 系统表不支持新建与删除记录，只能读取与更新自定义字段。
- 加密字段写入后只存哈希，响应恒为 `null`，只能通过 `verifyField` 比对。
- 单设备登录模式下新登录会让旧 token 返回 `40105`，SDK 会自动清除本地保存的 token。
- 头像上传的 multipart 字段名固定为 `file`。
- 空请求体（如 `POST /auth/logout`）由 SDK 自动发送零长度请求体，无需手动处理。

## 版本

当前版本 `1.0.0`（`mub::MubClient::version()` 与 `mub::kVersion`），对应 MUB 对外接口 `v1`。
