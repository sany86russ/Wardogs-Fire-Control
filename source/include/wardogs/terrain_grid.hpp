#pragma once

#include <QByteArray>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace wardogs {

// The source host, dimensions and vertical encoding are fixed by the reader.
// Remote metadata may only advance the revision, length and digest.
struct TerrainGridSpec {
    std::string id;
    std::string slug;
    int minimum{};
    int maximum{};
    int revision{};
    int bytes{};
    std::string sha256;
    bool operator==(const TerrainGridSpec&) const = default;
};

struct TerrainGrid {
    TerrainGridSpec spec;
    std::vector<std::uint16_t> codes;
};

inline constexpr int grid_side = 2048;
inline constexpr int maximum_grid_bytes = 4 * 1024 * 1024;

const std::vector<TerrainGridSpec>& bundled_terrain_catalog();
std::vector<TerrainGridSpec> parse_terrain_catalog(const QByteArray& json);
std::filesystem::path grid_cache_path(const std::filesystem::path& directory, const std::string& id);
TerrainGrid load_terrain_grid(const std::filesystem::path& path, bool decode);
void save_terrain_grid(const std::filesystem::path& directory, const TerrainGridSpec& spec,
                       const QByteArray& payload);
void require_plain_terrain_path(const std::filesystem::path& path);

}  // namespace wardogs
