#pragma once
#include <QObject>
#include <QJsonObject>
#include <QUrl>
#include <functional>
#include <memory>

class LauncherSupportTransport : public QObject {
public:
    using Reply = std::function<void(QJsonObject, int)>;
    using QObject::QObject;
    virtual bool available() const = 0;
    virtual void setPortalSession(const QByteArray&) {}
    virtual void configure(const QString& dataRoot) = 0;
    virtual void request(const QString& operation, const QJsonObject& input, Reply reply) = 0;
};
std::unique_ptr<LauncherSupportTransport> makeLauncherSupportTransport();

class LauncherSupport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString ticket READ ticket NOTIFY changed)
    Q_PROPERTY(QString operatorName READ operatorName NOTIFY changed)
    Q_PROPERTY(bool operatorRestricted READ operatorRestricted NOTIFY changed)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY changed)
    Q_PROPERTY(int remaining READ remaining NOTIFY changed)
public:
    explicit LauncherSupport(QObject* parent = nullptr);
    void configure(const QString& dataRoot);
    void setPortalSession(const QByteArray& session);
    bool available() const { return transport_->available(); }
    bool waiting() const { return waiting_; }
    QString status() const { return status_; }
    QString ticket() const { return ticket_; }
    QString operatorName() const { return operatorName_; }
    bool operatorRestricted() const { return operatorRestricted_; }
    QVariantList messages() const { return messages_; }
    int remaining() const { return remaining_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void send(const QString& message, const QString& gameState);
    Q_INVOKABLE void handoff(const QString& message, const QString& gameState);
    Q_INVOKABLE void closeTicket();

signals:
    void changed();
    void actionFinished(bool accepted);

private:
    void perform(const QString& action, const QString& message = {}, const QString& gameState = {});
    std::unique_ptr<LauncherSupportTransport> transport_;
    QVariantList messages_;
    QString status_, ticket_, operatorName_;
    qsizetype cursor_{};
    int remaining_{10};
    bool waiting_{}, polling_{}, operatorRestricted_{};
    QByteArray portalSession_;
    quint64 sessionRevision_{};
};
