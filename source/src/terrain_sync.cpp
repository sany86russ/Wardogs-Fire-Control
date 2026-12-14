#include "wardogs/terrain_sync.hpp"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace wardogs {
namespace {

const QUrl catalog_url(QStringLiteral(
    "https://raw.githubusercontent.com/sany86russ/Wardogs-Fire-Control/main/source/terrain-catalog.json"));

QUrl grid_url(const TerrainGridSpec& grid) {
    return QUrl(QStringLiteral("https://wardogs.zone/game/maps/height/%1.%2.webp")
        .arg(QString::fromStdString(grid.slug), QString::fromStdString(grid.sha256.substr(0, 8))));
}

QByteArray download(QNetworkAccessManager& network, const QUrl& url, int limit,
                    const std::function<void(int)>& report, std::stop_token stop) {
    if (stop.stop_requested()) return {};
    QNetworkRequest request(url);
    request.setRawHeader("Accept-Encoding", "identity");
    request.setRawHeader("User-Agent", "WardogsFireControl/terrain (+https://github.com/sany86russ/Wardogs-Fire-Control)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    const bool catalog = url == catalog_url;
    request.setTransferTimeout(catalog ? 4500 : 12000);
    std::unique_ptr<QNetworkReply> reply(network.get(request));
    reply->setReadBufferSize(64 * 1024);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, reply.get(), &QNetworkReply::abort);
    timeout.start(catalog ? 6000 : 45000);
    std::stop_callback cancel(stop, [&] {
        QMetaObject::invokeMethod(reply.get(), &QNetworkReply::abort, Qt::QueuedConnection);
    });
    QByteArray bytes;
    bool overflow = false;
    auto read = [&] {
        if (reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() > limit ||
            reply->bytesAvailable() > limit - bytes.size()) {
            overflow = true;
            reply->abort();
            return;
        }
        bytes.append(reply->readAll());
        if (report) report(static_cast<int>(bytes.size()));
    };
    QObject::connect(reply.get(), &QNetworkReply::readyRead, &loop, read);
    QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished()) loop.exec();
    if (reply->error() != QNetworkReply::NoError ||
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
        throw std::runtime_error("Terrain source unavailable");
    if (reply->bytesAvailable()) read();
    if (overflow || bytes.isEmpty() || bytes.size() > limit)
        throw std::runtime_error("Invalid response size");
    return bytes;
}

}  // namespace

TerrainSyncResult synchronize_terrain(const std::filesystem::path& application,
                                     const std::filesystem::path& directory,
                                     const TerrainProgressHandler& progress,
                                     std::stop_token stop, TerrainFetch fetch) {
    TerrainSyncResult result;
    result.available = discover_available_terrain_maps(application, directory);
    std::unique_ptr<QNetworkAccessManager> network;
    if (!fetch) {
        network = std::make_unique<QNetworkAccessManager>();
        fetch = [&](const QUrl& url, int limit, const std::function<void(int)>& report) {
            return download(*network, url, limit, report, stop);
        };
    }

    auto catalog = bundled_terrain_catalog();
    if (!stop.stop_requested()) {
        try {
            const auto remote = parse_terrain_catalog(fetch(catalog_url, 16384, {}));
            for (std::size_t i = 0; i < catalog.size(); ++i) {
                if (remote[i].revision == catalog[i].revision && remote[i] != catalog[i])
                    throw std::invalid_argument("Conflicting terrain catalog");
            }
            for (std::size_t i = 0; i < catalog.size(); ++i)
                if (remote[i].revision > catalog[i].revision) catalog[i] = remote[i];
            result.online_catalog = true;
        } catch (const std::exception&) {
            // A missing/offline release catalog must never discard known pins.
            result.online_catalog = false;
        }
    }

    std::vector<TerrainGridSpec> pending;
    int total = 0;
    for (const auto& entry : catalog) {
        auto existing = std::find_if(result.available.installed.begin(), result.available.installed.end(),
            [&](const auto& map) { return map.spec.map_id == entry.id; });
        if (existing != result.available.installed.end() && existing->spec.revision >= entry.revision)
            continue;
        pending.push_back(entry);
        total += entry.bytes;
    }
    int completed = 0;
    int index = 0;
    for (const auto& entry : pending) {
        if (stop.stop_requested()) break;
        ++index;
        int transferred = 0;
        auto notify = [&](int received, bool checking = false) {
            transferred = received;
            if (progress) progress({entry.id, index, static_cast<int>(pending.size()),
                                   completed + received, total, checking});
        };
        notify(0);
        if (stop.stop_requested()) break;
        bool fetched = false;
        try {
            const auto bytes = fetch(grid_url(entry), entry.bytes, [&](int size) { notify(size); });
            if (stop.stop_requested()) break;
            if (bytes.size() != entry.bytes) throw std::runtime_error("Incomplete grid download");
            fetched = true;
            notify(entry.bytes, true);
            if (stop.stop_requested()) break;
            save_terrain_grid(directory, entry, bytes);
            ++result.saved;
        } catch (const std::invalid_argument&) {
            ++result.verification_failures;
            result.failed.push_back(entry.id);
        } catch (const std::exception&) {
            if (stop.stop_requested()) break;
            if (fetched) ++result.storage_failures;
            else ++result.fetch_failures;
            result.failed.push_back(entry.id);
        }
        completed += transferred;
    }
    result.cancelled = stop.stop_requested();
    if (result.saved) result.available = discover_available_terrain_maps(application, directory);
    return result;
}

}  // namespace wardogs
