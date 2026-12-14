#pragma once

#include "wardogs/terrain_grid.hpp"
#include "wardogs/terrain_package.hpp"
#include <QUrl>

#include <functional>
#include <stop_token>

namespace wardogs {

struct TerrainProgress {
    std::string id;
    int index{};
    int count{};
    int received{};
    int total{};
    bool checking{};
};

struct TerrainSyncResult {
    TerrainDiscovery available;
    std::vector<std::string> failed;
    int saved{};
    int fetch_failures{};
    int verification_failures{};
    int storage_failures{};
    bool cancelled{};
    bool online_catalog{};
};

using TerrainProgressHandler = std::function<void(const TerrainProgress&)>;
using TerrainFetch = std::function<QByteArray(const QUrl&, int, const std::function<void(int)>&)>;

// Run on a worker. Tests can substitute an in-memory source, without network.
TerrainSyncResult synchronize_terrain(const std::filesystem::path& application,
                                     const std::filesystem::path& directory,
                                     const TerrainProgressHandler& progress,
                                     std::stop_token stop = {}, TerrainFetch fetch = {});

}  // namespace wardogs
