#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMutex>
#include <QPair>
#include <QString>
#include <exception>
#include <memory>

class QNetworkAccessManager;

namespace mub {

class MubClient;

/// SDK 版本号。
constexpr const char *kVersion = "1.0.0";

/// 错误类别。
enum class ErrorKind {
    Api,      ///< 服务端返回业务错误（success=false 或 code != 0）
    Network,  ///< 请求未送达或超时
    Http,     ///< HTTP 状态异常且响应不是标准套壳 JSON
    Config,   ///< 构造参数或调用参数不合法，未发出请求
};

/// 字段校验失败项（40002）。
struct FieldError {
    QString field;
    QString message;
};

/// MUB SDK 统一异常。
class MubException : public std::exception {
public:
    MubException(ErrorKind kind, int code, const QString &message, int httpStatus = 0,
                 const QString &requestId = QString(), const QJsonObject &payload = QJsonObject(),
                 const QList<FieldError> &errors = QList<FieldError>(), bool retryable = false);

    ErrorKind kind() const;
    int code() const;
    int httpStatus() const;
    QString message() const;
    QString requestId() const;
    QJsonObject payload() const;
    QList<FieldError> errors() const;
    bool retryable() const;
    bool isValidationError() const;
    bool isAuthError() const;

    /// 按业务错误码判断是否可重试：42901、50000 至 50399。
    static bool isRetryableCode(int code);

    const char *what() const noexcept override;

private:
    ErrorKind m_kind;
    int m_code;
    QString m_message;
    int m_httpStatus;
    QString m_requestId;
    QJsonObject m_payload;
    QList<FieldError> m_errors;
    bool m_retryable;
    QByteArray m_what;
};

/// 终端用户 token 持久化适配。
class TokenStore {
public:
    virtual ~TokenStore() = default;

    /// 读取 token；没有时返回空字符串。
    virtual QString get() const = 0;

    /// 保存 token；传空字符串表示清除。
    virtual void save(const QString &token) = 0;
};

/// 内存 token 存储，适合测试或单次会话。
class MemoryTokenStore : public TokenStore {
public:
    explicit MemoryTokenStore(const QString &initial = QString());

    QString get() const override;
    void save(const QString &token) override;

private:
    QString m_token;
};

/// 本地文件 token 存储：一个文件只存一行 token，写入失败静默忽略。
class FileTokenStore : public TokenStore {
public:
    explicit FileTokenStore(const QString &path);

    QString get() const override;
    void save(const QString &token) override;
    QString path() const;

private:
    QString m_path;
};

/// MubClient 构造选项。
struct Options {
    /// 接口基础地址，默认 https://api.mclinyunhai.com/mub/v1。
    QString baseUrl = QStringLiteral("https://api.mclinyunhai.com/mub/v1");
    /// 应用 AppID（app_ 开头），与 appKey 成对出现。
    QString appId;
    /// 应用 AppKey（ak_ 开头）。
    QString appKey;
    /// 沙箱密钥（sbx_ 开头）；配置后进入沙箱模式，不能与 appId / appKey 同时使用。
    QString sandboxKey;
    /// 终端用户初始 token。
    QString token;
    /// token 持久化适配；登录注册自动写入，登出与失效自动清除。
    std::shared_ptr<TokenStore> tokenStore;
    /// 单次请求超时毫秒数，默认 15000。
    int timeoutMs = 15000;
    /// 附加请求头（不会覆盖鉴权相关头）。
    QList<QPair<QString, QString>> headers;
};

struct RegisterParams {
    QString email;
    QString username;
    QString password;
    /// 注册邮箱验证码；应用开启注册邮箱验证时必填。
    QString code;
};

struct LoginParams {
    /// 邮箱或用户名。
    QString account;
    QString password;
};

struct ChangePasswordParams {
    QString oldPassword;
    QString newPassword;
};

struct SendEmailCodeParams {
    QString email;
    /// register / login / reset_password。
    QString scene;
};

struct ResetPasswordParams {
    QString email;
    QString code;
    QString newPassword;
};

struct ListQuery {
    int page = 0;
    int per = 0;
    /// 过滤条件，对应接口的 where 参数，值为 JSON 字符串（如 {"cf_score":{"gt":5}}）。
    QString where;
    /// 排序，格式「字段:asc|desc」，如 id:desc、cf_score:desc。
    QString sort;
};

/// 终端用户认证接口（/auth 下的接口）。
class AuthApi {
public:
    /// 注册终端用户（POST /auth/register）；成功后自动保存 token。
    QJsonObject registerUser(const RegisterParams &params);
    /// 邮箱或用户名 + 密码登录（POST /auth/login）；成功后自动保存 token。
    QJsonObject login(const LoginParams &params);
    /// 当前会话登出（POST /auth/logout），成功后清除本地 token。
    QJsonObject logout();
    /// 登出全部设备（POST /auth/logout-all），成功后清除本地 token。
    QJsonObject logoutAll();
    /// 当前登录用户（GET /auth/me）。
    QJsonObject me();
    /// 更新用户表自定义字段（PATCH /auth/me）。
    QJsonObject updateMe(const QJsonObject &fields);
    /// 修改密码（POST /auth/password/change）。
    QJsonObject changePassword(const ChangePasswordParams &params);
    /// 发送邮箱验证码（POST /auth/email-code/send）。
    QJsonObject sendEmailCode(const SendEmailCodeParams &params);
    /// 邮箱验证码重置密码（POST /auth/password/reset）；成功后清除本地 token。
    QJsonObject resetPassword(const ResetPasswordParams &params);

private:
    friend class MubClient;
    explicit AuthApi(MubClient *client);
    MubClient *m_client;
};

/// 数据表记录接口（/data/{table}/records 系列），所有读写仅作用于当前登录用户自己的记录。
class DataApi {
public:
    /// 表标识（users 或自定义表 table_key）。
    QString table() const;
    /// 查询记录列表（GET /data/{table}/records）。
    QJsonObject list(const ListQuery &query = ListQuery());
    /// 新建记录（POST /data/{table}/records）；users 系统表不支持。
    QJsonObject create(const QJsonObject &fields);
    /// 读取单条记录（GET /data/{table}/records/{id}）。
    QJsonObject get(const QString &id);
    QJsonObject get(qint64 id);
    /// 部分更新记录（PATCH /data/{table}/records/{id}）。
    QJsonObject update(const QString &id, const QJsonObject &fields);
    QJsonObject update(qint64 id, const QJsonObject &fields);
    /// 删除记录（DELETE /data/{table}/records/{id}）；users 系统表不支持。
    QJsonObject remove(const QString &id);
    QJsonObject remove(qint64 id);
    /// 校验加密字段（POST /data/{table}/records/{id}/fields/{field}/verify），返回 { match }。
    QJsonObject verifyField(const QString &id, const QString &field, const QString &value);
    QJsonObject verifyField(qint64 id, const QString &field, const QString &value);

private:
    friend class MubClient;
    DataApi(MubClient *client, const QString &table);
    QJsonObject getInternal(const QString &id);
    QJsonObject updateInternal(const QString &id, const QJsonObject &fields);
    QJsonObject removeInternal(const QString &id);
    QJsonObject verifyInternal(const QString &id, const QString &field, const QString &value);
    MubClient *m_client;
    QString m_table;
};

/// 文件上传接口（/upload 下的接口）。
class UploadApi {
public:
    /// 上传头像字节数据（POST /upload/avatar），返回 { url, size }。
    QJsonObject avatar(const QByteArray &bytes, const QString &filename = QStringLiteral("avatar"),
                       const QString &contentType = QString());
    /// 读取本地文件上传头像（POST /upload/avatar），按扩展名推断类型。
    QJsonObject avatarFromFile(const QString &filePath, const QString &contentType = QString());

private:
    friend class MubClient;
    explicit UploadApi(MubClient *client);
    MubClient *m_client;
};

/// 授权码与授权状态接口（/license 下的接口）。
class LicenseApi {
public:
    /// 核销授权码（POST /license/redeem），返回 { grant }。
    QJsonObject redeem(const QString &code);
    /// 当前用户全部授权状态（GET /license/status），返回 { items }。
    QJsonObject listStatus();
    /// 指定授权类型的状态（GET /license/status/{typeCode}），返回 { grant }。
    QJsonObject getStatus(const QString &typeCode);

private:
    friend class MubClient;
    explicit LicenseApi(MubClient *client);
    MubClient *m_client;
};

/// 沙箱专用动作。
class SandboxApi {
public:
    /// 重置当前沙箱为预置示例数据（POST /sandbox/reset）；仅沙箱模式可用。
    QJsonObject reset();

private:
    friend class MubClient;
    explicit SandboxApi(MubClient *client);
    MubClient *m_client;
};

/**
 * MUB 通用调用客户端（同步接口，基于 Qt Network）。
 *
 * 两种凭证模式，二选一：
 * - 正式模式：appId + appKey；
 * - 沙箱模式：sandboxKey（sbx_ 开头），自动以 /sandbox 为前缀，只发 X-Sandbox-Key。
 *
 * 所有方法为同步阻塞调用（内部使用 QEventLoop），需要在 QCoreApplication / QGuiApplication
 * 实例存在后使用；GUI 线程调用请放到工作线程或 QtConcurrent::run，避免界面卡顿。
 * 资源方法返回响应套壳里的 data（QJsonObject，data 为 null 时返回空对象）；业务失败抛出 MubException。
 */
class MubClient {
public:
    explicit MubClient(const Options &options);
    MubClient(const QString &appId, const QString &appKey);
    ~MubClient();

    MubClient(const MubClient &) = delete;
    MubClient &operator=(const MubClient &) = delete;

    /// SDK 版本号。
    static QString version();

    QString baseUrl() const;
    bool isSandbox() const;
    QString token() const;
    /// 手动更新当前 token；传空字符串清除。
    void setToken(const QString &token);

    AuthApi auth();
    DataApi data(const QString &table);
    UploadApi upload();
    LicenseApi license();
    SandboxApi sandbox();

    /// 通用请求入口（无请求体）：任何未单独封装的接口都可以直接调用，返回响应中的 data。
    QJsonObject request(const QByteArray &method, const QString &path,
                        const QList<QPair<QString, QString>> &query = QList<QPair<QString, QString>>());
    /// 通用请求入口（带 JSON 请求体）。
    QJsonObject request(const QByteArray &method, const QString &path,
                        const QList<QPair<QString, QString>> &query, const QJsonObject &body);

private:
    friend class AuthApi;
    friend class DataApi;
    friend class UploadApi;
    friend class LicenseApi;
    friend class SandboxApi;

    struct SendOptions {
        QByteArray method;
        QString path;
        QList<QPair<QString, QString>> query;
        QByteArray body;
        bool hasBody = false;
        bool isMultipart = false;
        QByteArray fileBytes;
        QString filename;
        QString contentType;
        bool root = false;
        int timeoutOverrideMs = 0;
    };

    QJsonObject send(const SendOptions &options);
    QJsonObject sendJson(const QByteArray &method, const QString &path, const QJsonObject *body = nullptr,
                         const QList<QPair<QString, QString>> &query = QList<QPair<QString, QString>>());
    QJsonObject sendMultipart(const QByteArray &bytes, const QString &filename, const QString &contentType);
    QJsonObject sendRoot(const QByteArray &method, const QString &path);
    void clearToken();

    QNetworkAccessManager *m_nam = nullptr;
    QString m_baseUrl;
    QString m_appId;
    QString m_appKey;
    QString m_sandboxKey;
    bool m_sandbox = false;
    int m_timeoutMs = 15000;
    QList<QPair<QString, QString>> m_headers;
    std::shared_ptr<TokenStore> m_tokenStore;
    mutable QMutex m_tokenMutex;
    QString m_token;
};

} // namespace mub
