#include "LauncherSupport.hpp"
#include <QJsonArray>
#include <QPointer>
#include <QUuid>

LauncherSupport::LauncherSupport(QObject* parent) : QObject(parent), transport_(makeLauncherSupportTransport()) {
    status_ = available() ? QStringLiteral("Подключение…") : QStringLiteral("Чат доступен в официальной сборке RuTool.");
}
void LauncherSupport::configure(const QString& dataRoot) { transport_->configure(dataRoot); }
void LauncherSupport::setPortalSession(const QByteArray& session) {
    if (portalSession_ == session) return;
    portalSession_ = session;
    ++sessionRevision_;
    transport_->setPortalSession(session);
    waiting_ = polling_ = false;
    ticket_.clear();
    operatorName_.clear();
    operatorRestricted_ = false;
    messages_.clear();
    cursor_ = 0;
    remaining_ = 10;
    status_ = session.isEmpty() ? QStringLiteral("Войдите в BlueHalo, чтобы написать в поддержку.")
        : available() ? QStringLiteral("Подключение…") : QStringLiteral("Чат доступен в официальной сборке RuTool.");
    emit changed();
}
void LauncherSupport::refresh() { perform(QStringLiteral("messages")); }
void LauncherSupport::send(const QString& message, const QString& gameState) { if (!message.trimmed().isEmpty()) perform(QStringLiteral("send"), message, gameState); }
void LauncherSupport::handoff(const QString& message, const QString& gameState) { perform(QStringLiteral("ticket"), message, gameState); }
void LauncherSupport::closeTicket() { perform(QStringLiteral("close")); }
void LauncherSupport::perform(const QString& action, const QString& message, const QString& gameState) {
    const bool poll = action == QStringLiteral("messages");
    if (portalSession_.isEmpty() || !available() || (poll ? polling_ || waiting_ : waiting_)) return;
    if (poll) polling_ = true; else { waiting_ = true; emit changed(); }
    const QJsonObject input{{QStringLiteral("after"), static_cast<qint64>(cursor_)}, {QStringLiteral("message"), message.trimmed().left(1000)},
        {QStringLiteral("state"), gameState}, {QStringLiteral("version"), QStringLiteral(RUTOOL_APP_VERSION)},
        {QStringLiteral("request"), QUuid::createUuid().toString(QUuid::Id128)}};
    transport_->request(action, input, [self = QPointer<LauncherSupport>(this), poll, revision = sessionRevision_](const QJsonObject result, int code) {
        if (!self || self->sessionRevision_ != revision) return;
        if (poll) self->polling_ = false; else self->waiting_ = false;
        if (code >= 200 && code < 300) {
            self->status_.clear();
            self->ticket_ = result.value(QStringLiteral("ticket")).toString();
            self->operatorName_ = result.value(QStringLiteral("operatorName")).toString();
            self->operatorRestricted_ = result.value(QStringLiteral("operatorRestricted")).toBool();
            self->remaining_ = result.value(QStringLiteral("remaining")).toInt(self->remaining_);
            for (const auto& item : result.value(QStringLiteral("messages")).toArray()) {
                const auto data = item.toObject();
                const auto id = data.value(QStringLiteral("id")).toInteger();
                if (id <= self->cursor_) continue;
                self->cursor_ = id;
                self->messages_.append(data.toVariantMap());
            }
            while (self->messages_.size() > 300) self->messages_.removeFirst();
            if (result.value(QStringLiteral("assistantUnavailable")).toBool()) self->status_ = QStringLiteral("Автоматическая поддержка временно недоступна. Можно обратиться к оператору.");
        } else if (code == 401) {
            self->status_ = QStringLiteral("Сессия BlueHalo истекла. Войдите снова.");
        } else if (code == 423 && result.value(QStringLiteral("operatorRestricted")).toBool()) {
            self->operatorRestricted_ = true;
            self->status_ = QStringLiteral("Вызов оператора временно ограничен.");
        } else if (code == 429) {
            self->status_ = QStringLiteral("Достигнут лимит запросов. Если лимит чата исчерпан, можно обратиться к оператору.");
            if (result.value(QStringLiteral("quota")).toBool()) self->remaining_ = 0;
        } else {
            self->status_ = QStringLiteral("Связь с сервером поддержки недоступна.");
        }
        emit self->changed();
        if (!poll) emit self->actionFinished(code >= 200 && code < 300);
    });
}
