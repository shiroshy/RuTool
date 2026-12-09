#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>

class PortalAccount final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString displayName READ displayName NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    explicit PortalAccount(QObject* parent = nullptr, QNetworkAccessManager* transport = nullptr);
    void configure(const QString& dataRoot);
    QString displayName() const { return displayName_; }
    bool signedIn() const { return !displayName_.isEmpty(); }
    QByteArray supportSession() const { return signedIn() ? session_ : QByteArray{}; }
    bool busy() const { return busy_; }
    QString message() const { return message_; }

    Q_INVOKABLE void login(const QString& username, const QString& password);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void clearMessage();

signals:
    void changed();
    void signedInSuccessfully();

private:
    enum class Action { Session, Login, Logout };
    void request(Action action, const QJsonObject& input = {});
    void saveSession();

    QNetworkAccessManager network_;
    QNetworkAccessManager* transport_;
    QTimer sessionRefresh_;
    QByteArray session_, csrf_;
    QString path_, displayName_, message_;
    bool busy_{};
};
