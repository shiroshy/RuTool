#pragma once

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QQuickImageProvider>
#include <algorithm>

class LauncherArtwork final : public QQuickImageProvider {
public:
    LauncherArtwork() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString& id, QSize* original, const QSize& requested) override {
        if (id == QStringLiteral("game-icon")) {
            const QImage source(QStringLiteral(":/assets/BlueArchiveIcon.png"));
            if (original) *original = source.size();
            const auto dimensions = requested.isValid() ? requested : QSize{192, 192};
            QImage rounded(dimensions, QImage::Format_ARGB32_Premultiplied);
            rounded.fill(Qt::transparent);
            QPainter painter(&rounded);
            painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
            QPainterPath silhouette;
            const auto corner = dimensions.width() * .19;
            silhouette.addRoundedRect(QRectF(rounded.rect()), corner, corner);
            painter.fillPath(silhouette, Qt::white);
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.drawImage(rounded.rect(), source);
            return rounded;
        }
        if (id != QStringLiteral("logo-light") && id != QStringLiteral("logo-dark")) return {};
        QImage logo(QStringLiteral(":/assets/BlueArchiveLocalization.png"));
        if (original) *original = logo.size();
        if (id == QStringLiteral("logo-dark")) {
            logo = logo.convertToFormat(QImage::Format_ARGB32);
            for (int y = 0; y < logo.height(); ++y) {
                auto* pixels = reinterpret_cast<QRgb*>(logo.scanLine(y));
                for (int x = 0; x < logo.width(); ++x) {
                    const auto pixel = pixels[x];
                    if (qAlpha(pixel) == 0) continue;
                    const auto blue = std::clamp((qBlue(pixel) - qRed(pixel)) / 150.0, 0.0, 1.0);
                    const auto color = [blue](int neutral, int accent) {
                        return qRound(neutral + (accent - neutral) * blue);
                    };
                    pixels[x] = qRgba(color(208, 114), color(222, 191), color(237, 253), qAlpha(pixel));
                }
            }
        }
        return requested.isValid() ? logo.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation) : logo;
    }
};
