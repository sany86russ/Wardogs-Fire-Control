#include "wardogs/terrain_sync.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
int failures{};
void check(bool valid, const char* message) {
    if (!valid) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid()) return 2;
    const std::filesystem::path base(root.path().toStdWString());
    const auto local = base / L"user";
    // Synthetic 2048-square grid. Code 9 (+2 m) except no-data at (0,0)
    // and the three neighbours beyond Ozeti's last valid vertex (2027,2027).
    const auto data = QByteArray::fromHex(
        "52494646f0000000574542505650384ce30000002fffc7ff010f300911f31f064591a446fe95f2"
        "c40148c89d8ee8ff0454f33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33f"
        "fff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33f"
        "fff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33f"
        "fff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33f"
        "fff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33ffff33f"
        "fff33fffc3630e5f0c1fffef8100");
    const auto digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    int revision = 2, requests = 0, progress = 0;
    bool broken = false, offline = false, corrupt = false;
    const auto catalog = [&] {
        QJsonObject maps;
        for (const auto& map : wardogs::bundled_terrain_catalog()) {
            maps.insert(QString::fromStdString(map.id), QJsonObject{
                {"revision", map.id == "sabatulo" ? revision : 2},
                {"bytes", static_cast<int>(data.size())}, {"sha256", QString::fromLatin1(digest)}});
        }
        return QJsonDocument(QJsonObject{{"schema", 1}, {"maps", maps}}).toJson();
    };
    wardogs::TerrainFetch fetch = [&](const QUrl& url, int limit, const auto& report) {
        check(url.scheme() == "https", "only encrypted requests");
        if (offline) throw std::runtime_error("offline");
        if (url.host() == "raw.githubusercontent.com") return catalog();
        ++requests;
        check(url.host() == "wardogs.zone" && url.path().startsWith("/game/maps/height/") &&
              url.path().endsWith("." + digest.left(8) + ".webp") && limit == data.size(),
              "dataset URL and response length are constrained");
        report(limit / 2);
        report(limit);
        auto payload = data;
        if (corrupt) payload[40] ^= 1;
        return broken ? data.left(100) : payload;
    };
    auto sync = [&] {
        requests = progress = 0;
        return wardogs::synchronize_terrain(base, local, [&](const auto& step) {
            check(step.received >= progress && step.received <= step.total && step.index <= step.count,
                  "progress cannot regress or exceed the total");
            progress = step.received;
        }, {}, fetch);
    };
    auto result = sync();
    check(result.saved == 4 && result.failed.empty() && result.available.installed.size() == 4 &&
          result.online_catalog && requests == 4 && progress == 4 * data.size(), "clean install");
    if (failures) return 1;
    const auto file = wardogs::grid_cache_path(local, "sabatulo");
    wardogs::TerrainPackage grid(file);
    check(grid.height_at({81.6, 81.6}) == 83 && !grid.height_at({0, 163.2}) &&
          !grid.height_at({163.21, 100}), "height units, missing data and coverage");
    wardogs::TerrainPackage ozeti(wardogs::grid_cache_path(local, "ozeti"));
    check(ozeti.height_at({161.56640625, 1.63359375}) == -1035 &&
          ozeti.height_at({161.58, 1.62}) == -1035 &&
          !ozeti.height_at({161.59, 1.62}) && !ozeti.height_at({161.58, 1.61}),
          "Ozeti retains the last valid cell without interpolating the no-data border");
    result = sync();
    check(!requests && !progress && result.available.installed.size() == 4, "no re-download or dialog");
    offline = true;
    result = sync();
    check(!result.online_catalog && !requests && result.available.installed.size() == 4,
          "offline catalog keeps current maps");
    offline = false;
    std::ofstream(file, std::ios::binary | std::ios::app).put('!');
    result = sync();
    check(result.saved == 1 && requests == 1 && result.failed.empty(), "repair only damaged data");
    const auto before = wardogs::sha256_file(file);
    revision = 3;
    broken = true;
    result = sync();
    check(requests == 1 && result.fetch_failures == 1 && result.failed == std::vector<std::string>{"sabatulo"} &&
          before == wardogs::sha256_file(file), "a truncated update cannot replace the last good grid");
    broken = false;
    corrupt = true;
    result = sync();
    check(requests == 1 && result.verification_failures == 1 && before == wardogs::sha256_file(file),
          "a same-length corrupt update cannot replace the last good grid");
    corrupt = false;
    result = sync();
    check(requests == 1 && result.saved == 1 && wardogs::load_terrain_grid(file, false).spec.revision == 3,
          "install one newer revision");
    revision = 2;
    result = sync();
    check(!requests && wardogs::load_terrain_grid(file, false).spec.revision == 3, "no rollback");
    std::stop_source stop;
    result = wardogs::synchronize_terrain(base, base / L"cancel", [&](const auto&) { stop.request_stop(); },
                                          stop.get_token(), fetch);
    check(result.cancelled && !result.saved && !requests &&
          !std::filesystem::exists(base / L"cancel"), "cancel before download");
    bool rejected = false;
    try { (void)wardogs::parse_terrain_catalog(catalog().replace(digest, "../outside")); }
    catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "catalog digest cannot inject a path");
    return failures ? 1 : 0;
}
