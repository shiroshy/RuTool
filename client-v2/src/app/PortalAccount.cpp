#include "PortalAccount.hpp"
#include <rutool/platform/Crypto.hpp>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkCookie>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

namespace {
const auto origin = QByteArrayLiteral("https://bluehalo.site");
const auto cookieName = QByteArrayLiteral("__Host-rutoolPortal");
const auto entropy = QByteArrayLiteral("RuTool BlueHalo session v1");

bool validToken(const QByteArray& token) {
    static const QRegularExpression syntax(QStringLiteral("^[A-Za-z0-9_-]{43}$"));
    return syntax.match(QString::fromLatin1(token)).hasMatch();
}
}

PortalAccount::PortalAccount(QObject* parent, QNetworkAccessManager* transport)
    : QObject(parent), transport_(transport ? transport : &network_) {
    sessionRefresh_.setParent(this);
    sessionRefresh_.setObjectName(QStringLiteral("portalSessionRefresh"));
    sessionRefresh_.setSingleShot(true);
    connect(&sessionRefresh_, &QTimer::timeout, this, [this] {
        if (session_.isEmpty()) return;
        if (busy_) sessionRefresh_.start(15'000);
        else request(Action::Session);
    });
}

void PortalAccount::configure(const QString& dataRoot) {
    if (dataRoot.isEmpty() || !path_.isEmpty()) return;
    path_ = QDir(dataRoot).filePath(QStringLiteral("bluehalo-session.dat"));
    QFile saved(path_);
    if (!saved.open(QIODevice::ReadOnly) || saved.size() > 4096) return;
    auto decrypted = rutool::platform::unprotectUser(saved.readAll(), entropy);
    if (!decrypted || !validToken(decrypted->bytes())) return;
    session_ = decrypted->bytes();
    request(Action::Session);
}
void PortalAccount::saveSession() {
    if (path_.isEmpty()) return;
    if (session_.isEmpty()) { QFile::remove(path_); return; }
    const auto protectedSession = rutool::platform::protectUser(session_, entropy);
    if (!protectedSession) return;
    if (!QDir().mkpath(QFileInfo(path_).absolutePath())) return;
    QSaveFile output(path_);
    if (output.open(QIODevice::WriteOnly) && output.write(*protectedSession) == protectedSession->size()) output.commit();
}
void PortalAccount::clearMessage() {
    if (message_.isEmpty() || busy_) return;
    message_.clear();
    emit changed();
}
void PortalAccount::login(const QString& username, const QString& password) {
    if (busy_ || signedIn() || password.isEmpty() || password.size() > 256) return;
    if (username.trimmed().isEmpty() || username.size() > 64) return;
    request(Action::Login, {{QStringLiteral("username"), username.trimmed()}, {QStringLiteral("password"), password}});
}
void PortalAccount::logout() {
    if (!busy_ && signedIn()) request(Action::Logout);
}
void PortalAccount::request(Action action, const QJsonObject& input) {
    const auto route = action == Action::Login ? "/login" : action == Action::Logout ? "/logout" : "/session";
    QNetworkRequest request{QUrl(QString::fromLatin1(origin + "/portal/api" + route))};
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Origin", origin);
    request.setRawHeader("Accept", "application/json");
    if (!session_.isEmpty()) request.setRawHeader("Cookie", cookieName + '=' + session_);
    if (action == Action::Logout) request.setRawHeader("X-CSRF-Token", csrf_);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    busy_ = true;
    message_.clear();
    emit changed();

    auto* reply = action == Action::Session ? transport_->get(request) : transport_->post(request, QJsonDocument(input).toJson(QJsonDocument::Compact));
    reply->setReadBufferSize(32769);
    auto* watchdog = new QTimer(reply);
    watchdog->setSingleShot(true);
    connect(watchdog, &QTimer::timeout, reply, &QNetworkReply::abort);
    watchdog->start(15000);
    connect(reply, &QIODevice::readyRead, this, [reply] { if (reply->bytesAvailable() > 32768) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, action] {
        const auto transportOk = reply->error() == QNetworkReply::NoError;
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto bytes = reply->read(32769);
        const auto cookies = reply->header(QNetworkRequest::SetCookieHeader).value<QList<QNetworkCookie>>();
        reply->deleteLater();
        busy_ = false;
        bool succeeded = false;
        if (transportOk && status == 200 && bytes.size() <= 32768) {
            const auto document = QJsonDocument::fromJson(bytes);
            const auto user = document.object().value(QStringLiteral("user"));
            if (user.isNull() && action != Action::Login) {
                session_.clear();
                csrf_.clear();
                displayName_.clear();
                saveSession();
                succeeded = true;
            } else if (user.isObject() && action != Action::Logout) {
                const auto profile = user.toObject();
                const auto name = profile.value(QStringLiteral("displayName")).toString().trimmed().left(80);
                const auto csrf = profile.value(QStringLiteral("csrf")).toString().toLatin1();
                auto token = action == Action::Login ? QByteArray{} : session_;
                for (const auto& cookie : cookies) {
                    if (cookie.name() == cookieName && cookie.isSecure() && cookie.isHttpOnly() &&
                        cookie.path() == QStringLiteral("/") && cookie.domain().isEmpty()) token = cookie.value();
                }
                if (!name.isEmpty() && validToken(csrf) && validToken(token)) {
                    const bool changedToken = session_ != token;
                    session_ = token;
                    csrf_ = csrf;
                    displayName_ = name;
                    if (changedToken) saveSession();
                    succeeded = true;
                }
            }
        }
        if (status == 401 && action == Action::Logout) {
            session_.clear();
            csrf_.clear();
            displayName_.clear();
            saveSession();
            succeeded = true;
        }
        if (!succeeded) {
            if (status == 401 && action == Action::Login) message_ = QStringLiteral("Неверное имя пользователя или пароль.");
            else if (status == 429) message_ = QStringLiteral("Слишком много попыток. Попробуйте позже.");
            else if (status == 400 && action == Action::Login) message_ = QStringLiteral("Проверьте имя пользователя и пароль.");
            else message_ = QStringLiteral("BlueHalo сейчас недоступен. Попробуйте ещё раз.");
        }
        if (session_.isEmpty()) sessionRefresh_.stop();
        else if (succeeded) sessionRefresh_.start(6 * 60 * 60 * 1000);
        else if (action == Action::Session) sessionRefresh_.start(signedIn() ? 60'000 : 15'000);
        emit changed();
        if (succeeded && action == Action::Login) emit signedInSuccessfully();
    });
}
