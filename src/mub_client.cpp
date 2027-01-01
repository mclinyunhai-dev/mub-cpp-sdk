#include "mub_client.h"

#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStringList>
#include <QTimer>
#include <QUrl>

namespace mub {

namespace {

QString encodeComponent(const QString &value)
{
    const QByteArray encoded = QUrl::toPercentEncoding(value);
    return QString::fromLatin1(encoded.constData(), encoded.size());
}

QString encodeSegment(const QString &value)
{
    const QByteArray encoded = QUrl::toPercentEncoding(value);
    return QString::fromLatin1(encoded.constData(), encoded.size());
}

bool isReservedHeader(const QString &name)
{
    const QString lower = name.trimmed().toLower();
    return lower == QStringLiteral("accept") || lower == QStringLiteral("content-type")
        || lower == QStringLiteral("authorization") || lower == QStringLiteral("x-app-id")
        || lower == QStringLiteral("x-app-key") || lower == QStringLiteral("x-sandbox-key");
}

Options makeAppOptions(const QString &appId, const QString &appKey)
{
    Options options;
    options.appId = appId;
    options.appKey = appKey;
    return options;
}

} // namespace

/* ---------------- MubException ---------------- */

MubException::MubException(ErrorKind kind, int code, const QString &message, int httpStatus,
                           const QString &requestId, const QJsonObject &payload,
                           const QList<FieldError> &errors, bool retryable)
    : m_kind(kind),
      m_code(code),
      m_message(message),
      m_httpStatus(httpStatus),
      m_requestId(requestId),
      m_payload(payload),
      m_errors(errors),
      m_retryable(retryable)
{
    if (kind == ErrorKind::Api) {
        m_what = QStringLiteral("[%1] %2").arg(code).arg(message).toUtf8();
    } else {
        m_what = message.toUtf8();
    }
    if (m_what.isEmpty()) {
        m_what = QByteArrayLiteral("MUB request failed");
    }
}

ErrorKind MubException::kind() const { return m_kind; }
int MubException::code() const { return m_code; }
int MubException::httpStatus() const { return m_httpStatus; }
QString MubException::message() const { return m_message; }
QString MubException::requestId() const { return m_requestId; }
QJsonObject MubException::payload() const { return m_payload; }
QList<FieldError> MubException::errors() const { return m_errors; }
bool MubException::retryable() const { return m_retryable; }

bool MubException::isValidationError() const
{
    return m_kind == ErrorKind::Api && m_code == 40002;
}

bool MubException::isAuthError() const
{
    return m_kind == ErrorKind::Api && (m_code == 40104 || m_code == 40105 || m_code == 40106);
}

bool MubException::isRetryableCode(int code)
{
    return code == 42901 || (code >= 50000 && code < 50400);
}

const char *MubException::what() const noexcept
{
    return m_what.constData();
}

/* ---------------- Token stores ---------------- */

MemoryTokenStore::MemoryTokenStore(const QString &initial)
    : m_token(initial.trimmed())
{
}

QString MemoryTokenStore::get() const
{
    return m_token;
}

void MemoryTokenStore::save(const QString &token)
{
    const QString value = token.trimmed();
    m_token = value.isEmpty() ? QString() : value;
}

FileTokenStore::FileTokenStore(const QString &path)
    : m_path(path)
{
}

QString FileTokenStore::get() const
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    const QByteArray bytes = file.readAll();
    file.close();
    const QString token = QString::fromUtf8(bytes.constData(), bytes.size()).trimmed();
    return token.isEmpty() ? QString() : token;
}

void FileTokenStore::save(const QString &token)
{
    const QString value = token.trimmed();
    if (value.isEmpty()) {
        QFile::remove(m_path);
        return;
    }
    const QFileInfo info(m_path);
    const QString dir = info.absolutePath();
    if (!dir.isEmpty()) {
        QDir().mkpath(dir);
    }
    QFile file(m_path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(value.toUtf8());
        file.close();
    }
}

QString FileTokenStore::path() const
{
    return m_path;
}

/* ---------------- MubClient ---------------- */

MubClient::MubClient(const Options &options)
{
    const QString rawBase = options.baseUrl.trimmed().isEmpty()
        ? QStringLiteral("https://api.mclinyunhai.com/mub/v1")
        : options.baseUrl.trimmed();
    QString base = rawBase;
    while (base.endsWith(QLatin1Char('/'))) {
        base.chop(1);
    }
    const QUrl parsed{base};
    if (!parsed.isValid() || (parsed.scheme() != QStringLiteral("http") && parsed.scheme() != QStringLiteral("https"))) {
        throw MubException(ErrorKind::Config, 0, QStringLiteral("baseUrl 需为 http 或 https 绝对地址"));
    }

    const QString sandboxKey = options.sandboxKey.trimmed();
    const QString appId = options.appId.trimmed();
    const QString appKey = options.appKey.trimmed();
    if (!sandboxKey.isEmpty() && (!appId.isEmpty() || !appKey.isEmpty())) {
        throw MubException(ErrorKind::Config, 0, QStringLiteral("沙箱密钥与 AppID / AppKey 不能同时配置，请二选一"));
    }
    if (sandboxKey.isEmpty() && (appId.isEmpty() || appKey.isEmpty())) {
        throw MubException(ErrorKind::Config, 0, QStringLiteral("缺少凭证：请提供 appId 与 appKey，或提供 sandboxKey"));
    }

    m_baseUrl = base;
    m_appId = appId;
    m_appKey = appKey;
    m_sandboxKey = sandboxKey;
    m_sandbox = !sandboxKey.isEmpty();
    m_timeoutMs = options.timeoutMs > 0 ? options.timeoutMs : 15000;
    m_headers = options.headers;
    m_tokenStore = options.tokenStore;

    QString initial = options.token.trimmed();
    if (initial.isEmpty() && m_tokenStore) {
        initial = m_tokenStore->get().trimmed();
    }
    m_token = initial;
}

MubClient::MubClient(const QString &appId, const QString &appKey)
    : MubClient(makeAppOptions(appId, appKey))
{
}

MubClient::~MubClient()
{
    delete m_nam;
}

QString MubClient::version()
{
    return QString::fromLatin1(kVersion);
}

QString MubClient::baseUrl() const
{
    return m_baseUrl;
}

bool MubClient::isSandbox() const
{
    return m_sandbox;
}

QString MubClient::token() const
{
    QMutexLocker locker(&m_tokenMutex);
    return m_token;
}

void MubClient::setToken(const QString &token)
{
    const QString value = token.trimmed();
    {
        QMutexLocker locker(&m_tokenMutex);
        m_token = value.isEmpty() ? QString() : value;
    }
    if (m_tokenStore) {
        m_tokenStore->save(value);
    }
}

void MubClient::clearToken()
{
    setToken(QString());
}

AuthApi MubClient::auth()
{
    return AuthApi(this);
}

DataApi MubClient::data(const QString &table)
{
    const QString name = table.trimmed();
    if (name.isEmpty()) {
        throw MubException(ErrorKind::Config, 0, QStringLiteral("data(table) 需要有效的表标识"));
    }
    return DataApi(this, name);
}

UploadApi MubClient::upload()
{
    return UploadApi(this);
}

LicenseApi MubClient::license()
{
    return LicenseApi(this);
}

SandboxApi MubClient::sandbox()
{
    return SandboxApi(this);
}

QJsonObject MubClient::request(const QByteArray &method, const QString &path,
                               const QList<QPair<QString, QString>> &query)
{
    return sendJson(method, path, nullptr, query);
}

QJsonObject MubClient::request(const QByteArray &method, const QString &path,
                               const QList<QPair<QString, QString>> &query, const QJsonObject &body)
{
    return sendJson(method, path, &body, query);
}

QJsonObject MubClient::sendJson(const QByteArray &method, const QString &path, const QJsonObject *body,
                                const QList<QPair<QString, QString>> &query)
{
    SendOptions options;
    options.method = method;
    options.path = path;
    options.query = query;
    if (body != nullptr) {
        options.body = QJsonDocument(*body).toJson(QJsonDocument::Compact);
        options.hasBody = true;
    }
    return send(options);
}

QJsonObject MubClient::sendMultipart(const QByteArray &bytes, const QString &filename, const QString &contentType)
{
    SendOptions options;
    options.method = QByteArrayLiteral("POST");
    options.path = QStringLiteral("/upload/avatar");
    options.isMultipart = true;
    options.fileBytes = bytes;
    options.filename = filename.trimmed().isEmpty() ? QStringLiteral("avatar") : filename.trimmed();
    options.contentType = contentType.trimmed().isEmpty() ? QStringLiteral("application/octet-stream") : contentType.trimmed();
    options.timeoutOverrideMs = m_timeoutMs > 30000 ? m_timeoutMs : 30000;
    return send(options);
}

QJsonObject MubClient::sendRoot(const QByteArray &method, const QString &path)
{
    SendOptions options;
    options.method = method;
    options.path = path;
    options.root = true;
    return send(options);
}

QJsonObject MubClient::send(const SendOptions &options)
{
    const QByteArray method = options.method.trimmed().toUpper();

    QString url = m_baseUrl;
    if (m_sandbox && !options.root) {
        url += QStringLiteral("/sandbox");
    }
    QString path = options.path.trimmed();
    if (!path.isEmpty() && path != QStringLiteral("/")) {
        if (!path.startsWith(QLatin1Char('/'))) {
            url += QLatin1Char('/');
        }
        url += path;
    }
    QStringList queryParts;
    for (const auto &pair : options.query) {
        queryParts << encodeComponent(pair.first) + QLatin1Char('=') + encodeComponent(pair.second);
    }
    if (!queryParts.isEmpty()) {
        url += QLatin1Char('?');
        url += queryParts.join(QLatin1Char('&'));
    }

    const QString usedToken = token();

    QNetworkRequest request{QUrl(url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("mub-cpp-sdk/1.0.0"));
    request.setRawHeader("Accept", "application/json");
    for (const auto &header : m_headers) {
        if (!header.first.trimmed().isEmpty() && !isReservedHeader(header.first)) {
            request.setRawHeader(header.first.trimmed().toUtf8(), header.second.toUtf8());
        }
    }
    if (m_sandbox) {
        request.setRawHeader("X-Sandbox-Key", m_sandboxKey.toUtf8());
    } else {
        request.setRawHeader("X-App-Id", m_appId.toUtf8());
        request.setRawHeader("X-App-Key", m_appKey.toUtf8());
    }
    if (!usedToken.isEmpty()) {
        request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + usedToken.toUtf8());
    }

    if (m_nam == nullptr) {
        m_nam = new QNetworkAccessManager();
    }

    const int effectiveTimeout = options.timeoutOverrideMs > 0 ? options.timeoutOverrideMs : m_timeoutMs;

    QNetworkReply *reply = nullptr;
    QBuffer buffer;
    if (options.isMultipart) {
        QHttpMultiPart *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart part;
        QString safeName = options.filename;
        safeName.replace(QLatin1Char('"'), QLatin1Char('_'));
        safeName.replace(QLatin1Char('\r'), QLatin1Char('_'));
        safeName.replace(QLatin1Char('\n'), QLatin1Char('_'));
        part.setHeader(QNetworkRequest::ContentTypeHeader, options.contentType);
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QStringLiteral("form-data; name=\"file\"; filename=\"%1\"").arg(safeName));
        part.setBody(options.fileBytes);
        multiPart->append(part);
        reply = m_nam->post(request, multiPart);
        multiPart->setParent(reply);
    } else if (options.hasBody) {
        buffer.setData(options.body);
        buffer.open(QIODevice::ReadOnly);
        request.setHeader(QNetworkRequest::ContentLengthHeader, static_cast<qint64>(options.body.size()));
        if (method == QByteArrayLiteral("GET") || method == QByteArrayLiteral("DELETE") || method == QByteArrayLiteral("HEAD")) {
            reply = m_nam->sendCustomRequest(request, method);
        } else {
            reply = m_nam->sendCustomRequest(request, method, &buffer);
        }
    } else if (method == QByteArrayLiteral("GET") || method == QByteArrayLiteral("DELETE") || method == QByteArrayLiteral("HEAD")) {
        reply = m_nam->sendCustomRequest(request, method);
    } else {
        buffer.setData(QByteArray());
        buffer.open(QIODevice::ReadOnly);
        request.setHeader(QNetworkRequest::ContentLengthHeader, static_cast<qint64>(0));
        reply = m_nam->sendCustomRequest(request, method, &buffer);
    }

    if (reply == nullptr) {
        throw MubException(ErrorKind::Network, 0, QStringLiteral("网络请求失败：无法创建请求"),
                           0, QString(), QJsonObject(), QList<FieldError>(), true);
    }

    QEventLoop loop;
    bool timedOut = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    timer.start(effectiveTimeout);
    if (!reply->isFinished()) {
        loop.exec();
    }
    timer.stop();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = (status > 0 && !timedOut) ? reply->readAll() : QByteArray();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    if (timedOut) {
        throw MubException(ErrorKind::Network, 0,
                           QStringLiteral("请求超时（%1 ms）").arg(effectiveTimeout),
                           0, QString(), QJsonObject(), QList<FieldError>(), true);
    }
    if (status <= 0) {
        throw MubException(ErrorKind::Network, 0,
                           QStringLiteral("网络请求失败：%1").arg(errorString),
                           0, QString(), QJsonObject(), QList<FieldError>(), true);
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = raw.trimmed().isEmpty() ? QJsonDocument() : QJsonDocument::fromJson(raw, &parseError);
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        const QJsonValue successValue = obj.value(QStringLiteral("success"));
        if (obj.contains(QStringLiteral("success")) && successValue.isBool()) {
            const bool success = successValue.toBool();
            const int code = obj.value(QStringLiteral("code")).toInt(0);
            if (success && code == 0) {
                const QJsonValue dataValue = obj.value(QStringLiteral("data"));
                return dataValue.isObject() ? dataValue.toObject() : QJsonObject();
            }

            const QString message = obj.value(QStringLiteral("message")).toString(QStringLiteral("请求失败"));
            const QString requestId = obj.value(QStringLiteral("request_id")).toString();
            QJsonObject payload;
            if (obj.value(QStringLiteral("data")).isObject()) {
                payload = obj.value(QStringLiteral("data")).toObject();
            }
            QList<FieldError> errors;
            if (payload.value(QStringLiteral("errors")).isArray()) {
                const QJsonArray array = payload.value(QStringLiteral("errors")).toArray();
                for (const QJsonValue &item : array) {
                    if (!item.isObject()) {
                        continue;
                    }
                    const QJsonObject errObj = item.toObject();
                    FieldError fe;
                    fe.field = errObj.value(QStringLiteral("field")).toString();
                    fe.message = errObj.value(QStringLiteral("message")).toString();
                    errors.append(fe);
                }
            }
            const bool retryable = MubException::isRetryableCode(code);
            if ((code == 40104 || code == 40105) && !usedToken.isEmpty() && token() == usedToken) {
                clearToken();
            }
            throw MubException(ErrorKind::Api, code, message, status, requestId, payload, errors, retryable);
        }
    }

    if (status >= 200 && status < 300 && raw.trimmed().isEmpty()) {
        return QJsonObject();
    }

    throw MubException(ErrorKind::Http, 0,
                       QStringLiteral("HTTP %1：响应不是 MUB 标准 JSON 结构").arg(status),
                       status, QString(), QJsonObject(), QList<FieldError>(), status == 429 || status >= 500);
}

/* ---------------- AuthApi ---------------- */

AuthApi::AuthApi(MubClient *client)
    : m_client(client)
{
}

QJsonObject AuthApi::registerUser(const RegisterParams &params)
{
    QJsonObject body;
    body.insert(QStringLiteral("email"), params.email);
    body.insert(QStringLiteral("username"), params.username);
    body.insert(QStringLiteral("password"), params.password);
    if (!params.code.isNull() && !params.code.isEmpty()) {
        body.insert(QStringLiteral("code"), params.code);
    }
    const QJsonObject data = m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/register"), &body);
    const QString token = data.value(QStringLiteral("token")).toString();
    if (!token.isEmpty()) {
        m_client->setToken(token);
    }
    return data;
}

QJsonObject AuthApi::login(const LoginParams &params)
{
    QJsonObject body;
    body.insert(QStringLiteral("account"), params.account);
    body.insert(QStringLiteral("password"), params.password);
    const QJsonObject data = m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/login"), &body);
    const QString token = data.value(QStringLiteral("token")).toString();
    if (!token.isEmpty()) {
        m_client->setToken(token);
    }
    return data;
}

QJsonObject AuthApi::logout()
{
    const QJsonObject data = m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/logout"));
    m_client->clearToken();
    return data;
}

QJsonObject AuthApi::logoutAll()
{
    const QJsonObject data = m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/logout-all"));
    m_client->clearToken();
    return data;
}

QJsonObject AuthApi::me()
{
    return m_client->sendJson(QByteArrayLiteral("GET"), QStringLiteral("/auth/me"));
}

QJsonObject AuthApi::updateMe(const QJsonObject &fields)
{
    return m_client->sendJson(QByteArrayLiteral("PATCH"), QStringLiteral("/auth/me"), &fields);
}

QJsonObject AuthApi::changePassword(const ChangePasswordParams &params)
{
    QJsonObject body;
    body.insert(QStringLiteral("old_password"), params.oldPassword);
    body.insert(QStringLiteral("new_password"), params.newPassword);
    return m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/password/change"), &body);
}

QJsonObject AuthApi::sendEmailCode(const SendEmailCodeParams &params)
{
    QJsonObject body;
    body.insert(QStringLiteral("email"), params.email);
    body.insert(QStringLiteral("scene"), params.scene);
    return m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/email-code/send"), &body);
}

QJsonObject AuthApi::resetPassword(const ResetPasswordParams &params)
{
    QJsonObject body;
    body.insert(QStringLiteral("email"), params.email);
    body.insert(QStringLiteral("code"), params.code);
    body.insert(QStringLiteral("new_password"), params.newPassword);
    const QJsonObject data = m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/auth/password/reset"), &body);
    m_client->clearToken();
    return data;
}

/* ---------------- DataApi ---------------- */

DataApi::DataApi(MubClient *client, const QString &table)
    : m_client(client), m_table(table)
{
}

QString DataApi::table() const
{
    return m_table;
}

QJsonObject DataApi::list(const ListQuery &query)
{
    QList<QPair<QString, QString>> params;
    if (query.page > 0) {
        params.append(qMakePair(QStringLiteral("page"), QString::number(query.page)));
    }
    if (query.per > 0) {
        params.append(qMakePair(QStringLiteral("per"), QString::number(query.per)));
    }
    if (!query.sort.isEmpty()) {
        params.append(qMakePair(QStringLiteral("sort"), query.sort));
    }
    if (!query.where.isEmpty()) {
        params.append(qMakePair(QStringLiteral("where"), query.where));
    }
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table) + QStringLiteral("/records");
    return m_client->sendJson(QByteArrayLiteral("GET"), path, nullptr, params);
}

QJsonObject DataApi::create(const QJsonObject &fields)
{
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table) + QStringLiteral("/records");
    return m_client->sendJson(QByteArrayLiteral("POST"), path, &fields);
}

QJsonObject DataApi::getInternal(const QString &id)
{
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table)
        + QStringLiteral("/records/") + encodeSegment(id);
    return m_client->sendJson(QByteArrayLiteral("GET"), path);
}

QJsonObject DataApi::updateInternal(const QString &id, const QJsonObject &fields)
{
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table)
        + QStringLiteral("/records/") + encodeSegment(id);
    return m_client->sendJson(QByteArrayLiteral("PATCH"), path, &fields);
}

QJsonObject DataApi::removeInternal(const QString &id)
{
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table)
        + QStringLiteral("/records/") + encodeSegment(id);
    return m_client->sendJson(QByteArrayLiteral("DELETE"), path);
}

QJsonObject DataApi::verifyInternal(const QString &id, const QString &field, const QString &value)
{
    const QString path = QStringLiteral("/data/") + encodeSegment(m_table)
        + QStringLiteral("/records/") + encodeSegment(id)
        + QStringLiteral("/fields/") + encodeSegment(field) + QStringLiteral("/verify");
    QJsonObject body;
    body.insert(QStringLiteral("value"), value);
    return m_client->sendJson(QByteArrayLiteral("POST"), path, &body);
}

QJsonObject DataApi::get(const QString &id) { return getInternal(id); }
QJsonObject DataApi::get(qint64 id) { return getInternal(QString::number(id)); }

QJsonObject DataApi::update(const QString &id, const QJsonObject &fields) { return updateInternal(id, fields); }
QJsonObject DataApi::update(qint64 id, const QJsonObject &fields) { return updateInternal(QString::number(id), fields); }

QJsonObject DataApi::remove(const QString &id) { return removeInternal(id); }
QJsonObject DataApi::remove(qint64 id) { return removeInternal(QString::number(id)); }

QJsonObject DataApi::verifyField(const QString &id, const QString &field, const QString &value)
{
    return verifyInternal(id, field, value);
}

QJsonObject DataApi::verifyField(qint64 id, const QString &field, const QString &value)
{
    return verifyInternal(QString::number(id), field, value);
}

/* ---------------- UploadApi ---------------- */

UploadApi::UploadApi(MubClient *client)
    : m_client(client)
{
}

QJsonObject UploadApi::avatar(const QByteArray &bytes, const QString &filename, const QString &contentType)
{
    const QString name = filename.trimmed().isEmpty() ? QStringLiteral("avatar") : filename.trimmed();
    const QString type = contentType.trimmed().isEmpty() ? QStringLiteral("application/octet-stream") : contentType.trimmed();
    return m_client->sendMultipart(bytes, name, type);
}

QJsonObject UploadApi::avatarFromFile(const QString &filePath, const QString &contentType)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        throw MubException(ErrorKind::Config, 0,
                           QStringLiteral("读取文件失败：%1").arg(file.errorString()));
    }
    const QByteArray bytes = file.readAll();
    file.close();
    const QString name = QFileInfo(filePath).fileName();
    QString type = contentType.trimmed();
    if (type.isEmpty()) {
        const QString lower = name.toLower();
        if (lower.endsWith(QStringLiteral(".jpg")) || lower.endsWith(QStringLiteral(".jpeg"))) {
            type = QStringLiteral("image/jpeg");
        } else if (lower.endsWith(QStringLiteral(".png"))) {
            type = QStringLiteral("image/png");
        } else if (lower.endsWith(QStringLiteral(".webp"))) {
            type = QStringLiteral("image/webp");
        } else {
            type = QStringLiteral("application/octet-stream");
        }
    }
    return avatar(bytes, name.isEmpty() ? QStringLiteral("avatar") : name, type);
}

/* ---------------- LicenseApi ---------------- */

LicenseApi::LicenseApi(MubClient *client)
    : m_client(client)
{
}

QJsonObject LicenseApi::redeem(const QString &code)
{
    QJsonObject body;
    body.insert(QStringLiteral("code"), code.trimmed());
    return m_client->sendJson(QByteArrayLiteral("POST"), QStringLiteral("/license/redeem"), &body);
}

QJsonObject LicenseApi::listStatus()
{
    return m_client->sendJson(QByteArrayLiteral("GET"), QStringLiteral("/license/status"));
}

QJsonObject LicenseApi::getStatus(const QString &typeCode)
{
    const QString path = QStringLiteral("/license/status/") + encodeSegment(typeCode);
    return m_client->sendJson(QByteArrayLiteral("GET"), path);
}

/* ---------------- SandboxApi ---------------- */

SandboxApi::SandboxApi(MubClient *client)
    : m_client(client)
{
}

QJsonObject SandboxApi::reset()
{
    if (!m_client->isSandbox()) {
        throw MubException(ErrorKind::Config, 0, QStringLiteral("sandbox.reset 仅在沙箱密钥模式下可用"));
    }
    return m_client->sendRoot(QByteArrayLiteral("POST"), QStringLiteral("/sandbox/reset"));
}

} // namespace mub
