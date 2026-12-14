#include "wardogs/terrain_grid.hpp"
#include "terrain_catalog.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <webp/decode.h>

#include <algorithm>
#include <array>
#include <stdexcept>

namespace wardogs {
namespace {

const std::array<TerrainGridSpec, 4> layouts{{
    {"bakurani", "kavkazi", -1008, 178, 0, 0, {}},
    {"ozeti", "europe", -1037, -275, 0, 0, {}},
    {"zestafona", "northamerica", 25, 707, 0, 0, {}},
    {"sabatulo", "russia", 81, 819, 0, 0, {}},
}};

TerrainGridSpec read_spec(const std::string& id, const QJsonObject& value) {
    const auto entry = std::find_if(layouts.begin(), layouts.end(), [&](const auto& layout) {
        return layout.id == id;
    });
    if (entry == layouts.end()) throw std::invalid_argument("Unknown terrain grid");
    auto spec = *entry;
    spec.revision = value.value("revision").toInt();
    spec.bytes = value.value("bytes").toInt();
    spec.sha256 = value.value("sha256").toString().toStdString();
    if (spec.revision < 1 || spec.revision > 1000000000 || spec.bytes < 32 ||
        spec.bytes > maximum_grid_bytes || spec.sha256.size() != 64 ||
        spec.sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
        throw std::invalid_argument("Invalid terrain revision, size or digest");
    return spec;
}

void verify(const TerrainGridSpec& spec, const QByteArray& payload) {
    if (payload.size() != spec.bytes || payload.mid(12, 4) != "VP8L" ||
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex().toStdString() != spec.sha256)
        throw std::invalid_argument("Terrain grid integrity check failed");
    const auto& catalog = bundled_terrain_catalog();
    const auto current = std::find_if(catalog.begin(), catalog.end(),
        [&](const auto& item) { return item.id == spec.id; });
    if (current == catalog.end() || spec.revision < current->revision ||
        (spec.revision == current->revision && spec != *current))
        throw std::invalid_argument("Obsolete or conflicting terrain grid");
}

std::vector<std::uint16_t> decode_grid(const TerrainGridSpec& spec, const QByteArray& payload) {
    const auto* data = reinterpret_cast<const std::uint8_t*>(payload.constData());
    int width{}, height{};
    if (!WebPGetInfo(data, payload.size(), &width, &height) || width != grid_side || height != grid_side)
        throw std::invalid_argument("Invalid terrain grid dimensions");
    constexpr int count = grid_side * grid_side;
    std::vector<std::uint8_t> rgb(count * 3);
    if (!WebPDecodeRGBInto(data, payload.size(), rgb.data(), rgb.size(), width * 3))
        throw std::invalid_argument("Could not decode terrain grid");
    std::vector<std::uint16_t> codes(count);
    int missing = 0;
    for (int i = 0; i < count; ++i) {
        const auto code = static_cast<std::uint16_t>((rgb[3 * i] << 8) | rgb[3 * i + 1]);
        if (rgb[3 * i + 2] || code > 1 + (spec.maximum - spec.minimum) * 4)
            throw std::invalid_argument("Invalid terrain sample");
        if (!code) ++missing;
        codes[i] = code;
    }
    // A small no-data border exists on two grids. It is never sea level.
    if (missing > count / 20) throw std::invalid_argument("Incomplete terrain coverage");
    return codes;
}
}  // namespace

std::vector<TerrainGridSpec> parse_terrain_catalog(const QByteArray& json) {
    const auto root = QJsonDocument::fromJson(json).object();
    const auto maps = root.value("maps").toObject();
    if (root.value("schema").toInt() != 1 || maps.size() != static_cast<int>(layouts.size()))
        throw std::invalid_argument("Unsupported terrain catalog");
    std::vector<TerrainGridSpec> result;
    for (const auto& layout : layouts)
        result.push_back(read_spec(layout.id, maps.value(QString::fromStdString(layout.id)).toObject()));
    return result;
}

const std::vector<TerrainGridSpec>& bundled_terrain_catalog() {
    static const auto catalog = parse_terrain_catalog(terrain_catalog_json);
    return catalog;
}

std::filesystem::path grid_cache_path(const std::filesystem::path& directory, const std::string& id) {
    if (std::none_of(layouts.begin(), layouts.end(), [&](const auto& item) { return item.id == id; }))
        throw std::invalid_argument("Unknown terrain grid");
    return directory / L"auto" / (id + ".wdgrid");
}

TerrainGrid load_terrain_grid(const std::filesystem::path& path, bool decode) {
    require_plain_terrain_path(path);
    QFile file(QString::fromStdWString(path.native()));
    if (!file.open(QIODevice::ReadOnly)) throw std::invalid_argument("Could not open terrain grid");
    const auto metadata = file.readLine(512);
    if (!metadata.endsWith('\n') ||
        file.read(32) != QCryptographicHash::hash(metadata, QCryptographicHash::Sha256))
        throw std::invalid_argument("Damaged terrain grid metadata");
    const auto header = QJsonDocument::fromJson(metadata).object();
    const auto spec = read_spec(header.value("id").toString().toStdString(), header);
    if (path.filename() != spec.id + ".wdgrid" || file.size() - file.pos() != spec.bytes)
        throw std::invalid_argument("Unexpected terrain grid file");
    auto payload = file.read(spec.bytes);
    verify(spec, payload);
    return {spec, decode ? decode_grid(spec, payload) : std::vector<std::uint16_t>{}};
}

void save_terrain_grid(const std::filesystem::path& directory, const TerrainGridSpec& spec,
                       const QByteArray& payload) {
    const auto path = grid_cache_path(directory, spec.id);
    verify(spec, payload);
    decode_grid(spec, payload);
    require_plain_terrain_path(path);
    std::filesystem::create_directories(path.parent_path());
    require_plain_terrain_path(path);
    // Keep metadata and samples in a single transaction, including during updates.
    auto header = QJsonDocument(QJsonObject{
        {"id", QString::fromStdString(spec.id)}, {"sha256", QString::fromStdString(spec.sha256)},
        {"revision", spec.revision}, {"bytes", spec.bytes}}).toJson(QJsonDocument::Compact) + '\n';
    header.append(QCryptographicHash::hash(header, QCryptographicHash::Sha256));
    QSaveFile file(QString::fromStdWString(path.native()));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(header) != header.size() ||
        file.write(payload) != payload.size() || !file.commit())
        throw std::runtime_error("Could not save terrain grid");
}

}  // namespace wardogs
