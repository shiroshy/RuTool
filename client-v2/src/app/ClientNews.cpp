#include "ClientController.hpp"
#include <QDir>
#include <QCryptographicHash>
#include <QSet>
#include <QEventLoop>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextDocument>
#include <QtConcurrent>

namespace {
QByteArray fetch(QNetworkAccessManager& network, const QUrl& url, qint64 limit, const rutool::Cancellation& cancel) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(5000);
    auto* reply = network.get(request);
    QByteArray bytes;
    QEventLoop loop;
    QTimer deadline, interruption;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(&interruption, &QTimer::timeout, reply, [&] { if (cancel && cancel->load()) reply->abort(); });
    QObject::connect(reply, &QIODevice::readyRead, &loop, [&] {
        bytes += reply->read(limit + 1 - bytes.size());
        if (bytes.size() > limit) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    deadline.start(7000); interruption.start(150); loop.exec();
    bytes += reply->read(limit + 1 - bytes.size());
    const auto ok = reply->error() == QNetworkReply::NoError && bytes.size() <= limit &&
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
    delete reply;
    return ok ? bytes : QByteArray{};
}
QString plainText(const QString& text) {
    QTextDocument document;
    document.setHtml(text);
    return document.toPlainText().trimmed().left(200);
}
QJsonArray fromPublishedPage(const QByteArray& html) {
    const QRegularExpression article(QStringLiteral(R"news(<article class="news-card">.*?<h2><a href="([^"]+)">([^<]+)</a></h2>(.*?)</article>)news"),
        QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpression image(QStringLiteral(R"news(<img src="([^"]+)")news"));
    auto matches = article.globalMatch(QString::fromUtf8(html));
    QJsonArray items;
    while (items.size() < 3 && matches.hasNext()) {
        const auto item = matches.next();
        items.append(QJsonObject{{QStringLiteral("title"), plainText(item.captured(2))}, {QStringLiteral("url"), item.captured(1)},
            {QStringLiteral("image"), image.match(item.captured(3)).captured(1)}});
    }
    return items;
}
bool save(const QString& path, const QByteArray& bytes) {
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}
QVariantList loadNews(const QString& cachePath, const rutool::Cancellation& cancel) {
    const QDir cache(cachePath);
    const auto index = cache.filePath(QStringLiteral("latest.json"));
    const QUrl origin(QStringLiteral("https://bluehalo.site/"));
    const QRegularExpression articlePath(QStringLiteral("^/news/[A-Za-z0-9-]{1,120}/$"));
    const QRegularExpression imagePath(QStringLiteral("^/news/media/([0-9a-f]{64})[.]webp$"));
    QNetworkAccessManager network;
    const auto document = QJsonDocument::fromJson(fetch(network, origin.resolved(QUrl(QStringLiteral("news/launcher.json"))), 65536, cancel));
    auto items = document.object().value(QStringLiteral("items")).toArray();
    bool online = document.isObject() && document.object().value(QStringLiteral("items")).isArray();
    if (!online && !(cancel && cancel->load())) {
        items = fromPublishedPage(fetch(network, origin.resolved(QUrl(QStringLiteral("news/"))), 512 * 1024, cancel));
        online = !items.isEmpty();
    }
    if (!online) {
        QFile old(index);
        if (old.open(QIODevice::ReadOnly) && old.size() <= 65536) items = QJsonDocument::fromJson(old.readAll()).array();
    }
    const bool cacheReady = QDir().mkpath(cachePath);
    QVariantList result; QJsonArray accepted; QSet<QString> keep; QSet<QString> articles;
    for (const auto& item : items) {
        const auto row = item.toObject();
        const auto title = row.value(QStringLiteral("title")).toString().trimmed().left(200);
        const auto url = row.value(QStringLiteral("url")).toString();
        const auto art = row.value(QStringLiteral("image")).toString();
        if (title.isEmpty() || !articlePath.match(url).hasMatch() || articles.contains(url)) continue;
        articles.insert(url);
        accepted.append(QJsonObject{{QStringLiteral("title"), title}, {QStringLiteral("url"), url}, {QStringLiteral("image"), art}});
        QString source;
        if (const auto match = imagePath.match(art); match.hasMatch() && cacheReady) {
            const auto filename = match.captured(1) + QStringLiteral(".webp");
            const auto path = cache.filePath(filename);
            keep.insert(filename);
            if (!QImageReader(path).canRead() && online && !(cancel && cancel->load())) {
                const auto bytes = fetch(network, origin.resolved(QUrl(art)), 4 * 1024 * 1024, cancel);
                if (!bytes.isEmpty() && QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() == match.captured(1).toLatin1()) save(path, bytes);
            }
            if (QImageReader(path).canRead()) source = QUrl::fromLocalFile(path).toString();
        }
        result.append(QVariantMap{{QStringLiteral("title"), title}, {QStringLiteral("url"), origin.resolved(QUrl(url)).toString()}, {QStringLiteral("image"), source}});
        if (result.size() == 3) break;
    }
    if (cacheReady && online && !(cancel && cancel->load()) && save(index, QJsonDocument(accepted).toJson(QJsonDocument::Compact))) {
        for (const auto& file : cache.entryList({QStringLiteral("*.webp")}, QDir::Files | QDir::NoSymLinks))
            if (!keep.contains(file) && imagePath.match(QStringLiteral("/news/media/") + file).hasMatch()) QFile::remove(cache.filePath(file));
    }
    return result;
}
}
void ClientController::refreshNews() {
    if (dataRoot_.isEmpty() || newsWatcher_.isRunning()) return;
    newsWatcher_.setFuture(QtConcurrent::run([path = QDir(dataRoot_).filePath(QStringLiteral("LauncherNews")), cancel = lifetime_] { return loadNews(path, cancel); }));
}
