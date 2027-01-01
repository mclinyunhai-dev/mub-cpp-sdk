<div align="center">

# MUB C++ SDK（Qt）

**MCLINYUNHAI USER BACKEND · 凌云海用户数据与授权认证托管服务**

Qt / C++ 客户端 SDK，覆盖 MUB 对外接口 `mub/v1` 全部能力。

[![platform](https://img.shields.io/static/v1?label=platform&message=Qt%205.15%20%2F%206&color=41CD52&style=for-the-badge)](#)
[![cmake](https://img.shields.io/static/v1?label=CMake&message=mub-cpp-sdk&color=064F8C&style=for-the-badge)](#安装)
[![version](https://img.shields.io/static/v1?label=version&message=1.0.0&color=165DFF&style=for-the-badge)](https://github.com/mclinyunhai-dev/mub-cpp-sdk/releases/tag/v1.0.0)
[![license](https://img.shields.io/static/v1?label=license&message=Apache-2.0&color=3DA639&style=for-the-badge)](LICENSE)
[![api](https://img.shields.io/static/v1?label=API&message=mub%2Fv1&color=165DFF&style=for-the-badge)](https://docs.mclinyunhai.com/zh-cn/mub/overview)

[快速开始](#快速开始) · [接口速查](#接口速查) · [文档](https://docs.mclinyunhai.com/zh-cn/mub/sdk/quick-start) · [更新日志](CHANGELOG.md) · [Apache-2.0](LICENSE)

</div>

---

<table>
  <tr>
    <td align="center" width="25%">
      <sub>CMake 目标</sub><br/>
      <strong>mub-cpp-sdk / mub::cpp</strong>
    </td>
    <td align="center" width="25%">
      <sub>运行环境</sub><br/>
      <strong>Qt 5.15+ / Qt 6，C++17</strong>
    </td>
    <td align="center" width="25%">
      <sub>依赖模块</sub><br/>
      <strong>Qt Core / Qt Network</strong>
    </td>
    <td align="center" width="25%">
      <sub>调用方式</sub><br/>
      <strong>同步阻塞（QEventLoop）</strong>
    </td>
  </tr>
</table>

> **面向没有自建后端的 Qt 桌面与工具类应用**：把终端用户账号、会话、业务数据与授权状态交给 MUB 托管，通过一套统一的 HTTP 接口或 SDK 调用，无需自己搭数据库与认证服务。

<table>
  <tr>
    <td align="center" width="25%">
      <strong>用户认证</strong><br/>
      <sub>注册 · 登录 · 会话 · 改密 · 验证码</sub>
    </td>
    <td align="center" width="25%">
      <strong>数据记录</strong><br/>
      <sub>增删改查 · 过滤 · 排序 · 分页 · 字段校验</sub>
    </td>
    <td align="center" width="25%">
      <strong>授权卡密</strong><br/>
      <sub>核销授权码 · 查询授权状态</sub>
    </td>
    <td align="center" width="25%">
      <strong>上传与沙箱</strong><br/>
      <sub>头像上传 · 沙箱联调与重置</sub>
    </td>
  </tr>
</table>

## 为什么用它

<table>
  <tr>
    <td width="33%" valign="top">
      <strong>双凭证模式</strong><br/>
      <sub>正式模式用 appId + appKey；沙箱模式只填 sandboxKey，地址、请求头、数据隔离由 SDK 自动处理。</sub>
    </td>
    <td width="33%" valign="top">
      <strong>全接口覆盖</strong><br/>
      <sub>免费版到旗舰版的全部对外接口都有对应方法，套餐与配额由服务端校验，SDK 不做本地拦截。</sub>
    </td>
    <td width="33%" valign="top">
      <strong>通用调用入口</strong><br/>
      <sub>request() 可以直接调用任意接口，后续新增接口无需等待 SDK 升级。</sub>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <strong>token 自动管理</strong><br/>
      <sub>注册、登录自动保存；登出、重置密码、token 失效自动清除，内置 Memory / File 两种 TokenStore。</sub>
    </td>
    <td valign="top">
      <strong>统一异常模型</strong><br/>
      <sub>MubException 携带错误类别、业务码、HTTP 状态、请求编号、字段错误与可重试判断。</sub>
    </td>
    <td valign="top">
      <strong>纯 Qt 实现</strong><br/>
      <sub>只依赖 Qt Core 与 Qt Network，兼容 Qt 5.15 与 Qt 6，无第三方库。</sub>
    </td>
  </tr>
</table>

## 安装

CMake 静态库（仓库作为子目录接入）：

```cmake
add_subdirectory(path/to/mub-cpp-sdk)
target_link_libraries(your_app PRIVATE mub::cpp)
```

独立构建：

```bash
cmake -S mub-cpp-sdk -B build -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/mingw_64"
cmake --build build --config Release
```

GitHub Release 同时提供源码包与 `mub-cpp-sdk-1.0.0-qt6.8.3-mingw64.zip`（含头文件与 Release 静态库，适用于 Windows x64 + Qt 6.8.3 MinGW 13.1）。

qmake 老项目：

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
    } catch (const mub::MubException &e) {
        qWarning() << e.code() << e.message() << e.requestId();
    }
    return 0;
}
```

## 双模式

| 模式 | 构造方式 | 请求头 | 地址 |
|:---|:---|:---|:---|
| 正式 | `Options` 填 `appId` + `appKey`，或 `MubClient(appId, appKey)` | `X-App-Id`、`X-App-Key` + `Bearer <token>` | `{baseUrl}/...` |
| 沙箱 | `Options` 只填 `sandboxKey`（`sbx_` 开头） | 只发 `X-Sandbox-Key` + 沙箱 token | `{baseUrl}/sandbox/...` |

```cpp
mub::Options opts;
opts.sandboxKey = QStringLiteral("sbx_xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
mub::MubClient sandbox(opts);
sandbox.sandbox().reset();
mub::LoginParams login;
login.account = QStringLiteral("demo@mclinyunhai.com");
login.password = QStringLiteral("Demo123456");
sandbox.auth().login(login);
```

> [!NOTE]
> 沙箱预置账号 `demo@mclinyunhai.com / Demo123456`，验证码固定 `123456`；预置表 `notes`，预置授权类型 `demo30`，授权码 `SANDBOX-DEMO-30`、`SANDBOX-DEMO-PERM`。沙箱请求不占配额、不计调用量、不写正式数据。

> [!WARNING]
> 所有方法为同步阻塞调用（内部使用 `QEventLoop`），需要先创建 `QCoreApplication` / `QGuiApplication`。GUI 线程调用请放到工作线程（`QThread`、`QtConcurrent::run`），每个线程使用自己的 `MubClient` 实例。

## 接口速查

<details>
<summary><strong>终端用户认证</strong> · <code>client.auth()</code></summary>

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `registerUser(RegisterParams)` | `POST /auth/register` | 字段 `email`、`username`、`password`、可选 `code`；成功后保存 token |
| `login(LoginParams)` | `POST /auth/login` | 字段 `account`（邮箱或用户名）、`password`；成功后保存 token |
| `logout()` | `POST /auth/logout` | 当前会话登出，清除本地 token |
| `logoutAll()` | `POST /auth/logout-all` | 登出全部设备，清除本地 token |
| `me()` | `GET /auth/me` | 当前用户对象（内置字段 + 用户表自定义字段） |
| `updateMe(QJsonObject)` | `PATCH /auth/me` | 更新用户表自定义字段 |
| `changePassword(ChangePasswordParams)` | `POST /auth/password/change` | 字段 `oldPassword`、`newPassword` |
| `sendEmailCode(SendEmailCodeParams)` | `POST /auth/email-code/send` | 字段 `email`、`scene` |
| `resetPassword(ResetPasswordParams)` | `POST /auth/password/reset` | 字段 `email`、`code`、`newPassword`；成功后清除本地 token |

</details>

<details>
<summary><strong>数据记录</strong> · <code>client.data(table)</code></summary>

`table` 为表标识（`users` 或自定义表 `table_key`），为空时抛出 `ErrorKind::Config`。所有读写只作用于当前登录用户自己的记录。

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `list(ListQuery = {})` | `GET /data/{table}/records` | `page`、`per`、`where`（JSON 字符串）、`sort` |
| `create(QJsonObject)` | `POST /data/{table}/records` | 新建记录；`users` 表不支持 |
| `get(id)` | `GET /data/{table}/records/{id}` | 读取单条记录；`users` 表的 `id` 为 `openid`；`id` 支持 `QString` 与 `qint64` |
| `update(id, fields)` | `PATCH /data/{table}/records/{id}` | 部分更新记录 |
| `remove(id)` | `DELETE /data/{table}/records/{id}` | 删除记录；`users` 表不支持 |
| `verifyField(id, field, value)` | `POST /data/{table}/records/{id}/fields/{field}/verify` | 校验加密字段，返回 `{match}`；仅 `encrypted_string` 字段可用 |

</details>

<details>
<summary><strong>文件上传</strong> · <code>client.upload()</code></summary>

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

</details>

<details>
<summary><strong>授权与卡密</strong> · <code>client.license()</code></summary>

| 方法 | HTTP 与路径 | 说明 |
|:---|:---|:---|
| `redeem(code)` | `POST /license/redeem` | 核销授权码，返回 `{grant}` |
| `listStatus()` | `GET /license/status` | 当前用户全部授权状态 `{items}` |
| `getStatus(typeCode)` | `GET /license/status/{typeCode}` | 指定授权类型状态 `{grant}` |

`grant` 字段：`type_code`、`type_name`、`valid`、`status`、`permanent`、`started_at`、`expires_at`。

</details>

<details>
<summary><strong>沙箱与通用调用</strong></summary>

| 方法 | 说明 |
|:---|:---|
| `client.sandbox().reset()` | `POST /sandbox/reset`，仅沙箱模式可用 |
| `client.request(method, path, query)` | 通用 GET / DELETE 等无请求体调用 |
| `client.request(method, path, query, body)` | 通用带 JSON 请求体调用 |

```cpp
const QJsonObject me = client.request(QByteArrayLiteral("GET"), QStringLiteral("/auth/me"));
const QJsonObject page = client.request(
    QByteArrayLiteral("GET"),
    QStringLiteral("/data/notes/records"),
    {{QStringLiteral("page"), QStringLiteral("1")},
     {QStringLiteral("per"), QStringLiteral("20")},
     {QStringLiteral("sort"), QStringLiteral("id:desc")}});
```

</details>

## 配置与错误

<details>
<summary><strong>配置项 mub::Options</strong></summary>

| 字段 | 说明 |
|:---|:---|
| `baseUrl` | 默认 `https://api.mclinyunhai.com/mub/v1` |
| `appId` / `appKey` | 正式模式必填 |
| `sandboxKey` | 沙箱模式必填，与 `appId` / `appKey` 互斥 |
| `token` | 初始终端用户 token；也可用 `setToken(token)` |
| `tokenStore` | `std::shared_ptr<TokenStore>`，内置 `MemoryTokenStore` 与 `FileTokenStore` |
| `timeoutMs` | 单次请求超时，默认 15000；上传至少 30 秒 |
| `headers` | 附加请求头（不会覆盖鉴权相关头） |

```cpp
mub::Options opts;
opts.appId = QStringLiteral("app_xxx");
opts.appKey = QStringLiteral("ak_xxx");
opts.tokenStore = std::make_shared<mub::FileTokenStore>(QStringLiteral("mub.token"));
mub::MubClient client(opts);
```

</details>

所有失败抛出 `mub::MubException`（继承 `std::exception`，`what()` 返回 UTF-8 文本），方法包括 `kind()`、`code()`、`message()`、`httpStatus()`、`requestId()`、`payload()`、`errors()`、`retryable()`、`isValidationError()`、`isAuthError()`。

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
    } else {
        qWarning() << e.code() << e.message() << e.requestId();
    }
}
```

常见错误码：`40002` 字段校验失败、`40100` 账号或密码错误、`40103` AppKey 错误、`40104` 未登录或 token 失效、`40105` token 已撤销、`40303` 未绑定有效套餐、`40311` 存储已满、`40401` 数据表不存在、`40402` 记录不存在、`40901` 唯一字段冲突、`40904` 账号已存在、`40905` 授权码不可核销、`42901` 请求过于频繁、`42902` 套餐日额度用完。完整列表见[错误码文档](https://docs.mclinyunhai.com/zh-cn/mub/api/errors)。

## 相关链接

<table>
  <tr>
    <td align="center" width="33%">
      <a href="https://docs.mclinyunhai.com/zh-cn/mub/sdk/quick-start"><strong>SDK 接入指南</strong></a><br/>
      <sub>安装、初始化与首次调用</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://docs.mclinyunhai.com/zh-cn/mub/api/quick-start"><strong>API 文档</strong></a><br/>
      <sub>全部对外接口与字段说明</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://github.com/mclinyunhai-dev/mub-cpp-sdk/releases"><strong>GitHub Releases</strong></a><br/>
      <sub>版本发布包与校验和</sub>
    </td>
  </tr>
</table>

## 许可证

本项目采用 [Apache License 2.0](LICENSE) 开源许可。MUB 服务本身与 MCLINYUNHAI、凌云海等名称与标志不在许可范围内。
