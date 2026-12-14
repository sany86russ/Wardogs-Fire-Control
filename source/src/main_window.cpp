#include "main_window.hpp"
#include "localization.hpp"
#include "direction_plot.hpp"
#include "wardogs/mouse_trigger.hpp"
#include "app_icon.hpp"
#include "selection_overlay.hpp"
#include "settings_dialog.hpp"
#include "game_helpers_dialog.hpp"
#include "reload_diagnostics.hpp"
#include "reload_tracking.hpp"
#include "wardogs/game_helpers.hpp"
#include "wardogs/reload_helper.hpp"
#include "wardogs/reload_region.hpp"
#include "wardogs/reload_trigger.hpp"
#include "planning_dialog.hpp"
#include "update_ui.hpp"
#include "ghost_reticle_window.hpp"
#include "window_title_bar.hpp"
#include "windows_taskbar.hpp"

#include "wardogs/capture.hpp"
#include "wardogs/continuous_calibration.hpp"
#include "wardogs/impact_feedback.hpp"
#include "wardogs/presentation.hpp"
#include "wardogs/core.hpp"
#include "wardogs/hotkeys.hpp"
#include "wardogs/logger.hpp"
#include "wardogs/map_capture_consensus.hpp"
#include "wardogs/ocr.hpp"
#include "wardogs/settings.hpp"
#include "wardogs/terrain_package.hpp"
#include "wardogs/terrain_tasks.hpp"
#include "terrain_sync_ui.hpp"
#include "wardogs/vehicle_ballistics.hpp"
#include "wardogs/windows_ocr.hpp"
#include "wardogs/shot_observation.hpp"
#include "wardogs/aim_alignment.hpp"
#include "wardogs/accuracy_observations.hpp"
#include "wardogs/sph_hud.hpp"

#include "pinned_result_window.hpp"
#include "vehicle_solution_widget.hpp"

#include <Windows.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <winrt/base.h>

#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QChar>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QUrl>
#include <QUuid>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QResizeEvent>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolButton>
#include <QWinEventNotifier>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGroupBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMetaObject>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringList>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleOptionFrame>
#include <QTimer>
#include <mutex>
#include <QTemporaryDir>
#include <QListWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <chrono>
#include <deque>
#include <cstdint>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <locale>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>

namespace {

QString qtext(const std::wstring& value) { return QString::fromStdWString(value); }

wardogs::Hotkey available_pause_hotkey(std::span<const wardogs::Hotkey> actions,
                                      const wardogs::Hotkey& preferred) {
    constexpr UINT mask = MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN;
    const auto unused = [&](const wardogs::Hotkey& candidate) {
        return std::none_of(actions.begin(), actions.end(), [&](const auto& action) {
            return action.virtual_key == candidate.virtual_key &&
                (action.modifiers & mask) == (candidate.modifiers & mask);
        });
    };
    if (unused(preferred)) return preferred;
    for (const auto* chord : {L"Ctrl+Alt+P", L"Ctrl+Alt+Shift+P", L"Ctrl+Alt+F9", L"Ctrl+Alt+Shift+F9"}) {
        auto candidate = wardogs::parse_hotkey(chord);
        if (unused(candidate)) return candidate;
    }
    throw std::invalid_argument("Нет свободного сочетания для паузы захвата");
}

QString apply_registered_hotkeys(wardogs::AppSettings& settings,
                                 std::span<const wardogs::Hotkey> actual) {
    if (actual.size() != 8)
        throw std::invalid_argument("Windows вернула неполный набор горячих клавиш");
    wardogs::validate_global_hotkeys(actual);
    auto updated = settings;
    const std::array fields{&updated.region_hotkey, &updated.base_hotkey,
        &updated.target_hotkey, &updated.quick_target_hotkey,
        &updated.impact_hotkey, &updated.ghost_arc_hotkey,
        &updated.pinned_card.unlock_hotkey, &updated.exit_game_mode_hotkey};
    const std::array labels{wardogs::i18n::text(QStringLiteral("область")), wardogs::i18n::text(QStringLiteral("орудие")),
        wardogs::i18n::text(QStringLiteral("цель")), wardogs::i18n::text(QStringLiteral("разовая область")),
        wardogs::i18n::text(QStringLiteral("попадание")), wardogs::i18n::text(QStringLiteral("траектория")),
        wardogs::i18n::text(QStringLiteral("разблокировка карточки")), wardogs::i18n::text(QStringLiteral("выход из игры"))};
    QStringList changes;
    for (std::size_t index = 0; index < fields.size(); ++index) {
        const auto requested = wardogs::parse_hotkey(*fields[index]);
        if (requested.modifiers == actual[index].modifiers &&
            requested.virtual_key == actual[index].virtual_key) continue;
        changes.append(labels[index] + QStringLiteral(": ") + qtext(*fields[index]) +
                       QStringLiteral(" → ") + qtext(actual[index].display));
        *fields[index] = actual[index].display;
    }
    settings = std::move(updated);
    return changes.join(QStringLiteral("; "));
}
QString error_text(const std::exception& error) { return wardogs::i18n::text(QString::fromUtf8(error.what())); }
std::string utf8(const QString& value) { return value.toUtf8().toStdString(); }
std::string one_line_utf8(QString value) {
    value.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    value.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    return utf8(value);
}

std::filesystem::path executable_directory() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                            static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return std::filesystem::path{buffer}.parent_path();
}

QWidget* result_card(const QString& caption, const QString& color, QLabel*& value,
                     QLabel** secondary = nullptr) {
    auto* card = new QFrame;
    card->setObjectName(QStringLiteral("resultCard"));
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(10, 9, 10, 11);
    layout->setSpacing(3);
    auto* label = new QLabel(caption);
    label->setObjectName(QStringLiteral("resultCaption"));
    label->setAlignment(Qt::AlignCenter);
    value = new QLabel(QStringLiteral("—"));
    value->setAlignment(Qt::AlignCenter);
    value->setMinimumHeight(secondary ? 42 : 58);
    value->setMinimumWidth(0);
    value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    value->setProperty("metric", true);
    value->setStyleSheet(QStringLiteral("color:%1;").arg(color));
    layout->addWidget(label);
    layout->addWidget(value);
    if (secondary) {
        *secondary = new QLabel(QStringLiteral("—"));
        (*secondary)->setObjectName(QStringLiteral("mortarMil"));
        (*secondary)->setAlignment(Qt::AlignCenter);
        (*secondary)->setStyleSheet(QStringLiteral(
            "color:#c4b5fd;font-family:'Bahnschrift';font-size:21px;"
            "font-weight:700;"));
        layout->addWidget(*secondary);
    }
    return card;
}

QIcon pin_icon() {
    QPixmap image(24, 24);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color(QStringLiteral("#e2e8f0"));
    painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(color);
    const QPolygonF body{{8.0, 3.0}, {16.0, 3.0}, {14.3, 6.0},
                         {14.3, 11.0}, {17.5, 14.0}, {6.5, 14.0},
                         {9.7, 11.0}, {9.7, 6.0}};
    painter.drawPolygon(body);
    painter.drawLine(QPointF(12.0, 14.0), QPointF(12.0, 21.0));
    return QIcon(image);
}

QIcon weapon_mode_icon(bool vehicle_mode) {
    QPixmap image(24, 24);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color(QStringLiteral("#e2e8f0"));
    painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    if (vehicle_mode) {
        painter.drawRoundedRect(QRectF(3, 14, 18, 6), 2, 2);
        painter.drawRoundedRect(QRectF(7, 10, 8, 5), 1, 1);
        painter.drawLine(QPointF(12, 10), QPointF(20.5, 4));
        painter.drawEllipse(QPointF(7, 20), 1.5, 1.5);
        painter.drawEllipse(QPointF(17, 20), 1.5, 1.5);
    } else {
        painter.drawLine(QPointF(7, 18), QPointF(15.5, 5));
        painter.drawLine(QPointF(9, 19), QPointF(17.5, 6));
        painter.drawLine(QPointF(5, 20), QPointF(15, 20));
        painter.drawLine(QPointF(10, 19.5), QPointF(14.5, 14));
    }
    return QIcon(image);
}

enum class UiGlyph { location, target, scan, refresh, clear, settings, reticle };

QIcon ui_icon(UiGlyph glyph) {
    QPixmap image(22, 22);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color(QStringLiteral("#d7e1ee"));
    painter.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    switch (glyph) {
    case UiGlyph::location:
        painter.drawEllipse(QRectF(6.0, 3.0, 10.0, 10.0));
        painter.drawEllipse(QPointF(11.0, 8.0), 1.7, 1.7);
        painter.drawLine(QPointF(7.4, 11.5), QPointF(11.0, 19.0));
        painter.drawLine(QPointF(14.6, 11.5), QPointF(11.0, 19.0));
        break;
    case UiGlyph::target:
        painter.drawEllipse(QPointF(11.0, 11.0), 6.0, 6.0);
        painter.drawEllipse(QPointF(11.0, 11.0), 2.2, 2.2);
        painter.drawLine(QPointF(11.0, 2.0), QPointF(11.0, 6.0));
        painter.drawLine(QPointF(11.0, 16.0), QPointF(11.0, 20.0));
        painter.drawLine(QPointF(2.0, 11.0), QPointF(6.0, 11.0));
        painter.drawLine(QPointF(16.0, 11.0), QPointF(20.0, 11.0));
        break;
    case UiGlyph::scan:
        painter.drawLine(QPointF(4.0, 8.0), QPointF(4.0, 4.0));
        painter.drawLine(QPointF(4.0, 4.0), QPointF(8.0, 4.0));
        painter.drawLine(QPointF(14.0, 4.0), QPointF(18.0, 4.0));
        painter.drawLine(QPointF(18.0, 4.0), QPointF(18.0, 8.0));
        painter.drawLine(QPointF(4.0, 14.0), QPointF(4.0, 18.0));
        painter.drawLine(QPointF(4.0, 18.0), QPointF(8.0, 18.0));
        painter.drawLine(QPointF(14.0, 18.0), QPointF(18.0, 18.0));
        painter.drawLine(QPointF(18.0, 18.0), QPointF(18.0, 14.0));
        painter.drawLine(QPointF(6.0, 11.0), QPointF(16.0, 11.0));
        break;
    case UiGlyph::refresh:
        painter.drawArc(QRectF(4.0, 4.0, 14.0, 14.0), 35 * 16, 270 * 16);
        painter.drawLine(QPointF(16.8, 4.8), QPointF(17.9, 9.1));
        painter.drawLine(QPointF(16.8, 4.8), QPointF(12.6, 5.8));
        break;
    case UiGlyph::clear:
        painter.drawRoundedRect(QRectF(6.0, 7.0, 10.0, 11.0), 1.5, 1.5);
        painter.drawLine(QPointF(5.0, 6.0), QPointF(17.0, 6.0));
        painter.drawLine(QPointF(8.5, 3.8), QPointF(13.5, 3.8));
        painter.drawLine(QPointF(9.0, 10.0), QPointF(9.0, 15.0));
        painter.drawLine(QPointF(13.0, 10.0), QPointF(13.0, 15.0));
        break;
    case UiGlyph::settings:
        painter.drawEllipse(QPointF(11.0, 11.0), 3.0, 3.0);
        painter.drawEllipse(QPointF(11.0, 11.0), 7.0, 7.0);
        for (int index = 0; index < 8; ++index) {
            constexpr double pi = 3.14159265358979323846;
            const double angle = index * pi / 4.0;
            painter.drawLine(QPointF(11.0 + std::cos(angle) * 7.0,
                                     11.0 + std::sin(angle) * 7.0),
                             QPointF(11.0 + std::cos(angle) * 9.0,
                                     11.0 + std::sin(angle) * 9.0));
        }
        break;
    case UiGlyph::reticle:
        painter.drawEllipse(QPointF(11.0, 11.0), 5.5, 5.5);
        painter.drawEllipse(QPointF(11.0, 11.0), 1.4, 1.4);
        painter.drawLine(QPointF(11.0, 2.0), QPointF(11.0, 6.0));
        painter.drawLine(QPointF(11.0, 16.0), QPointF(11.0, 20.0));
        painter.drawLine(QPointF(2.0, 11.0), QPointF(6.0, 11.0));
        painter.drawLine(QPointF(16.0, 11.0), QPointF(20.0, 11.0));
        break;
    }
    return QIcon(image);
}

enum class OcrAction { base, target, calibration_impact };

const char* action_name(OcrAction action) {
    switch (action) {
    case OcrAction::base: return "base";
    case OcrAction::target: return "target";
    case OcrAction::calibration_impact: return "calibration_impact";
    }
    return "unknown";
}

std::string foreground_summary() {
    const HWND foreground = GetForegroundWindow();
    DWORD process_id = 0;
    if (foreground) GetWindowThreadProcessId(foreground, &process_id);
    // Never open another process or retain other applications' captions/paths.
    return std::string("foreground=") + (!foreground ? "none" :
        process_id == GetCurrentProcessId() ? "own" : "external");
}

bool process_is_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool elevated = GetTokenInformation(token, TokenElevation, &elevation,
                                               sizeof(elevation), &size) &&
                          elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
}

bool is_wardogs_window_title(std::wstring name) {
    // The real game caption can be padded (observed: "Wardogs  ").
    // Use Unicode whitespace rules without depending on the process locale.
    const auto not_space = [](wchar_t ch) { return !QChar::isSpace(static_cast<char32_t>(ch)); };
    name.erase(std::find_if(name.rbegin(), name.rend(), not_space).base(), name.end());
    name.erase(name.begin(), std::find_if(name.begin(), name.end(), not_space));
    std::transform(name.begin(), name.end(), name.begin(), [](wchar_t ch) { return std::towlower(ch); });
    // Window metadata is only a conservative convenience gate, never a
    // trustworthy process identity or anti-cheat compatibility certificate.
    return name == L"wardogs" || name == L"wardogsclient" ||
           name == L"wardogsclient-win64-shipping" ||
           name.starts_with(L"wardogs (64-bit, pc") ||
           name.starts_with(L"wardogsclient (64-bit, pc");
}

bool is_wardogs_window(HWND window) {
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) || pid == GetCurrentProcessId()) return false;
    std::array<wchar_t, 512> title{};
    if (GetWindowTextW(window, title.data(), static_cast<int>(title.size())) <= 0) return false;
    std::array<wchar_t, 128> window_class{};
    if (GetClassNameW(window, window_class.data(), static_cast<int>(window_class.size())) <= 0) return false;
    return std::wstring_view(window_class.data()) == L"UnrealWindow" &&
           is_wardogs_window_title(title.data());
}

bool wardogs_is_foreground() { return is_wardogs_window(GetForegroundWindow()); }

RECT reload_client_bounds(HWND window) {
    RECT client{};
    POINT origin{};
    if (!window || !IsWindowVisible(window) || IsIconic(window) ||
        !GetClientRect(window, &client) || !ClientToScreen(window, &origin) ||
        client.right <= 0 || client.bottom <= 0)
        throw std::runtime_error("Не удалось определить размер окна WARDOGS.");
    return {origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
}

struct ReloadCaptureContext {
    HWND window{};
    RECT client{};
    wardogs::ImageRect search{};
    std::optional<wardogs::ImageRect> tracked;
    unsigned observed_frames{};
    bool recognition_failed{};
    std::shared_ptr<wardogs_ui::ReloadDiagnosticSession> recorder;
    bool recording_failed{};
    const std::chrono::steady_clock::time_point started{std::chrono::steady_clock::now()};

    wardogs_ui::ReloadRegionKey region_key() const noexcept {
        return {reinterpret_cast<std::uintptr_t>(window), client.right - client.left,
            client.bottom - client.top, search};
    }

    bool unchanged() const {
        if (!wardogs::helper_window_allows_input(reinterpret_cast<std::uintptr_t>(window)) ||
            !is_wardogs_window(window)) return false;
        try { const auto current = reload_client_bounds(window); return EqualRect(&client, &current); }
        catch (const std::exception&) { return false; }
    }

    std::optional<wardogs::ReloadObservation> observe() {
        if (!unchanged()) throw std::runtime_error("Окно игры изменилось. Запустите помощник заново.");
        const auto area = tracked.value_or(search);
        const RECT physical{client.left + area.left, client.top + area.top,
                            client.left + area.right, client.top + area.bottom};
        const auto monitor = MonitorFromPoint({physical.left, physical.top}, MONITOR_DEFAULTTONULL);
        MONITORINFO info{sizeof(info)};
        if (!monitor || !GetMonitorInfoW(monitor, &info) ||
            physical.left < info.rcMonitor.left || physical.top < info.rcMonitor.top ||
            physical.right > info.rcMonitor.right || physical.bottom > info.rcMonitor.bottom)
            throw std::runtime_error("Область стрелок должна находиться внутри одного монитора");
        const auto capture_started = std::chrono::steady_clock::now();
        auto frame = wardogs::capture_reload_screen(wardogs::make_capture_region(monitor, physical));
        const auto captured = std::chrono::steady_clock::now();
        if (!unchanged()) throw std::runtime_error("Окно игры изменилось. Запустите помощник заново.");
        wardogs::ReloadVisionDiagnostics vision;
        const auto recognition_started = std::chrono::steady_clock::now();
        auto observation = wardogs::detect_reload_sequence(frame, &vision);
        if (!observation) recognition_failed = true;
        const auto recognized = std::chrono::steady_clock::now();
        const auto milliseconds = [](auto duration) {
            return std::chrono::duration<double, std::milli>(duration).count();
        };
        std::ostringstream diagnostic;
        diagnostic.imbue(std::locale::classic());
        diagnostic << "reload.capture frame=" << ++observed_frames
            << " size=" << frame.width << 'x' << frame.height
            << " tracked=" << (tracked ? 1 : 0) << " arrows=" << (observation ? 1 : 0)
            << " reason=" << wardogs::reload_detection_failure_name(vision.failure)
            << " components=" << vision.components << " glyphs=" << vision.glyphs
            << " rows=" << vision.rows << " recovery_rois=" << vision.joined_recovery_rois
            << " contour_glyphs=" << vision.contour_glyphs << " contour_passes=" << vision.contour_passes
            << " recovery_limited=" << vision.recovery_budget_exhausted
            << " capture_ms=" << milliseconds(captured - capture_started)
            << " recognition_ms=" << milliseconds(recognized - recognition_started)
            << " algorithm=" << wardogs::reload_vision_revision;
        // Retain the exact frame we just read. PNG encoding and disk writes
        // happen only after the input worker finishes; no extra captures.
        if (recorder && !recording_failed) {
            try {
                const bool stored = recorder->add_frame(std::move(frame), area, vision, observation,
                    milliseconds(captured - capture_started), milliseconds(recognized - recognition_started),
                    milliseconds(recognized - started));
                diagnostic << " diagnostic_image=" << (stored ? "stored" : "omitted");
            } catch (const std::exception& error) {
                recording_failed = true;
                wardogs::log_error(std::string("reload.diagnostics_capture_failed ") + error.what());
            }
        }
        if (observation) {
            auto& bounds = observation->bounds;
            bounds.left += area.left; bounds.right += area.left;
            bounds.top += area.top; bounds.bottom += area.top;
            diagnostic << " confidence=" << observation->confidence << " steps=";
            for (const auto& arrow : observation->arrows)
                diagnostic << "URDL"[static_cast<int>(arrow.direction)] << (arrow.accepted ? '+' : '-');
            // Acquire once, then use this same padded strip for the next
            // three snapshots. Arrow animation never moves the capture area.
            if (!tracked) {
                const int padding = std::max(16, bounds.bottom - bounds.top);
                tracked = wardogs::ImageRect{
                    std::max(search.left, bounds.left - padding),
                    std::max(search.top, bounds.top - padding),
                    std::min(search.right, bounds.right + padding),
                    std::min(search.bottom, bounds.bottom + padding)};
            }
        }
        wardogs::log_info(diagnostic.str());
        return observation;
    }
};

struct AutomaticChatCapture { wardogs::CaptureRegion region; HWND window{}; };

AutomaticChatCapture automatic_chat_capture_region() {
    HWND window = GetForegroundWindow();
    // Only visible game windows are eligible. Never activate or open a process.
    if (!is_wardogs_window(window)) {
        struct Search { HWND match{}; unsigned count{}; bool failed{}; } search;
        EnumWindows([](HWND candidate, LPARAM data) noexcept -> BOOL {
            auto& found = *reinterpret_cast<Search*>(data);
            try {
                if (IsWindowVisible(candidate) && !IsIconic(candidate) && is_wardogs_window(candidate)) {
                    found.match = candidate;
                    ++found.count;
                }
            } catch (...) { found.failed = true; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        if (search.failed) throw std::runtime_error("Не удалось проверить окно игры.");
        if (search.count != 1)
            throw std::runtime_error("Откройте одно окно WARDOGS и используйте клавишу захвата. Или выберите область вручную.");
        window = search.match;
    }
    if (!IsWindowVisible(window) || IsIconic(window))
        throw std::runtime_error("Окно WARDOGS свёрнуто. Откройте игру перед захватом.");
    RECT client{};
    if (!GetClientRect(window, &client)) throw std::runtime_error("Не удалось определить размер окна WARDOGS.");
    POINT origin{client.left, client.top};
    if (!ClientToScreen(window, &origin)) throw std::runtime_error("Не удалось определить положение окна WARDOGS.");
    const RECT physical{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    const auto area = wardogs::make_chat_search_rect(physical);
    const HMONITOR monitor = MonitorFromPoint({area.left, area.top}, MONITOR_DEFAULTTONULL);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info) || area.left < info.rcMonitor.left ||
        area.top < info.rcMonitor.top || area.right > info.rcMonitor.right || area.bottom > info.rcMonitor.bottom)
        throw std::runtime_error("Чат выходит за границы одного монитора. Переместите окно игры или выберите одну строку вручную.");
    return {wardogs::make_capture_region(monitor, area), window};
}

struct OcrMessage {
    bool success{};
    OcrAction action{OcrAction::target};
    wardogs::Point point{};
    std::wstring text;
    float confidence{};
    wardogs::OcrCoordinateAssessment assessment;
    bool confirmed{};
    bool automatic_chat{};
    bool force_review{};
    QString evidence_review_reason;
    bool map_coordinates{};
    std::optional<wardogs::MiddleMouseEvent> map_event;
    bool map_snapshot_verified{};
    double map_snapshot_scale{};
    std::optional<wardogs::MapCaptureAnchor> map_anchor;

    [[nodiscard]] bool requires_review() const noexcept {
        return force_review || assessment.requires_confirmation();
    }
    QString error;
    std::optional<wardogs::Point> impact_target;
    std::optional<wardogs::FiringSnapshot> impact_firing;
    std::optional<wardogs::CorrectedSolution> impact_computed;
    std::string impact_observation_id;
    std::string impact_command_id;
    std::optional<wardogs::ShotImpactReservation> impact_hud_reservation;
    std::uint64_t calibration_epoch{};
    std::uint64_t input_epoch{};
    double elapsed_ms{};
};

struct CapturedOcrJob {
    wardogs::Image image;
    std::optional<wardogs::MapOcrSearchLayout> map_layout;
    OcrMessage context;
};

struct MapCapture {
    wardogs::CaptureRegion search;
    wardogs::MapOcrSearchLayout layout;
    HWND window{};
    RECT client{};
};

MapCapture map_capture_regions(wardogs::MiddleMouseEvent event, double scale = 1.0) {
    const auto window = reinterpret_cast<HWND>(event.foreground_window);
    if (!window || GetForegroundWindow() != window || !is_wardogs_window(window))
        throw std::runtime_error("Средняя кнопка считывает карту только в активном окне WARDOGS.");
    RECT client{};
    POINT origin{};
    if (!GetClientRect(window, &client) || !ClientToScreen(window, &origin))
        throw std::runtime_error("Не удалось определить границы карты WARDOGS.");
    const RECT physical{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    const POINT cursor{event.x, event.y};
    const auto fields = wardogs::make_map_coordinate_search_rects(physical, cursor, scale);
    const HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL);
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        throw std::runtime_error("Монитор карты недоступен.");
    for (const auto& field : {fields.search})
        if (field.left < info.rcMonitor.left || field.top < info.rcMonitor.top ||
            field.right > info.rcMonitor.right || field.bottom > info.rcMonitor.bottom)
            throw std::runtime_error("Подпись карты выходит за границы одного монитора.");
    const auto local = [&](RECT field) -> wardogs::ImageRect {
        return {field.left - fields.search.left, field.top - fields.search.top,
                field.right - fields.search.left, field.bottom - fields.search.top};
    };
    wardogs::MapOcrSearchLayout layout{local(fields.preferred.x_field), local(fields.preferred.y_field),
        cursor.x - fields.search.left, cursor.y - fields.search.top, scale};
    return {wardogs::make_capture_region(monitor, fields.search), layout, window, physical};
}

enum class MapSourceChange { none, cursor, window, client };

const char* map_source_change_name(MapSourceChange change) {
    switch (change) {
    case MapSourceChange::cursor: return "cursor";
    case MapSourceChange::window: return "window";
    case MapSourceChange::client: return "client";
    default: return "none";
    }
}

MapSourceChange map_source_change(wardogs::MiddleMouseEvent event,
                                 const std::optional<RECT>& expected_client,
                                 bool check_cursor = true) {
    const auto window = reinterpret_cast<HWND>(event.foreground_window);
    if (!window || GetForegroundWindow() != window || !is_wardogs_window(window))
        return MapSourceChange::window;
    if (expected_client) {
        RECT client{};
        POINT origin{};
        if (!GetClientRect(window, &client) || !ClientToScreen(window, &origin)) return MapSourceChange::client;
        const RECT physical{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
        if (!EqualRect(&physical, &*expected_client)) return MapSourceChange::client;
    }
    POINT cursor{};
    if (check_cursor && (!GetCursorPos(&cursor) || cursor.x != event.x || cursor.y != event.y))
        return MapSourceChange::cursor;
    return MapSourceChange::none;
}

void log_map_source_change(const char* stage, MapSourceChange change, std::uint64_t epoch) {
    if (change != MapSourceChange::none)
        wardogs::log_info(std::string("capture.map_guard stage=") + stage +
            " reason=" + map_source_change_name(change) + " epoch=" + std::to_string(epoch));
}

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(bool diagnostic = false) : diagnostic_(diagnostic) {
        try {
            settings_ = diagnostic_ ? wardogs::AppSettings{} : wardogs::load_settings();
            wardogs::log_info("settings.loaded");
        } catch (const std::exception& error) {
            settings_ = {};
            startup_error_ = error_text(error);
            wardogs::log_warning("settings.load_failed error=" +
                                 std::string(error.what()));
        }
        if (diagnostic_) settings_.language = wardogs::i18n::language();
        else wardogs::i18n::set_language(settings_.language);
        configure_frameless_window(this);
        bool saved_region_invalid = false;
        if (settings_.capture_region) {
            region_ = settings_.capture_region;
            try {
                (void)wardogs::resolve_capture_region(*settings_.capture_region);
            } catch (...) {
                // A disconnected or resized display does not delete the
                // user's selection. Capture validates it again before OCR.
                saved_region_invalid = true;
            }
        }
        setWindowTitle(QStringLiteral("WARDOGS Fire Control"));
        resize(880, 720);
        setMinimumSize(580, 320);
        build_ui();
        ghost_window_ = std::make_unique<GhostReticleWindow>(
            settings_.ghost_reticle, [this](int width) {
                settings_.ghost_reticle.width = width;
                try { if (!diagnostic_) wardogs::save_settings(settings_); }
                catch (const std::exception& e) { wardogs::log_warning("settings.save_failed error=" + std::string(e.what())); }
                set_status(wardogs::i18n::text(QStringLiteral("Размер прицела сохранён")));
            });
        sync_ghost_monitor();
        update_continuous_controls();
        update_coordinates();
        update_engine_summary();
        update_action_labels();
        update_region_summary();
        fit_window_to_content();
        QTimer::singleShot(0, this, [this] { fit_window_to_content(); });
        if (saved_region_invalid && !settings_.automatic_chat_region)
            set_status(wardogs::i18n::text(QStringLiteral("Дополнительная область недоступна. %1 продолжает находить орудие автоматически."))
                .arg(qtext(settings_.base_hotkey)));
        else if (region_)
            set_status(wardogs::i18n::text(QStringLiteral("Дополнительная область восстановлена. Орудие: M → ПКМ → Отметить координаты → ")) + qtext(settings_.base_hotkey));
        enable_rounded_window_corners(this);
        setup_tray();
        if (!diagnostic_) unlock_event_ = wardogs_ui::create_pinned_unlock_event();
        if (unlock_event_) {
            unlock_notifier_ = new QWinEventNotifier(unlock_event_, this);
            connect(unlock_notifier_, &QWinEventNotifier::activated, this,
                    [this](HANDLE) { unlock_pinned_window("taskbar"); });
        } else if (!diagnostic_) {
            wardogs::log_warning(
                "pinned.unlock_event_create_failed windows_error=" +
                std::to_string(GetLastError()));
        }
        bool startup_hotkeys_ready = diagnostic_;
        try {
            if (!diagnostic_) {
                restore_current_hotkeys();
                startup_hotkeys_ready = true;
            }
        }
        catch (const std::exception& error) {
            wardogs::log_error("hotkey.startup_failed error=" +
                               std::string(error.what()));
            set_status(wardogs::i18n::text(QStringLiteral("Горячие клавиши недоступны: ")) + error_text(error), true);
        }
        if (!diagnostic_ && settings_.quick_workflow_migrated) {
            try {
                wardogs::save_settings(settings_);
                settings_.quick_workflow_migrated = false;
                if (startup_hotkeys_ready)
                    set_status(wardogs::i18n::text(QStringLiteral("Быстрая игра готова: ")) + qtext(settings_.base_hotkey) +
                        wardogs::i18n::text(QStringLiteral(" — орудие; средняя кнопка — цель.")));
            } catch (const std::exception& error) {
                wardogs::log_error("settings.quick_workflow_save_failed error=" + std::string(error.what()));
                set_status(wardogs::i18n::text(QStringLiteral("Быстрая игра доступна в этом сеансе, но настройки не сохранены: ")) + error_text(error), true);
            }
        }
        if (!startup_error_.isEmpty()) set_status(wardogs::i18n::text(QStringLiteral("Настройки не загружены: ")) + startup_error_, true);
        if (!diagnostic_) {
            show_event_ = CreateEventW(nullptr, FALSE, FALSE, L"Local\\SoNiX.WardogsFireControl.Show");
            if (show_event_) {
                show_notifier_ = new QWinEventNotifier(show_event_, this);
                connect(show_notifier_, &QWinEventNotifier::activated, this, [this](HANDLE) { exit_game_mode(); });
            }
        }
        wardogs::log_info("window.ready");
        wardogs::i18n::watch(this);
        start_terrain_tasks();
        start_ocr_warmup();
        start_accuracy_collection();
        // Archived synthetic sight-correlation checks have a diagnostic-only
        // expiry timer. The user application owns no sight capture or OCR timer.
        if (diagnostic_) {
            hud_freshness_timer_ = new QTimer(this);
            hud_freshness_timer_->setSingleShot(true);
            connect(hud_freshness_timer_, &QTimer::timeout, this,
                [this] { refresh_hud_freshness(); });
        }
        if (!diagnostic_ && settings_.check_updates_on_start) {
            QTimer::singleShot(0, this, [this] {
                if (!closing_ && settings_.check_updates_on_start && updates_) updates_->check(false);
            });
        }
    }

    ~MainWindow() override {
        stop_background_tasks();
        unregister_hotkeys();
        mouse_listener_.stop();
        delete unlock_notifier_;
        delete show_notifier_;
        if (unlock_event_) CloseHandle(unlock_event_);
        if (show_event_) CloseHandle(show_event_);
    }

    void stop_background_tasks() {
        stop_game_helper();
        if (pinned_window_) pinned_window_->flush_preferences();
        closing_ = true;
        if (hud_freshness_timer_) hud_freshness_timer_->stop();
        if (terrain_sync_) terrain_sync_->stop();
        if (terrain_tasks_) terrain_tasks_->stop();
        if (rapid_warmup_.joinable()) { rapid_warmup_.request_stop(); rapid_warmup_.join(); }
        if (worker_.joinable()) { worker_.request_stop(); worker_.join(); }
        if (accuracy_writer_) accuracy_writer_->stop();
        if (reload_diagnostics_writer_.joinable()) reload_diagnostics_writer_.join();
    }

    bool wait_for_diagnostic_terrain() {
        QElapsedTimer timer;
        timer.start();
        while (terrain_loading_ && timer.elapsed() < 5000) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            if (terrain_loading_) Sleep(1);
        }
        return !terrain_loading_;
    }

    bool export_snapshot(const QString& mode, const QString& path) {
        if (mode == QStringLiteral("standalone")) {
            settings_.game_integration_enabled = false;
            update_action_labels();
            manual_toggle_->setChecked(true);
        }
        if (mode == QStringLiteral("selection")) {
            const QFileInfo file(path);
            if (!QDir().mkpath(file.absolutePath()) || !selector_.begin([](auto, auto) {})) return false;
            QApplication::processEvents();
            const bool rendered = selector_.export_preview(file.absoluteFilePath());
            selector_.cancel();
            QSaveFile receipt(file.absoluteFilePath() + QStringLiteral(".json"));
            const auto bytes = QJsonDocument(QJsonObject{
                {QStringLiteral("language"), settings_.language == wardogs::UiLanguage::english ? QStringLiteral("en") : QStringLiteral("ru")},
                {QStringLiteral("mode"), mode}, {QStringLiteral("rendering"), QStringLiteral("Shared Win32 paint routine at actual window DPI; no desktop pixels")},
                {QStringLiteral("widgets"), QJsonArray{QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("nativeSelectionInstructions")},
                    {QStringLiteral("text"), wardogs::i18n::text(QStringLiteral("Выделите текст координат X / Y\nEsc или правая кнопка — отмена"))}}}}}).toJson();
            const bool written = receipt.open(QIODevice::WriteOnly) && receipt.write(bytes) == bytes.size() && receipt.commit();
            return rendered && written;
        }
        const auto snapshot_map = wardogs::game_map_from_key(mode.toStdWString());
        if (wardogs::game_map_has_terrain(snapshot_map)) {
            if (!vehicle_mode_) toggle_mode();
            terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(snapshot_map)));
            if (!wait_for_diagnostic_terrain()) return false;
        } else if (mode != QStringLiteral("ui") && mode != QStringLiteral("terrain-sync") &&
            mode != QStringLiteral("terrain-retry") && mode != QStringLiteral("first-start") && mode != QStringLiteral("standalone") &&
            mode != QStringLiteral("settings") && mode != QStringLiteral("recognition") &&
            mode != QStringLiteral("recognition-bottom") && mode != QStringLiteral("tutorial-bottom") &&
            mode != QStringLiteral("tutorial-keys") && mode != QStringLiteral("tutorial-help") &&
            mode != QStringLiteral("tutorial") && mode != QStringLiteral("notice") &&
            mode != QStringLiteral("helpers") && mode != QStringLiteral("helpers-team") &&
            mode != QStringLiteral("helpers-reload") && mode != QStringLiteral("helpers-humanizer")) {
            terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::training)));
            base_input_->setText(QStringLiteral("80 80"));
            manual_base();
            target_input_->setText(QStringLiteral("84 83"));
            manual_target();
        }
        std::unique_ptr<QTemporaryDir> planning_snapshot_data;
        std::unique_ptr<QDialog> dialog;
        QWidget* view = this;
        if (mode == QStringLiteral("helpers") || mode == QStringLiteral("helpers-team") ||
            mode == QStringLiteral("helpers-reload") || mode == QStringLiteral("helpers-humanizer")) {
            dialog = std::make_unique<GameHelpersDialog>(settings_);
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("gameHelpersTabs")))
                tabs->setCurrentIndex(mode == QStringLiteral("helpers-reload") ||
                                      mode == QStringLiteral("helpers-humanizer") ? 2 :
                                      mode == QStringLiteral("helpers-team") ? 1 : 0);
            if (mode == QStringLiteral("helpers-humanizer")) {
                // Display-only expansion; preferences and running state are
                // never persisted or activated by a diagnostic snapshot.
                for (const auto* name : {"reloadKeyRandom", "reloadStageRandom"}) {
                    auto* control = dialog->findChild<QCheckBox*>(QString::fromLatin1(name));
                    if (!control) return false;
                    control->setChecked(true);
                }
            }
        }
        else if (mode == QStringLiteral("settings") || mode.startsWith(QStringLiteral("recognition"))) {
            dialog = std::make_unique<SettingsDialog>(settings_);
            if (mode.startsWith(QStringLiteral("recognition")))
                if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("settingsTabs")))
                    tabs->setCurrentIndex(mode == QStringLiteral("recognition-hotkeys") ? 1 :
                        mode == QStringLiteral("recognition-reticle") ? 2 : 3);
        }
        else if (mode.startsWith(QStringLiteral("tutorial"))) {
            dialog.reset(make_help_dialog(false));
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("helpTabs")))
                tabs->setCurrentIndex(mode == QStringLiteral("tutorial-keys") ? 1 : mode == QStringLiteral("tutorial-help") ? 2 : 0);
        }
        else if (mode == QStringLiteral("notice")) dialog.reset(make_help_dialog(true));
        else if (mode.startsWith(QStringLiteral("planning"))) {
            planning_snapshot_data = std::make_unique<QTemporaryDir>();
            if (!planning_snapshot_data->isValid()) return false;
            if (!vehicle_mode_) toggle_mode();
            target_input_->setText(QStringLiteral("100 80"));
            manual_target();
            dialog = std::make_unique<PlanningDialog>([this] { return planning_context(); },
                [this](auto kind, auto point, auto map, auto weapon) {
                    apply_planning_point(kind, point, map, weapon);
                }, this, std::filesystem::path(planning_snapshot_data->path().toStdWString()));
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("planningTabs"))) {
                if (mode == QStringLiteral("planning-positions")) tabs->setCurrentIndex(1);
                else if (mode == QStringLiteral("planning-times")) tabs->setCurrentIndex(2);
                else if (mode == QStringLiteral("planning-profiles")) tabs->setCurrentIndex(3);
            }
            if (mode == QStringLiteral("planning-details"))
                if (auto* details = dialog->findChild<QToolButton*>(QStringLiteral("planningResultDetails"))) details->setChecked(true);
        }
        else if (mode == QStringLiteral("terrain-sync") || mode == QStringLiteral("terrain-retry")) {
            auto preview = std::make_unique<wardogs::TerrainProgressDialog>(this);
            preview->update_progress({"zestafona", 3, 4, 3770000, 6413236, false});
            if (mode == QStringLiteral("terrain-retry")) preview->show_failure({"ozeti", "sabatulo"});
            dialog = std::move(preview);
        }
        else if (mode == QStringLiteral("folder")) {
            dialog = make_terrain_folder_dialog();
        } else if (mode == QStringLiteral("error")) {
            QString problem;
            try { (void)wardogs::parse_manual_coordinate(L"invalid"); }
            catch (const std::exception& error) { problem = error_text(error); }
            dialog = std::make_unique<QMessageBox>(QMessageBox::Warning,
                wardogs::i18n::text(QStringLiteral("Диагностика")), problem, QMessageBox::Ok, this);
        }
        else if (mode == QStringLiteral("pinned") || mode == QStringLiteral("pinned-menu") ||
                 mode == QStringLiteral("pinned-locked") || mode == QStringLiteral("pinned-helpers")) {
            enter_pinned_mode(); view = pinned_window_.get();
            if (mode == QStringLiteral("pinned-locked")) pinned_window_->set_locked(true);
        }
        else if (mode == QStringLiteral("reticle")) {
            ghost_window_->begin_adjustment();
            view = ghost_window_.get();
        }
        else if (mode == QStringLiteral("vehicle") || mode.startsWith(QStringLiteral("vehicle-pinned")) ||
                 mode == QStringLiteral("calibration")) {
            terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::training)));
            if (!vehicle_mode_) toggle_mode();
            target_input_->setText(QStringLiteral("92 90"));
            manual_target();
            toggle_ghost_arc();
            if (mode.startsWith(QStringLiteral("vehicle-pinned"))) {
                enter_pinned_mode();
                view = pinned_window_.get();
                if (mode == QStringLiteral("vehicle-pinned-locked")) pinned_window_->set_locked(true);
            } else if (mode == QStringLiteral("calibration")) {
                calibration_toggle_->setChecked(true);
                QApplication::processEvents();
                findChild<QScrollArea*>(QStringLiteral("mainContentScroll"))->ensureWidgetVisible(calibration_group_);
            }
        }
        else if (mode == QStringLiteral("fire-control")) {
            if (!vehicle_mode_) toggle_mode();
            accept_manual_target({80,102});
            if (effective_vehicle_arc() != wardogs::Arc::high) toggle_ghost_arc();
            OcrMessage context;
            capture_impact_context(context);
            if (!record_continuous_impact({80.2,101.7}, QStringLiteral("fixture"), *context.impact_firing)) return false;
            fire_details_toggle_->setChecked(true);
        }
        else if (mode == QStringLiteral("workspace") || mode == QStringLiteral("workspace-sidebar")) {
            if (!vehicle_mode_) toggle_mode();
            accept_manual_target({80,102});
            if (mode == QStringLiteral("workspace-sidebar")) { session_toggle_->setChecked(true); resize(640, 720); }
        }
        else if (mode == QStringLiteral("review") || mode == QStringLiteral("review-bottom")) {
            OcrMessage message;
            message.action = OcrAction::target; message.success = true;
            message.input_epoch = input_epoch_; message.point = {84, 83};
            message.text = L"x81.25, y83.50\nx84.00, y83.00";
            message.assessment = wardogs::assess_ocr_result({message.text, 0.92F, 0.62F});
            finish_ocr(std::move(message));
        }
        else if (mode == QStringLiteral("compact") || mode == QStringLiteral("first-start")) resize(640, 500);
        else if (mode == QStringLiteral("manual") || mode == QStringLiteral("manual-bottom")) manual_toggle_->setChecked(true);
        if (dialog) { view = dialog.get(); view->show(); }
        view->show();
        QApplication::processEvents();
        // Content changes can post a second layout request to the outer footer.
        // Settle that request before rendering the diagnostic window.
        QApplication::processEvents();
        if (mode == QStringLiteral("workspace") ||
            mode == QStringLiteral("workspace-sidebar") || mode == QStringLiteral("standalone") ||
            mode == QStringLiteral("compact") || mode == QStringLiteral("first-start")) {
            // Scale factors change the runner's logical desktop size. Hold
            // the requested diagnostic viewport constant across actual DPIs,
            // after ordinary screen fitting has finished. This affects only
            // snapshots; the real application still fits the user's display.
            const bool narrow = mode == QStringLiteral("workspace-sidebar") ||
                mode == QStringLiteral("compact") || mode == QStringLiteral("first-start");
            setFixedSize(narrow ? 640 : 880,
                mode == QStringLiteral("compact") || mode == QStringLiteral("first-start") ? 500 : 720);
            QApplication::processEvents();
            QApplication::processEvents();
        }
        if (mode == QStringLiteral("helpers") || mode == QStringLiteral("helpers-team") ||
            mode == QStringLiteral("helpers-reload") || mode == QStringLiteral("helpers-humanizer")) {
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("gameHelpersTabs")))
                if (auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget()))
                    if (auto* field = dialog->findChild<QWidget*>(mode == QStringLiteral("helpers")
                            ? QStringLiteral("buildHelperHold") : mode == QStringLiteral("helpers-team")
                            ? QStringLiteral("teamPikerInterval") : mode == QStringLiteral("helpers-humanizer")
                            ? QStringLiteral("reloadKeyRandom") : QStringLiteral("reloadHelperStageGap"))) {
                        // Like a user scrolling a smaller/high-DPI display,
                        // expose the timing field before checking its pixels.
                        if (mode == QStringLiteral("helpers-humanizer")) {
                            const int top = field->parentWidget()->mapTo(scroll->widget(), QPoint{}).y();
                            scroll->verticalScrollBar()->setValue(top);
                        } else {
                            // Spin boxes expose a caret rectangle to
                            // ensureWidgetVisible; frame the complete control.
                            const QPoint center = field->mapTo(scroll->widget(), field->rect().center());
                            scroll->ensureVisible(center.x(), center.y(), 0, field->height() / 2 + 8);
                        }
                        QApplication::processEvents();
                    }
        }
        if (mode == QStringLiteral("recognition-bottom")) {
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("settingsTabs")))
                if (auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget()))
                    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        } else if (mode == QStringLiteral("recognition-hotkeys") || mode == QStringLiteral("recognition-reticle")) {
            if (auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("settingsTabs")))
                if (auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget())) {
                    auto* control = dialog->findChild<QWidget*>(mode == QStringLiteral("recognition-reticle")
                        ? QStringLiteral("ghostReticlePreset") : QStringLiteral("impactHotkey"));
                    if (control) scroll->ensureWidgetVisible(control, 0, 80);
                }
        } else if (mode == QStringLiteral("review-bottom")) {
            findChild<QScrollArea*>(QStringLiteral("mainContentScroll"))->ensureWidgetVisible(ocr_review_, 0, 10);
        } else if (mode == QStringLiteral("manual-bottom")) {
            findChild<QScrollArea*>(QStringLiteral("mainContentScroll"))->ensureWidgetVisible(ocr_text_, 0, 10);
        } else if (mode == QStringLiteral("tutorial-bottom")) {
            if (auto* browser = dialog->findChild<QTextBrowser*>(QStringLiteral("helpText")))
                browser->verticalScrollBar()->setValue(browser->verticalScrollBar()->maximum());
        } else if (mode == QStringLiteral("planning-details")) {
            auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("planningTabs"));
            auto* scroll = tabs ? qobject_cast<QScrollArea*>(tabs->currentWidget()) : nullptr;
            auto* result = dialog->findChild<QWidget*>(QStringLiteral("flightTimeResult"));
            if (!scroll || !result) return false;
            scroll->ensureWidgetVisible(result, 0, 10);
        } else if (mode == QStringLiteral("planning-times")) {
            // This page can scroll after its guidance text wraps. Capture the
            // actual measurement table, which is the surface this mode verifies;
            // the accepted coordinates above the tabs stay in view.
            auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("planningTabs"));
            auto* scroll = tabs ? qobject_cast<QScrollArea*>(tabs->currentWidget()) : nullptr;
            auto* table = dialog->findChild<QWidget*>(QStringLiteral("flightMeasurements"));
            if (!scroll || !table) return false;
            scroll->ensureWidgetVisible(table, 0, 10);
        } else if (mode == QStringLiteral("fire-control")) {
            // Fix only the diagnostic canvas after startup layout settles.
            // Native maximum tracking size on a small desktop can constrain a
            // plain resize, hiding the ranging report below the scroll viewport.
            setFixedSize(1120,1040);
        }
        QApplication::processEvents();
        if (mode == QStringLiteral("fire-control")) QApplication::processEvents();
        if (mode == QStringLiteral("pinned-menu") || mode == QStringLiteral("vehicle-pinned-menu")) {
            // Settle the parent window's initial hide/show and activation first,
            // then open the actual popup as a later user interaction does.
            // QWidget::grab can render a hidden popup, so require live visibility.
            QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(20, 20),
                                   pinned_window_->mapToGlobal(QPoint(20, 20)));
            QApplication::sendEvent(pinned_window_.get(), &event);
            view = pinned_window_->findChild<QWidget*>(QStringLiteral("pinnedContextMenu"));
            if (!view) return false;
            QApplication::processEvents();
            QApplication::processEvents();
            if (!view->isVisible() || QApplication::activePopupWidget() != view) return false;
        }
        if (mode == QStringLiteral("pinned-helpers") || mode == QStringLiteral("vehicle-pinned-helpers")) {
            auto sample = settings_.game_helpers;
            sample.build.enabled = sample.team.enabled = true;
            sample.build.hotkey = L"Ctrl+F6";
            sample.team.hotkey = L"Shift+F7";
            // Display-only fixture. No runner or synthetic input is started.
            pinned_window_->set_helpers_status(sample, mode == QStringLiteral("pinned-helpers")
                ? wardogs::GameHelperMode::build : wardogs::GameHelperMode::team);
            QApplication::processEvents();
        }
        if (mode == QStringLiteral("vehicle-pinned-reload")) {
            wardogs::GameHelpersPreferences sample;
            sample.build.enabled = sample.team.enabled = sample.reload.enabled = true;
            // Display-only fixture: neither an armed trigger nor an input
            // runner is started, and the user profile remains untouched.
            pinned_window_->set_helpers_status(sample, wardogs::GameHelperMode::reload, true);
            pinned_window_->set_workflow_status(wardogs::i18n::text(
                QStringLiteral("Перезарядка SPH-2 включена · ожидание R")));
            QApplication::processEvents();
        }
        const QFileInfo file(path);
        if (!QDir().mkpath(file.absolutePath())) return false;
        QJsonArray widgets;
        auto objects = view->findChildren<QWidget*>();
        objects.prepend(view);
        for (auto* widget : objects) {
            QJsonObject item{{QStringLiteral("type"), QString::fromLatin1(widget->metaObject()->className())},
                {QStringLiteral("name"), widget->objectName()}, {QStringLiteral("visible"), widget->isVisible()},
                {QStringLiteral("enabled"), widget->isEnabled()},
                {QStringLiteral("width"), widget->width()}, {QStringLiteral("height"), widget->height()}};
            QRect snapshot_rect(view->mapFromGlobal(widget->mapToGlobal(QPoint{})), widget->size());
            if (widget->isVisible()) {
                for (auto* ancestor = widget->parentWidget(); ancestor && ancestor != view;
                     ancestor = ancestor->parentWidget()) {
                    if (ancestor->isWindow()) break;
                    snapshot_rect = snapshot_rect.intersected(
                        QRect(view->mapFromGlobal(ancestor->mapToGlobal(QPoint{})), ancestor->size()));
                }
                snapshot_rect = snapshot_rect.intersected(view->rect());
            } else {
                snapshot_rect = {};
            }
            item.insert(QStringLiteral("snapshot_rect"), QJsonObject{
                {QStringLiteral("x"), snapshot_rect.x()}, {QStringLiteral("y"), snapshot_rect.y()},
                {QStringLiteral("width"), snapshot_rect.width()}, {QStringLiteral("height"), snapshot_rect.height()}});
            for (const auto* property : {"text", "title", "windowTitle", "toolTip", "accessibleName", "accessibleDescription", "placeholderText"}) {
                const auto value = widget->property(property).toString();
                if (!value.isEmpty()) item.insert(QString::fromLatin1(property), value);
            }
            if (widget->property("active").isValid())
                item.insert(QStringLiteral("active"), widget->property("active").toBool());
            if (widget->property("helperState").isValid())
                item.insert(QStringLiteral("helperState"), widget->property("helperState").toString());
            if (auto* label = qobject_cast<QLabel*>(widget)) {
                item.insert(QStringLiteral("wordWrap"), label->wordWrap());
                const QFontMetrics metrics(label->font());
                int text_width = 0;
                for (const auto& line : label->text().split(QLatin1Char('\n')))
                    text_width = std::max(text_width, metrics.horizontalAdvance(line));
                item.insert(QStringLiteral("text_width"), text_width);
                item.insert(QStringLiteral("text_line_height"), metrics.height());
                item.insert(QStringLiteral("content_width"), label->contentsRect().width());
                item.insert(QStringLiteral("required_height"), label->heightForWidth(label->width()));
            }
            if (auto* editor = qobject_cast<QLineEdit*>(widget)) {
                const QFontMetrics metrics(editor->font());
                QStyleOptionFrame option;
                option.initFrom(editor);
                option.rect = editor->contentsRect();
                option.lineWidth = editor->hasFrame()
                    ? editor->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, editor) : 0;
                option.state |= QStyle::State_Sunken;
                if (editor->isReadOnly()) option.state |= QStyle::State_ReadOnly;
                const QRect content = editor->style()->subElementRect(QStyle::SE_LineEditContents, &option, editor)
                    .marginsRemoved(editor->textMargins()).adjusted(2, 1, -2, -1);
                item.insert(QStringLiteral("text_width"), metrics.horizontalAdvance(editor->text()));
                item.insert(QStringLiteral("text_line_height"), metrics.height());
                item.insert(QStringLiteral("text_content_rect"), QJsonObject{
                    {QStringLiteral("x"), content.x()}, {QStringLiteral("y"), content.y()},
                    {QStringLiteral("width"), content.width()}, {QStringLiteral("height"), content.height()}});
            }
            if (auto* browser = qobject_cast<QTextBrowser*>(widget))
                item.insert(QStringLiteral("content"), browser->toPlainText());
            if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                QJsonArray values;
                for (int index = 0; index < combo->count(); ++index) values.append(combo->itemText(index));
                item.insert(QStringLiteral("items"), values);
            }
            if (auto* button = qobject_cast<QAbstractButton*>(widget)) item.insert(QStringLiteral("checked"), button->isChecked());
            if (auto* tabs = qobject_cast<QTabWidget*>(widget)) {
                QJsonArray values;
                for (int index = 0; index < tabs->count(); ++index) values.append(tabs->tabText(index));
                item.insert(QStringLiteral("tabs"), values);
                item.insert(QStringLiteral("count"), tabs->count());
                item.insert(QStringLiteral("currentIndex"), tabs->currentIndex());
            }
            widgets.append(item);
        }
        QJsonArray main_commands;
        if (vehicle_mode_) {
            for (const auto arc : {wardogs::Arc::low, wardogs::Arc::high}) {
                const auto* solution = arc == wardogs::Arc::low ? low_solution_ : high_solution_;
                main_commands.append(QJsonObject{
                    {QStringLiteral("arc"), arc == wardogs::Arc::low ? QStringLiteral("low") : QStringLiteral("high")},
                    {QStringLiteral("distance"), solution->distance_text()}, {QStringLiteral("bearing"), solution->bearing_text()},
                    {QStringLiteral("mil"), solution->mil_text()}, {QStringLiteral("table_distance"), solution->table_distance_text()},
                    {QStringLiteral("available"), arc == wardogs::Arc::low ? low_result_.has_value() : high_result_.has_value()},
                    {QStringLiteral("selected"), effective_vehicle_arc() == arc}});
            }
        } else {
            main_commands.append(QJsonObject{{QStringLiteral("arc"), QStringLiteral("mortar")},
                {QStringLiteral("distance"), distance_->text()}, {QStringLiteral("bearing"), bearing_->text()},
                {QStringLiteral("mil"), mortar_mil_result_ ? mortar_mil_->text() : QStringLiteral("—")},
                {QStringLiteral("table_distance"), QString{}}, {QStringLiteral("available"), mortar_mil_result_.has_value()},
                {QStringLiteral("selected"), true}});
        }
        QJsonObject pinned_context;
        if (pinned_window_) {
            if (auto* context = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedContextCaption"))) {
                pinned_context.insert(QStringLiteral("caption"), context->text());
                pinned_context.insert(QStringLiteral("detail"), context->toolTip());
            }
            if (auto* status = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedWorkflowStatus")))
                pinned_context.insert(QStringLiteral("status"), status->text());
        }
        QSaveFile receipt(file.absoluteFilePath() + QStringLiteral(".json"));
        const auto bytes = QJsonDocument(QJsonObject{
            {QStringLiteral("language"), settings_.language == wardogs::UiLanguage::english ? QStringLiteral("en") : QStringLiteral("ru")},
            {QStringLiteral("mode"), mode}, {QStringLiteral("game_integration_enabled"), settings_.game_integration_enabled},
            {QStringLiteral("map_confirmed"), map_confirmed_},
            {QStringLiteral("terrain_id"), terrain_ ? QString::fromStdString(terrain_->map_id()) : QString{}},
            {QStringLiteral("terrain_embedded"), terrain_map_ && terrain_map_->embedded()},
            {QStringLiteral("terrain_sample_ok"), terrain_ && terrain_->height_at({81.6, 81.6}).has_value()},
            {QStringLiteral("main_commands"), main_commands}, {QStringLiteral("pinned_context"), pinned_context},
            {QStringLiteral("pinned_locked"), pinned_window_ && pinned_window_->is_locked()},
            {QStringLiteral("pinned_always_on_top"), pinned_window_ && pinned_window_->always_on_top()},
            {QStringLiteral("pinned_unlock_hotkey"), qtext(settings_.pinned_card.unlock_hotkey)},
            {QStringLiteral("snapshot_dpr"), view->devicePixelRatioF()},
            {QStringLiteral("snapshot_width"), view->width()}, {QStringLiteral("snapshot_height"), view->height()},
            {QStringLiteral("widgets"), widgets}}).toJson();
        const bool written = receipt.open(QIODevice::WriteOnly) && receipt.write(bytes) == bytes.size() && receipt.commit();
        return written && view->grab().save(file.absoluteFilePath(), "PNG");
    }

    QJsonObject run_self_test(const QString& image_path, bool test_capture_window = false,
                             DWORD capture_fixture_pid = 0) {
        auto previous_clipboard = std::make_unique<QMimeData>();
        if (const auto* mime = QApplication::clipboard()->mimeData())
            for (const auto& format : mime->formats()) previous_clipboard->setData(format, mime->data(format));
        QJsonArray checks;
        bool passed = true;
        auto check = [&](const char* name, bool success) {
            passed = passed && success;
            QJsonObject item{{QStringLiteral("name"), QString::fromUtf8(name)}, {QStringLiteral("passed"), success}};
            if (!success) {
                item.insert(QStringLiteral("status"), status_->text());
                item.insert(QStringLiteral("ocr"), ocr_text_->text());
                if (pending_ocr_) item.insert(QStringLiteral("review_reason"), ocr_review_reason_->text());
                if (std::string_view{name}.starts_with("clipboard_")) {
                    const auto clipboard_text = QApplication::clipboard()->text();
                    item.insert(QStringLiteral("clipboard_characters"), clipboard_text.size());
                    item.insert(QStringLiteral("clipboard_has_weapon"), clipboard_text.contains(QStringLiteral("SPH-2")));
                    item.insert(QStringLiteral("clipboard_has_mil"), clipboard_text.contains(QStringLiteral("MIL")));
                    item.insert(QStringLiteral("clipboard_owned"), QApplication::clipboard()->ownsClipboard());
                    item.insert(QStringLiteral("clipboard_unicode_format"), static_cast<bool>(IsClipboardFormatAvailable(CF_UNICODETEXT)));
                    item.insert(QStringLiteral("clipboard_sequence_now"), static_cast<qint64>(GetClipboardSequenceNumber()));
                    item.insert(QStringLiteral("clipboard_copy"), clipboard_copy_diagnostics_);
                }
            }
            checks.append(item);
        };
        auto click = [&](const char* name) {
            auto* button = findChild<QPushButton*>(QString::fromUtf8(name));
            if (button) button->click();
            QApplication::processEvents();
        };
        {
            // Exercise the real controller's post-cycle writer twice using
            // synthetic RAM frames, without capture, game input or a profile.
            QTemporaryDir temporary(QStringLiteral("wardogs-reload-writer-XXXXXX"));
            bool saved = temporary.isValid();
            for (int cycle = 1; saved && cycle <= 2; ++cycle) {
                auto context = std::make_shared<ReloadCaptureContext>();
                const auto directory = std::filesystem::path{temporary.path().toStdWString()} /
                    std::to_wstring(cycle);
                context->recorder = std::make_shared<wardogs_ui::ReloadDiagnosticSession>(directory);
                wardogs::Image frame;
                frame.width = 2; frame.height = 2; frame.bgr.assign(12, 0);
                wardogs::ReloadVisionDiagnostics vision;
                vision.failure = wardogs::ReloadDetectionFailure::not_enough_glyphs;
                saved = context->recorder->add_frame(std::move(frame), {0, 0, 2, 2},
                    vision, std::nullopt, 1, 1, 2);
                reload_capture_context_ = context;
                finish_reload_capture();
                if (reload_diagnostics_writer_.joinable()) reload_diagnostics_writer_.join();
                QApplication::processEvents();
                saved = saved && !reload_diagnostics_saving_.load(std::memory_order_acquire) &&
                    !reload_capture_context_ && std::filesystem::exists(directory / L"session.json") &&
                    !std::filesystem::exists(directory / L"frame-2.png");
            }
            check("reload_diagnostics_writer_saves_once_and_can_be_reused_without_input", saved);
        }
        {
            auto context = std::make_shared<ReloadCaptureContext>();
            context->window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(123));
            context->client = {100, 100, 2660, 1540};
            context->search = {0, 0, 2560, 1440};
            context->tracked = wardogs::ImageRect{1100, 900, 1390, 1030};
            reload_capture_context_ = context;
            finish_reload_capture();
            check("reload_finished_capture_retains_strip_for_the_next_R",
                reload_region_tracker_.lookup(context->region_key()).has_value());
            context->recognition_failed = true;
            reload_capture_context_ = context;
            finish_reload_capture();
            check("reload_failed_capture_discards_position_for_fresh_discovery",
                !reload_region_tracker_.lookup(context->region_key()));
        }
        check("first_launch_has_no_fake_base", !base_set_ && !target_ && distance_->text() == QStringLiteral("—"));
        check("sph2_first_low_command_defaults_to_empirical_table",
            !settings_.sph2_low_height_model &&
            sph2_height_policy() == wardogs::Sph2HeightPolicy::empirical_flat_low);
        {
            const auto policy = sph2_height_policy();
            continuous_calibration_.emplace(wardogs::Point{0, 0},
                wardogs::PlatformCalibration{wardogs::identity_rotation(), 0.0},
                wardogs::ContinuousCorrectionMode::local_only, false, false, policy);
            const auto firing = continuous_calibration_->firing_snapshot({20, 0}, wardogs::Arc::low, -63.45);
            (void)continuous_calibration_->add_landing(firing, {19.5, 0}, -63.45);
            automatic_analysis_ = AnalysisCache{{0, 0}, {20, 0}, wardogs::GameMap::training, nullptr, {}, policy};
            settings_.sph2_low_height_model = true;
            refresh_sph2_height_policy();
            check("sph2_height_policy_change_discards_incompatible_corrections_and_analysis",
                !continuous_calibration_ && !automatic_analysis_ && !base_set_ && !target_ &&
                sph2_height_policy() == wardogs::Sph2HeightPolicy::retained_approximation);
            settings_.sph2_low_height_model = false;
            refresh_sph2_height_policy();
        }
        check("default_workspace_has_one_next_action_and_three_steps", next_step_ && !next_step_->text().isEmpty() &&
            std::all_of(workflow_steps_.begin(), workflow_steps_.end(), [](const auto* step) { return step && !step->text().isEmpty(); }));
        check("secondary_session_and_ranging_details_start_collapsed", side_panel_->isHidden() && fire_details_->isHidden());
        session_toggle_->setChecked(true);
        check("session_details_remain_available_by_disclosure", !side_panel_->isHidden() && history_selector_ && direction_plot_ && readiness_);
        session_toggle_->setChecked(false);
        fire_details_toggle_->setChecked(true);
        check("ranging_details_remain_available_by_disclosure", !fire_details_->isHidden() && fire_control_summary_ && fire_control_reset_);
        fire_details_toggle_->setChecked(false);
        {
            const auto generation = terrain_generation_;
            terrain_loading_ = true;
            auto stale = std::make_shared<wardogs::TerrainTaskResult>();
            stale->request = {generation + 1, wardogs::TerrainTaskKind::load_map, "bakurani", std::nullopt};
            finish_terrain_task(stale);
            check("terrain_old_generation_cannot_complete_current_map", terrain_loading_ && !map_confirmed_ && !terrain_);
            stale->request.generation = generation;
            finish_terrain_task(stale);
            check("terrain_wrong_map_cannot_complete_current_generation", terrain_loading_ && !map_confirmed_ && !terrain_);
            terrain_loading_ = false;
        }
        {
            enter_game_after_terrain_ = true;
            std::unique_ptr<QDialog> help(make_help_dialog(false));
            auto* tabs = help->findChild<QTabWidget*>(QStringLiteral("helpTabs"));
            auto* keys = help->findChild<QTextBrowser*>(QStringLiteral("helpKeys"));
            check("help_is_split_into_start_keys_and_troubleshooting", tabs && tabs->count() == 3 &&
                keys && keys->toPlainText().contains(qtext(settings_.base_hotkey)));
            check("opening_help_cancels_pending_game_entry", !enter_game_after_terrain_);
        }
        {
            const auto original_settings = settings_;
            const auto original_base = base_;
            const auto original_target = target_;
            const auto original_input_epoch = input_epoch_;
            const auto original_base_input = base_input_->text();
            const auto original_target_input = target_input_->text();
            settings_.middle_mouse_enabled = false;
            settings_.target_hotkey = L"Ctrl+Alt+T";
            settings_.game_integration_enabled = true;
            {
                std::unique_ptr<QDialog> help(make_help_dialog(false));
                auto* start = help->findChild<QTextBrowser*>(QStringLiteral("helpText"));
                auto* keys = help->findChild<QTextBrowser*>(QStringLiteral("helpKeys"));
                check("help_without_middle_mouse_uses_current_target_key", start && keys &&
                      start->toPlainText().contains(qtext(settings_.target_hotkey)) &&
                      start->toPlainText().contains(QStringLiteral("Mark Coordinates")) &&
                      keys->toPlainText().contains(qtext(settings_.target_hotkey)) &&
                      keys->toPlainText().contains(wardogs::i18n::text(QStringLiteral("Выключено"))));
            }
            settings_.game_integration_enabled = false;
            {
                std::unique_ptr<QDialog> help(make_help_dialog(false));
                auto* start = help->findChild<QTextBrowser*>(QStringLiteral("helpText"));
                auto* keys = help->findChild<QTextBrowser*>(QStringLiteral("helpKeys"));
                const auto capture_disabled = wardogs::i18n::text(QStringLiteral(
                    "Игровой захват, глобальные клавиши и окна поверх игры выключены."));
                const auto capture_setup = wardogs::i18n::text(QStringLiteral(
                    "Для автоматического захвата: Настройки → Основные → отключите «Только ручной ввод»."));
                check("standalone_help_starts_with_manual_input_and_exact_capture_setting", start && keys &&
                      start->toPlainText().contains(capture_disabled) &&
                      start->toPlainText().contains(wardogs::i18n::text(QStringLiteral("Ввод вручную"))) &&
                      start->toPlainText().contains(QStringLiteral("12.34 56.78")) &&
                      start->toPlainText().contains(capture_setup) &&
                      !start->toPlainText().contains(qtext(settings_.target_hotkey)) &&
                      keys->toPlainText().contains(capture_disabled));
                if (start && keys) {
                    const auto other_language = wardogs::i18n::language() == wardogs::UiLanguage::russian
                        ? wardogs::UiLanguage::english : wardogs::UiLanguage::russian;
                    wardogs::i18n::set_language(other_language);
                    check("standalone_help_html_switches_language_without_losing_bound_parameters",
                          start->toPlainText().contains(wardogs::i18n::text(QStringLiteral(
                              "Для автоматического захвата: Настройки → Основные → отключите «Только ручной ввод»."))) &&
                          keys->toPlainText().contains(qtext(settings_.target_hotkey)) &&
                          keys->toPlainText().contains(wardogs::i18n::text(QStringLiteral(
                              "Игровой захват, глобальные клавиши и окна поверх игры выключены."))));
                    wardogs::i18n::set_language(original_settings.language);
                }
            }
            settings_ = original_settings;
            check("help_profile_examples_preserve_session_and_entered_coordinates",
                  base_ == original_base && target_ == original_target && input_epoch_ == original_input_epoch &&
                  base_input_->text() == original_base_input && target_input_->text() == original_target_input &&
                  settings_.middle_mouse_enabled == original_settings.middle_mouse_enabled &&
                  settings_.game_integration_enabled == original_settings.game_integration_enabled &&
                  settings_.target_hotkey == original_settings.target_hotkey);
        }
        check("diagnostic_previews_do_not_construct_network_updates", !updates_ &&
              !findChild<QPushButton*>(QStringLiteral("checkUpdatesButton"))->isEnabled());
        check("diagnostic_previews_do_not_open_user_accuracy_archive", !accuracy_writer_);
        check("game_map_must_be_explicitly_confirmed_for_new_session", !map_confirmed_ &&
              selected_game_map() == wardogs::GameMap::unselected && confirm_map_->isVisible());
        show_result({84, 83});
        enter_game_mode();
        check("unselected_map_blocks_guidance_copy_and_game_entry", !map_confirmed_ &&
              !low_result_ && !high_result_ && !mortar_mil_result_ && !copy_button_->isEnabled() && !game_mode_);
        terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::training)));
        check("explicit_training_map_is_ready_and_reports_absent_heights", map_confirmed_ &&
              current_game_map_ == wardogs::GameMap::training && !terrain_ &&
              terrain_summary_->text().contains(wardogs::i18n::text(QStringLiteral("без высот"))) &&
              terrain_summary_->toolTip().contains(wardogs::i18n::text(QStringLiteral("Рельеф не учтён"))));
        check("default_profile_is_ready_for_quick_game", settings_.game_integration_enabled &&
              settings_.middle_mouse_enabled && settings_.automatic_chat_region &&
              settings_.base_hotkey == L"Alt+X" && settings_.exit_game_mode_hotkey == L"Alt+C" &&
              !hotkey_listener_.active() && !mouse_listener_.active());
        {
            bool helpers_opened = false;
            const auto before = settings_.game_helpers;
            QTimer::singleShot(0, this, [&helpers_opened] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    auto* tabs = dialog->findChild<QTabWidget*>(QStringLiteral("gameHelpersTabs"));
                    helpers_opened = tabs && tabs->count() == 3 &&
                        dialog->findChild<QCheckBox*>(QStringLiteral("reloadAutomaticRegion"));
                    dialog->reject();
                }
            });
            click("gameHelpersButton");
            check("helpers_navigation_opens_three_modes_and_cancel_preserves_preferences",
                helpers_opened && settings_.game_helpers == before && !game_helper_.running() && !reload_helper_.running());
            toggle_game_helper(wardogs::GameHelperMode::build, nullptr);
            toggle_reload_helper(nullptr);
            check("helpers_never_start_in_diagnostic_or_without_game_foreground",
                !game_helper_.running() && !reload_helper_.running() &&
                !before.build.enabled && !before.team.enabled && !before.reload.enabled);
        }
        {
            // Exercise the real UI controller while the worker normally owns
            // a key. release_pending() is not a failure until the worker stops.
            const auto before = settings_;
            HWND fixture = CreateWindowExW(0, L"STATIC", L"Reload trigger fixture", 0,
                0, 0, 1, 1, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
            check("reload_arming_fixture_has_a_valid_hidden_window", fixture != nullptr);
            if (fixture) {
                std::atomic<int> downs{}, ups{};
                settings_.game_integration_enabled = true;
                settings_.game_helpers.reload.enabled = true;
                reload_trigger_window_ = fixture;
                reload_trigger_.arm(false);
                toggle_game_helper(wardogs::GameHelperMode::build, nullptr);
                toggle_game_helper(wardogs::GameHelperMode::team, nullptr);
                check("other_helper_shortcuts_outside_game_preserve_reload_arming",
                    reload_trigger_.armed() && !game_helper_.running() && !reload_helper_.running());
                reload_cycle_started_ = true;
                last_started_helper_ = wardogs::GameHelperMode::reload;
                wardogs::ReloadObservation white;
                white.bounds = {10, 10, 210, 50};
                white.confidence = 1.0;
                for (std::size_t slot = 0; slot < white.arrows.size(); ++slot)
                    white.arrows[slot] = {static_cast<wardogs::ReloadDirection>(slot), false};
                wardogs::ReloadHelperTiming timing;
                timing.hold_ms = 500;
                reload_helper_.start({[] { return true; }, [] { return true; },
                    [white] { return std::optional{white}; },
                    [&](wardogs::ReloadDirection, bool down) {
                        if (down) ++downs; else ++ups;
                        return true;
                    }}, timing);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
                while (!reload_helper_.release_pending() && reload_helper_.running() &&
                       std::chrono::steady_clock::now() < deadline) Sleep(1);
                const bool held = reload_helper_.running() && reload_helper_.release_pending();
                poll_reload_trigger();
                check("armed_reload_controller_preserves_a_normal_worker_key_hold",
                    held && reload_trigger_.armed() && reload_helper_.running() && reload_helper_.release_pending());
                stop_game_helper();
                check("armed_reload_controller_stop_releases_only_the_fake_owned_key",
                    downs == 1 && ups == 1 && !reload_helper_.release_pending() && !reload_trigger_.armed());
                DestroyWindow(fixture);
            }
            settings_ = before;
            last_started_helper_ = wardogs::GameHelperMode::none;
            reload_cycle_started_ = false;
            update_game_helper_status();
        }
        map_confirmed_ = false;
        update_readiness();
        check("game_button_explains_explicit_confirmation", game_button_->text() ==
              wardogs::i18n::text(QStringLiteral("Подтвердить карту и в игру")));
        enter_game_mode();
        check("automatic_game_entry_cannot_confirm_a_saved_map", !map_confirmed_ && !game_mode_);
        click("gameButton");
        check("explicit_confirm_and_game_click_confirms_selected_map_and_hides_main",
              map_confirmed_ && game_mode_ && pinned_mode_ && !isVisible() && pinned_window_->isVisible());
        enter_game_after_terrain_ = true;
        exit_game_mode();
        check("explicit_return_cancels_pending_game_entry", !enter_game_after_terrain_);
        check("return_restores_main_and_simple_game_label", isVisible() && !game_mode_ &&
              game_button_->text() == wardogs::i18n::text(QStringLiteral("В игру")));
        check("manual_controls_are_optional", manual_toggle_ && !manual_toggle_->isChecked() &&
              !findChild<QGroupBox*>(QStringLiteral("coordinatesGroup"))->isVisible());
        const auto requested_settings = settings_;
        std::array effective_keys{
            wardogs::parse_hotkey(L"Ctrl+Alt+R"),
            wardogs::parse_hotkey(settings_.base_hotkey),
            wardogs::parse_hotkey(settings_.target_hotkey),
            wardogs::parse_hotkey(settings_.quick_target_hotkey),
            wardogs::parse_hotkey(settings_.impact_hotkey),
            wardogs::parse_hotkey(settings_.ghost_arc_hotkey),
            wardogs::parse_hotkey(L"Ctrl+Alt+F10"),
            wardogs::parse_hotkey(L"Ctrl+Alt+F11")};
        const auto replacement_notice = apply_registered_hotkeys(settings_, effective_keys);
        update_action_labels();
        check("effective_hotkeys_update_actions_and_correct_settings_fields",
              settings_.region_hotkey == L"Ctrl+Alt+R" &&
              settings_.base_hotkey == requested_settings.base_hotkey &&
              settings_.pinned_card.unlock_hotkey == L"Ctrl+Alt+F10" &&
              settings_.exit_game_mode_hotkey == L"Ctrl+Alt+F11" &&
              region_button_->text().contains(QStringLiteral("Ctrl+Alt+R")) &&
              replacement_notice.contains(QStringLiteral("Alt+R → Ctrl+Alt+R")) &&
              settings_.game_integration_enabled == requested_settings.game_integration_enabled &&
              settings_.middle_mouse_enabled == requested_settings.middle_mouse_enabled);
        settings_ = requested_settings;
        bool partial_hotkeys_rejected = false;
        try { (void)apply_registered_hotkeys(settings_, std::span(effective_keys).first(7)); }
        catch (const std::invalid_argument&) { partial_hotkeys_rejected = true; }
        check("partial_effective_hotkeys_do_not_change_settings",
              partial_hotkeys_rejected && settings_.region_hotkey == requested_settings.region_hotkey &&
              settings_.pinned_card.unlock_hotkey == requested_settings.pinned_card.unlock_hotkey);
        update_action_labels();
        settings_.game_integration_enabled = false;
        settings_.middle_mouse_enabled = false;
        diagnostic_ = false;
        begin_region_setup(); begin_quick_target(); start_ocr(OcrAction::base);
        enter_game_mode(); enter_pinned_mode(); set_ghost_enabled(true);
        check("standalone_mode_blocks_capture_game_and_overlays", !selecting_ && !busy_ &&
              !game_mode_ && !pinned_mode_ && !ghost_enabled_ && !hotkey_listener_.active() && !mouse_listener_.active());
        diagnostic_ = true;
        settings_ = requested_settings;
        update_action_labels();
        manual_toggle_->setChecked(true);
        check("optional_impact_before_base_rejected",
              !record_continuous_impact({12, 10}, QStringLiteral("test"),
                  {{12, 10}, wardogs::Arc::low, 30, 20, 0}) && !continuous_calibration_);
        target_input_->setText(QStringLiteral("3 4"));
        click("manualTargetButton");
        check("target_before_base_rejected", !target_ && !copy_button_->isEnabled());
        base_input_->setText(QStringLiteral("0 0"));
        click("manualBaseButton");
        check("real_zero_base_is_allowed", base_set_ && base_ == wardogs::Point{0, 0});
        target_input_->setText(QStringLiteral("3 4"));
        click("manualTargetButton");
        const auto shot = wardogs::calculate_shot(base_, *target_);
        check("manual_ui_distance_bearing_mil", std::abs(shot.distance - 5) < 1e-9 &&
              std::abs(shot.angle - 36.86989764584402) < 1e-9 && mortar_mil_result_.has_value() &&
              distance_->text() == wardogs::i18n::text(qtext(wardogs::format_distance_meters(5))) && copy_button_->isEnabled());
        QApplication::clipboard()->setText(QStringLiteral("x4.00, y3.00"));
        click("pasteTargetButton");
        check("explicit_clipboard_action_calculates_target", target_ == wardogs::Point{4, 3} && mortar_mil_result_);
        QApplication::clipboard()->setText(QStringLiteral("not a coordinate"));
        click("pasteTargetButton");
        check("invalid_clipboard_preserves_target", target_ == wardogs::Point{4, 3});
        target_input_->setText(QStringLiteral("3.123456789 4.234567891")); manual_target();
        const auto precise_target = *target_;
        const auto precise_mil = mortar_mil_result_;
        target_input_->setText(QStringLiteral("4 3")); manual_target();
        recall_target(1);
        check("history_restores_original_coordinate_precision_and_guidance",
              target_ == precise_target && history_.front() == precise_target && mortar_mil_result_ == precise_mil);
        base_capture_pending_ = true;
        recall_target(1);
        check("history_cannot_bypass_an_unconfirmed_new_gun", target_ == precise_target);
        base_capture_pending_ = false;
        target_input_->setText(QStringLiteral("3 4")); manual_target();
        const auto valid_target = target_;
        target_input_->setText(QStringLiteral("not coordinates"));
        click("manualTargetButton");
        check("invalid_manual_input_preserves_last_target", target_ == valid_target);
        const QPoint status_origin = status_->mapTo(this, QPoint{});
        check("feedback_is_outside_scroll_and_visible", status_->text().contains(wardogs::i18n::text(QStringLiteral("Введите"))) &&
              status_origin.y() >= 0 && status_origin.y() + status_->height() <= height());
        OcrMessage stale;
        stale.success = true; stale.point = {100, 100}; stale.input_epoch = input_epoch_;
        stale.map_coordinates = true; stale.map_snapshot_verified = true;
        stale.map_event = wardogs::MiddleMouseEvent{};
        target_input_->setText(QStringLiteral("4 3"));
        click("manualTargetButton");
        finish_ocr(stale);
        check("late_ocr_cannot_overwrite_manual_target", target_ == wardogs::Point{4, 3});
        stale.action = OcrAction::base; stale.input_epoch = input_epoch_;
        base_input_->setText(QStringLiteral("1 1"));
        click("manualBaseButton");
        finish_ocr(stale);
        check("late_ocr_cannot_overwrite_manual_base", base_ == wardogs::Point{1, 1} && !target_);
        target_input_->setText(QStringLiteral("4 3")); manual_target();
        const auto before_review = target_;
        const auto before_review_history = history_.size();
        OcrMessage uncertain;
        uncertain.success = true; uncertain.point = {6, 5}; uncertain.text = L"x4.00 y3.00 x6.00 y5.00";
        uncertain.action = OcrAction::target; uncertain.input_epoch = input_epoch_;
        uncertain.assessment = wardogs::assess_ocr_result({uncertain.text, 0.99F, 0.98F});
        finish_ocr(uncertain);
        check("ambiguous_ocr_preserves_target_and_history", target_ == before_review && history_.size() == before_review_history && pending_ocr_.has_value());
        check("ambiguous_ocr_hides_previous_solution", ocr_hold_ && !mortar_mil_result_ && !copy_button_->isEnabled() && ocr_review_->isVisible());
        ocr_candidates_->setCurrentText(QStringLiteral("6 5"));
        click("confirmOcrButton");
        check("confirmed_ocr_applies_selected_coordinate", target_ == wardogs::Point{6, 5} && !pending_ocr_ && !ocr_hold_ && mortar_mil_result_);
        uncertain.input_epoch = input_epoch_;
        finish_ocr(uncertain);
        click("cancelOcrButton");
        check("cancel_ocr_review_restores_previous_solution", target_ == wardogs::Point{6, 5} && !pending_ocr_ && !ocr_hold_ && mortar_mil_result_);
        uncertain.input_epoch = input_epoch_;
        finish_ocr(uncertain);
        target_input_->setText(QStringLiteral("5 4")); manual_target();
        click("confirmOcrButton");
        check("manual_change_invalidates_pending_ocr", target_ == wardogs::Point{5, 4} && !pending_ocr_ && !ocr_hold_);
        OcrMessage failed;
        failed.input_epoch = input_epoch_; failed.error = QStringLiteral("test capture has no coordinate");
        finish_ocr(failed);
        check("failed_ocr_hides_old_mil_without_changing_target", target_ == wardogs::Point{5, 4} && ocr_hold_ && !mortar_mil_result_ && !copy_button_->isEnabled());
        target_input_->setText(QStringLiteral("5 4"));
        manual_target();
        check("manual_input_recovers_after_ocr_failure", !ocr_hold_ && mortar_mil_result_);
        {
            const auto capture_region_before_retake = region_;
            const auto automatic_chat_before_retake = settings_.automatic_chat_region;
            region_ = wardogs::CaptureRegion{L"WARDOGS_TEST_MISSING_MONITOR", {0, 0, 100, 50}, {1000, 700}};
            settings_.automatic_chat_region = false;
            uncertain.input_epoch = input_epoch_;
            finish_ocr(uncertain);
            const auto old_review = *pending_ocr_;
            const auto history_before_retake = history_;
            start_ocr(OcrAction::target);
            check("target_hotkey_replaces_pending_review_and_capture_failure_keeps_old_guidance_hidden",
                  !busy_ && !pending_ocr_ && input_epoch_ > old_review.input_epoch && ocr_hold_ &&
                  target_ == wardogs::Point{5, 4} && history_ == history_before_retake &&
                  !mortar_mil_result_ && !copy_button_->isEnabled() && !ocr_review_->isVisible());
            finish_ocr(old_review); confirm_ocr();
            check("replaced_target_review_cannot_be_applied_by_late_completion_or_confirmation",
                  !pending_ocr_ && ocr_hold_ && target_ == wardogs::Point{5, 4} && history_ == history_before_retake);
            uncertain.input_epoch = input_epoch_;
            finish_ocr(uncertain);
            check("retaken_ambiguous_target_still_requires_confirmation",
                  pending_ocr_ && ocr_hold_ && target_ == wardogs::Point{5, 4} && !mortar_mil_result_);
            cancel_ocr_review();
            region_ = capture_region_before_retake;
            settings_.automatic_chat_region = automatic_chat_before_retake;
        }
        const auto old_base = base_;
        const auto old_target = target_;
        auto uncertain_base = uncertain;
        uncertain_base.action = OcrAction::base;
        uncertain_base.input_epoch = input_epoch_;
        base_capture_pending_ = true;
        finish_ocr(uncertain_base);
        const auto held_base_epoch = input_epoch_;
        start_map_ocr({});
        check("new_uncertain_gun_blocks_map_without_discarding_review", pending_ocr_ &&
              pending_ocr_->action == OcrAction::base && base_capture_pending_ &&
              input_epoch_ == held_base_epoch && base_ == old_base && target_ == old_target);
        check("uncertain_gun_next_step_offers_review_instead_of_waiting", next_step_->text() ==
              wardogs::i18n::text(QStringLiteral("Проверьте распознанные координаты или повторите захват.")));
        cancel_ocr_review();
        check("rejecting_new_gun_restores_previous_gun_and_solution", !base_capture_pending_ &&
              !ocr_hold_ && base_ == old_base && target_ == old_target && mortar_mil_result_);
        base_capture_pending_ = true;
        failed.action = OcrAction::base; failed.input_epoch = input_epoch_;
        finish_ocr(failed);
        target_input_->setText(QStringLiteral("6 5")); manual_target();
        start_map_ocr({});
        check("failed_new_gun_blocks_auto_and_manual_targets", base_capture_pending_ &&
              base_ == old_base && target_ == old_target && ocr_hold_ && !mortar_mil_result_);
        base_input_->setText(qtext(wardogs::format_point(old_base))); manual_base();
        target_input_->setText(QStringLiteral("5 4")); manual_target();
        check("explicit_manual_gun_recovers_after_failed_capture", !base_capture_pending_ &&
              !ocr_hold_ && base_ == old_base && target_ == old_target && mortar_mil_result_);
        uncertain.input_epoch = input_epoch_;
        finish_ocr(uncertain);
        toggle_mode();
        check("mode_change_explains_cancelled_review", !pending_ocr_ && ocr_hold_ &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("заново"))) && !copy_button_->isEnabled());
        toggle_mode();
        target_input_->setText(QStringLiteral("5 4")); manual_target();
        settings_.automatic_chat_region = false;
        click("gameButton");
        check("quick_game_mode_does_not_require_saved_region", game_mode_ && pinned_mode_);
        exit_game_mode();
        settings_.automatic_chat_region = true;
        uncertain_base.input_epoch = input_epoch_;
        base_capture_pending_ = true;
        finish_ocr(uncertain_base);
        confirm_ocr();
        check("confirmed_custom_capture_gun_enters_game_workflow", !pending_ocr_ &&
              !base_capture_pending_ && base_ == uncertain_base.point && game_mode_ && pinned_mode_);
        exit_game_mode();
        base_input_->setText(qtext(wardogs::format_point(old_base))); manual_base();
        target_input_->setText(QStringLiteral("5 4")); manual_target();
        uncertain.text = L"x6.00 y5.00";
        uncertain.point = {6, 5}; uncertain.force_review = true;
        uncertain.assessment = wardogs::assess_ocr_result({uncertain.text, 0.99F, 0.98F});
        uncertain.input_epoch = input_epoch_;
        const auto before_automatic = target_;
        finish_ocr(uncertain);
        check("unproven_source_requires_review_even_for_one_clear_pair",
              pending_ocr_.has_value() && target_ == before_automatic && ocr_hold_);
        cancel_ocr_review();
        uncertain.force_review = true;
        uncertain.input_epoch = input_epoch_;
        finish_ocr(uncertain);
        game_mode_ = true;
        const auto before_review_return = target_;
        exit_game_mode();
        check("return_to_main_preserves_optional_ocr_review", !game_mode_ && pending_ocr_ &&
              pending_ocr_->input_epoch == input_epoch_ && ocr_review_->isVisible());
        check("return_to_review_preserves_safe_hold_and_target", ocr_hold_ &&
              target_ == before_review_return && !copy_button_->isEnabled());
        confirm_ocr();
        check("optional_review_applies_after_return", !pending_ocr_ && !ocr_hold_ &&
              target_ == wardogs::Point{6, 5} && mortar_mil_result_);
        uncertain.force_review = false;
        target_input_->setText(QStringLiteral("100 100"));
        click("manualTargetButton");
        check("out_of_range_has_no_fictional_mil", !mortar_mil_result_ && target_.has_value());
        click("weaponButton");
        check("SPH2_mode_changes_ui", vehicle_mode_ && !mortar_result_group_->isVisible() && vehicle_result_group_->isVisible());
        base_input_->setText(QStringLiteral("80 80")); click("manualBaseButton");
        target_input_->setText(QStringLiteral("92 90")); click("manualTargetButton");
        check("SPH2_has_both_trajectories", low_result_.has_value() && high_result_.has_value());
        target_input_->setText(QStringLiteral("79.999998 92")); manual_target();
        copy_solution();
        check("copied_SPH2_north_bearing_matches_card_wrap",
              low_result_ && high_result_ && QApplication::clipboard()->text().contains(wardogs::i18n::text(QStringLiteral("Настильная: 0.0° N"))) &&
              QApplication::clipboard()->text().contains(wardogs::i18n::text(QStringLiteral("Навесная: 0.0° N"))) &&
              !QApplication::clipboard()->text().contains(QStringLiteral("360.0°")));
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        check("SPH2_target_distance_uses_meters_on_both_trajectory_cards",
              low_solution_->distance_text() == wardogs::i18n::text(QStringLiteral("1562 м")) &&
              high_solution_->distance_text() == wardogs::i18n::text(QStringLiteral("1562 м")));
        check("SPH2_quick_state_matches_available_guidance", !quick_state_->text().contains(wardogs::i18n::text(QStringLiteral("Наводка недоступна"))) &&
              quick_state_->text().contains(wardogs::i18n::text(QStringLiteral("необязательная поправка"))));
        const auto default_base_hotkey = settings_.base_hotkey;
        settings_.base_hotkey = L"Ctrl+Alt+X";
        base_capture_pending_ = true;
        update_action_labels();
        update_readiness();
        check("custom_base_hotkey_is_used_in_readiness_and_pending_capture_hints",
              quick_state_->text().contains(wardogs::i18n::text(QStringLiteral("повторите Ctrl+Alt+X"))) &&
              readiness_->text().contains(wardogs::i18n::text(QStringLiteral("Ctrl+Alt+X: чат"))) &&
              base_button_->text().contains(QStringLiteral("Ctrl+Alt+X")));
        base_capture_pending_ = false;
        settings_.base_hotkey = default_base_hotkey;
        update_action_labels();
        update_readiness();
        const auto observation_count = [this] {
            return continuous_calibration_ ? continuous_calibration_->sample_count() : std::size_t{};
        };
        const auto impact_for = [this](wardogs::FiringSnapshot firing, double bearing_offset, double mil_offset) {
            const double range = wardogs::sph2_distance_for_mil(firing.mil - mil_offset, firing.arc);
            const double radians = (firing.bearing_deg - bearing_offset) * std::numbers::pi / 180.0;
            return wardogs::Point{base_.x + std::sin(radians) * range / 100.0,
                                  base_.y + std::cos(radians) * range / 100.0};
        };
        check("SPH2_flat_solution_is_ready_without_calibration_or_impact_history",
              !continuous_calibration_ && low_result_ && high_result_ && copy_button_->isEnabled() &&
              vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("Табличный расчёт"))) &&
              vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("рельеф не учтён"))) &&
              vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral(" · настильная: таблица"))) &&
              vehicle_note_->toolTip().contains(wardogs::i18n::text(QStringLiteral(
                  "Настильная: табличная база без высотной модели · наклон орудия не измерен"))));
        check("SPH2_optional_editor_has_no_first_second_shot_sequence",
              calibration_toggle_->text() == wardogs::i18n::text(QStringLiteral("Поправки по попаданию")) &&
              continuous_aim_->isReadOnly() && continuous_impact_->isEnabled() &&
              !calibration_summary_->text().contains(QStringLiteral("30°")) &&
              !quick_state_->text().contains(QStringLiteral("1/2")));
        check("unified_ranging_is_visible_without_opening_advanced_editor",
              findChild<QGroupBox*>(QStringLiteral("fireControlGroup"))->isVisible() &&
              !calibration_group_->isVisible() && !fire_control_reset_->isEnabled());
        check("ranging_hint_preserves_angular_and_arc_direction_units", fire_control_summary_->text().contains(
              wardogs::i18n::text(QStringLiteral("\nПравее / левее — градусы азимута. Дальше / ближе — MIL: настильная + / −, навесная − / +."))));
        settings_.ghost_reticle.preferred_arc = wardogs::Arc::low;
        const auto before_busy_toggle = input_epoch_;
        busy_ = true;
        toggle_ghost_arc();
        check("SPH2_arc_switch_cannot_invalidate_running_capture",
              busy_ && input_epoch_ == before_busy_toggle && effective_vehicle_arc() == wardogs::Arc::low);
        busy_ = false;
        toggle_ghost_arc();
        OcrMessage initial_high_context;
        capture_impact_context(initial_high_context);
        check("SPH2_F4_and_first_optional_impact_use_displayed_high_guidance",
              effective_vehicle_arc() == wardogs::Arc::high && initial_high_context.impact_firing &&
              initial_high_context.impact_firing->arc == wardogs::Arc::high &&
              initial_high_context.impact_firing->bearing_deg == wardogs::displayed_firing_command(*high_result_).bearing_deg &&
              initial_high_context.impact_firing->mil == wardogs::displayed_firing_command(*high_result_).mil &&
              initial_high_context.impact_computed &&
              initial_high_context.impact_computed->mil == high_result_->mil &&
              initial_high_context.impact_computed->bearing_deg == high_result_->bearing_deg &&
              !initial_high_context.impact_observation_id.empty() && !initial_high_context.impact_command_id.empty() &&
              high_solution_->selected() && !low_solution_->selected() && !continuous_calibration_);
        const auto first_raw_high = *high_result_;
        const auto first_raw_low = *low_result_;
        const auto first_history = history_;
        initial_high_context.success = true;
        initial_high_context.action = OcrAction::calibration_impact;
        initial_high_context.input_epoch = input_epoch_;
        initial_high_context.calibration_epoch = calibration_epoch_;
        initial_high_context.point = impact_for(*initial_high_context.impact_firing, 1.0, -10.0);
        initial_high_context.text = wardogs::format_point(initial_high_context.point);
        initial_high_context.assessment = wardogs::assess_ocr_result({initial_high_context.text, 0.99F, 0.99F});
        finish_ocr(initial_high_context);
        check("SPH2_first_optional_impact_creates_local_correction_immediately",
              observation_count() == 1 && high_result_ &&
              std::abs(std::remainder(high_result_->bearing_deg - first_raw_high.bearing_deg, 360.0) - 1.0) < 1e-6 &&
              std::abs(high_result_->mil - first_raw_high.mil + 10.0) < 1e-6);
        const auto first_shown_high = wardogs::displayed_firing_command(first_raw_high);
        const auto corrected_shown_high = wardogs::displayed_firing_command(*high_result_);
        check("ranging_summary_uses_the_change_in_displayed_settings",
              std::abs(active_aim_offsets_[1].first - std::remainder(
                  corrected_shown_high.bearing_deg - first_shown_high.bearing_deg, 360.0)) < 1e-9 &&
              active_aim_offsets_[1].second == corrected_shown_high.mil - first_shown_high.mil);
        check("SPH2_first_optional_impact_preserves_target_history_and_other_arc",
              target_ == initial_high_context.impact_firing->target && history_ == first_history &&
              low_result_ && low_result_->bearing_deg == first_raw_low.bearing_deg &&
              low_result_->mil == first_raw_low.mil && !ocr_hold_);
        const auto unified_context = planning_context();
        check("planning_and_ranging_share_the_exact_corrected_active_command",
              unified_context.active_arc == wardogs::Arc::high && unified_context.active_solution &&
              unified_context.active_solution->bearing_deg == high_result_->bearing_deg &&
              unified_context.active_solution->mil == high_result_->mil && last_impact_feedback_ &&
              last_impact_feedback_->target == *target_ && fire_control_reset_->isEnabled());
        check("automatic_analysis_keeps_altI_out_of_flight_timing_and_does_not_switch_arc",
              automatic_analysis_ && automatic_analysis_->target == *target_ &&
              automatic_analysis_->arcs[1] && !automatic_analysis_->arcs[1]->flight_time &&
              effective_vehicle_arc() == wardogs::Arc::high);
        check("SPH2_optional_impact_never_claims_a_global_platform_calibration",
              continuous_calibration_->global_calibration().rotation == wardogs::identity_rotation() &&
              continuous_calibration_->global_rotation_adjustment_deg() == 0.0 &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("Поправка учтена"))) &&
              !status_->text().contains(wardogs::i18n::text(QStringLiteral("Пристрелка готова"))));
        copy_solution();
        const auto copied_fields = QApplication::clipboard()->text().split(QStringLiteral(" | "));
        check("clipboard_primary_value_matches_selected_corrected_card",
              copied_fields.size() >= 7 && copied_fields[4] == high_solution_->bearing_text() &&
              copied_fields[6].contains(high_solution_->mil_text()) &&
              high_solution_->bearing_text() != qtext(wardogs::format_bearing(first_raw_high.bearing_deg)));
        OcrMessage repeated_same_target;
        capture_impact_context(repeated_same_target);
        const bool same_target_recorded = record_continuous_impact(
            impact_for(*repeated_same_target.impact_firing, 1.0, -10.0), QStringLiteral("test"),
            *repeated_same_target.impact_firing);
        check("SPH2_second_impact_on_the_same_target_needs_no_orthogonal_shot",
              same_target_recorded && observation_count() == 2 && target_ == repeated_same_target.impact_firing->target &&
              std::abs(std::remainder(high_result_->bearing_deg - first_raw_high.bearing_deg, 360.0) - 1.0) < 1e-6 &&
              std::abs(high_result_->mil - first_raw_high.mil + 10.0) < 1e-6);
        {
            const auto preserved_base = base_;
            const auto preserved_target = target_;
            const auto preserved_history = history_;
            const auto preserved_calibration_epoch = calibration_epoch_;
            const auto preserved_count = observation_count();
            const auto preserved_command = wardogs::displayed_firing_command(*high_result_);
            enter_pinned_mode();
            const auto preserved_card_rect = pinned_window_->geometry();
            const bool preserved_lock = pinned_window_->is_locked();
            OcrMessage late_impact;
            capture_impact_context(late_impact);
            late_impact.input_epoch = input_epoch_;
            late_impact.calibration_epoch = calibration_epoch_;
            late_impact.success = true;
            late_impact.point = impact_for(*late_impact.impact_firing, 0.5, -5.0);
            late_impact.confirmed = true;
            pending_ocr_ = late_impact;
            queued_map_job_.emplace();
            frozen_map_job_.emplace();
            map_retry_event_ = wardogs::MiddleMouseEvent{};
            map_request_context_ = late_impact;
            mouse_timer_->start(10000);
            busy_ = true;
            ocr_hold_ = true;
            clear_result(QStringLiteral("CI pending capture"));
            click("pauseCaptureButton");
            check("pause_cancels_pending_capture_and_preserves_accepted_model_target_and_card",
                application_paused_ && !busy_ && !pending_ocr_ && !queued_map_job_ && !frozen_map_job_ && !map_retry_event_ &&
                !map_request_context_ && !mouse_timer_->isActive() && !ocr_hold_ &&
                !hud_context_ && !hud_reading_ && !hud_freshness_timer_->isActive() &&
                observed_shots_.outstanding_shots() == 0 &&
                base_ == preserved_base && target_ == preserved_target && history_ == preserved_history &&
                calibration_epoch_ == preserved_calibration_epoch && observation_count() == preserved_count &&
                pinned_window_->geometry().topLeft() == preserved_card_rect.topLeft() &&
                pinned_window_->width() == preserved_card_rect.width() && pinned_window_->is_locked() == preserved_lock &&
                pinned_window_->isVisible() && high_result_ &&
                wardogs::displayed_firing_command(*high_result_).mil == preserved_command.mil &&
                wardogs::displayed_firing_command(*high_result_).bearing_deg == preserved_command.bearing_deg &&
                pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedWorkflowStatus"))->text().contains(
                    wardogs::i18n::text(QStringLiteral("Захват на паузе"))));
            const auto paused_epoch = input_epoch_;
            for (std::size_t action = 0; action < 6; ++action) handle_hotkey(action);
            begin_region_setup(); begin_quick_target(); start_ocr(OcrAction::base);
            start_map_ocr(wardogs::MiddleMouseEvent{});
            QMetaObject::invokeMethod(mouse_timer_, "timeout", Qt::DirectConnection);
            finish_ocr(late_impact);
            check("pause_blocks_hotkeys_buttons_mouse_timer_and_late_impact",
                application_paused_ && !busy_ && !selecting_ && input_epoch_ == paused_epoch &&
                !pending_ocr_ && !map_retry_event_ && !queued_map_job_ && observation_count() == preserved_count &&
                target_ == preserved_target && base_ == preserved_base);
            handle_hotkey(8);
            busy_ = true; // Simulate a later worker while the old completion is delivered.
            finish_ocr(late_impact);
            check("resume_does_not_capture_and_pre_pause_completion_cannot_clear_newer_busy_state",
                !application_paused_ && busy_ && !pending_ocr_ && !map_retry_event_ && !queued_map_job_ &&
                input_epoch_ == paused_epoch && observation_count() == preserved_count && target_ == preserved_target);
            busy_ = false;
            auto* mini_pause = pinned_window_->findChild<QToolButton*>(QStringLiteral("pinnedPauseButton"));
            mini_pause->click();
            check("mini_pause_button_shares_main_pause_state_and_keeps_recovery_available",
                application_paused_ && mini_pause->property("paused").toBool() &&
                !mini_pause->icon().isNull() && mini_pause->isEnabled() &&
                mini_pause->accessibleName().contains(qtext(pause_hotkey_.display)) &&
                pause_button_->text() == wardogs::i18n::text(QStringLiteral("Возобновить")));
            handle_hotkey(8);
            check("pause_defaults_to_active_and_resumes_without_a_new_capture",
                !application_paused_ && !busy_ && !pending_ocr_ && !mouse_timer_->isActive() &&
                observation_count() == preserved_count && target_ == preserved_target);
            exit_pinned_mode();
        }
        {
            // Native Win32 registrations belong solely to this isolated CI
            // process. No SendInput or game/global keyboard events are used.
            const auto pause_test_settings = settings_;
            const auto pause_test_shortcut = pause_hotkey_;
            const std::array occupied_pause_chords{
                wardogs::parse_hotkey(L"Ctrl+Alt+P"), wardogs::parse_hotkey(L"Ctrl+Alt+Shift+P")};
            check("pause_shortcut_does_not_duplicate_user_capture_chords",
                available_pause_hotkey(occupied_pause_chords, wardogs::parse_hotkey(L"Ctrl+Alt+P")).display == L"Ctrl+Alt+F9");
            const std::array fields{&settings_.region_hotkey, &settings_.base_hotkey,
                &settings_.target_hotkey, &settings_.quick_target_hotkey,
                &settings_.impact_hotkey, &settings_.ghost_arc_hotkey,
                &settings_.pinned_card.unlock_hotkey, &settings_.exit_game_mode_hotkey};
            for (std::size_t index = 0; index < fields.size(); ++index)
                *fields[index] = L"Ctrl+Alt+Shift+F" + std::to_wstring(13 + index);
            settings_.middle_mouse_enabled = false;
            settings_.game_integration_enabled = true;
            settings_.game_helpers.build.enabled = settings_.game_helpers.team.enabled = true;
            settings_.game_helpers.build.hotkey = L"Ctrl+Alt+Shift+F22";
            settings_.game_helpers.team.hotkey = L"Ctrl+Alt+Shift+F23";
            pause_hotkey_ = wardogs::parse_hotkey(L"Ctrl+Alt+Shift+F21");
            std::atomic_bool helper_foreground{true};
            const wardogs::GameHelperPlatform helper_platform{
                [&] { return helper_foreground.load(); }, [](bool) { return true; }, [] { return true; }};
            diagnostic_ = false;
            try {
                register_hotkeys(settings_, false);
                game_helper_.start(wardogs::GameHelperMode::build, settings_.game_helpers, helper_platform);
                const auto previous_listener_epoch = hotkey_listener_epoch_.load();
                handle_hotkey(8);
                dispatch_registered_hotkey(8, previous_listener_epoch);
                check("native_pause_ignores_an_old_queued_resume_callback", application_paused_);
                bool captures_released = true;
                bool controls_retained = true;
                for (std::size_t index = 0; index < fields.size(); ++index) {
                    const auto key = wardogs::parse_hotkey(*fields[index]);
                    const int probe = 0x6000 + static_cast<int>(index);
                    const bool reserved = RegisterHotKey(nullptr, probe, key.modifiers, key.virtual_key) != FALSE;
                    const DWORD error = reserved ? ERROR_SUCCESS : GetLastError();
                    if (reserved) UnregisterHotKey(nullptr, probe);
                    if (index < 6) captures_released = captures_released && reserved;
                    else controls_retained = controls_retained && !reserved && error == ERROR_HOTKEY_ALREADY_REGISTERED;
                }
                const bool pause_reserved = RegisterHotKey(nullptr, 0x6010,
                    pause_hotkey_.modifiers, pause_hotkey_.virtual_key) != FALSE;
                const DWORD pause_error = pause_reserved ? ERROR_SUCCESS : GetLastError();
                if (pause_reserved) UnregisterHotKey(nullptr, 0x6010);
                check("native_pause_releases_capture_chords_to_windows_and_retains_unlock_return_resume",
                    application_paused_ && hotkey_listener_.active() && !mouse_listener_.active() &&
                    captures_released && controls_retained && !pause_reserved && pause_error == ERROR_HOTKEY_ALREADY_REGISTERED);
                bool helper_keys_retained = true;
                int helper_probe = 0x6014;
                for (const auto& text : {settings_.game_helpers.build.hotkey, settings_.game_helpers.team.hotkey}) {
                    const auto key = wardogs::parse_hotkey(text);
                    const bool reserved = RegisterHotKey(nullptr, helper_probe, key.modifiers, key.virtual_key) != FALSE;
                    const DWORD error = reserved ? ERROR_SUCCESS : GetLastError();
                    if (reserved) UnregisterHotKey(nullptr, helper_probe);
                    helper_keys_retained = helper_keys_retained && !reserved && error == ERROR_HOTKEY_ALREADY_REGISTERED;
                    ++helper_probe;
                }
                check("native_capture_pause_preserves_build_worker_and_both_helper_shortcuts",
                    application_paused_ && helper_keys_retained && game_helper_.running() &&
                    game_helper_.mode() == wardogs::GameHelperMode::build);
                handle_hotkey(8);
                check("native_capture_resume_preserves_the_running_helper",
                    !application_paused_ && game_helper_.running() &&
                    game_helper_.mode() == wardogs::GameHelperMode::build);
                const auto resumed_epoch = input_epoch_;
                dispatch_registered_hotkey(4, previous_listener_epoch);
                check("native_resume_rejects_stale_capture_notifications_without_starting_ocr",
                    !application_paused_ && !busy_ && !selecting_ && input_epoch_ == resumed_epoch);
                game_helper_.start(wardogs::GameHelperMode::team, settings_.game_helpers, helper_platform);
                handle_hotkey(8);
                check("native_capture_pause_preserves_team_worker",
                    application_paused_ && game_helper_.running() &&
                    game_helper_.mode() == wardogs::GameHelperMode::team);
                toggle_game_helper(wardogs::GameHelperMode::team, nullptr);
                check("native_paused_helper_can_still_be_stopped",
                    application_paused_ && !game_helper_.running());
                game_helper_.start(wardogs::GameHelperMode::team, settings_.game_helpers, helper_platform);
                helper_foreground = false;
                for (int attempt = 0; game_helper_.running() && attempt < 100; ++attempt) Sleep(2);
                check("native_paused_helper_still_stops_on_game_focus_loss",
                    application_paused_ && !game_helper_.running() &&
                    game_helper_.stop_reason() == wardogs::GameHelperStopReason::focus_lost);
                handle_hotkey(8);
                settings_.game_integration_enabled = false;
                register_hotkeys(settings_, false);
                handle_hotkey(8);
                handle_hotkey(8);
                check("native_pause_shortcut_can_resume_even_in_manual_only_mode",
                    !application_paused_ && hotkey_listener_.active() && !mouse_listener_.active() && !busy_);
                {
                    unregister_hotkeys();
                    settings_.game_integration_enabled = true;
                    const auto helper_key = wardogs::parse_hotkey(settings_.game_helpers.build.hotkey);
                    struct HelperHotkeyReservation {
                        bool owned;
                        ~HelperHotkeyReservation() { if (owned) UnregisterHotKey(nullptr, 0x6016); }
                    } occupied{RegisterHotKey(nullptr, 0x6016,
                        helper_key.modifiers, helper_key.virtual_key) != FALSE};
                    if (!occupied.owned) throw std::runtime_error("CI occupied-helper reservation unavailable");
                    helper_foreground = true;
                    game_helper_.start(wardogs::GameHelperMode::team, settings_.game_helpers, helper_platform);
                    const auto preserved_target = target_;
                    handle_hotkey(8);
                    check("native_paused_registration_failure_stops_helper_before_resume_only_recovery",
                        application_paused_ && !game_helper_.running() && hotkey_listener_.active() &&
                        !mouse_listener_.active() && target_ == preserved_target && !busy_ &&
                        status_->text().contains(qtext(pause_hotkey_.display)));
                    UnregisterHotKey(nullptr, 0x6016);
                    occupied.owned = false;
                    dispatch_registered_hotkey(8, hotkey_listener_epoch_.load());
                    check("native_helper_registration_recovery_does_not_restart_stopped_input",
                        !application_paused_ && !game_helper_.running() && hotkey_listener_.active() &&
                        target_ == preserved_target && !busy_);
                }
                {
                    // Reproduce an external reservation appearing while the
                    // full set is released. The paused registration fallback
                    // must not steal a released capture chord, nor lose resume.
                    unregister_hotkeys();
                    settings_.game_integration_enabled = true;
                    settings_.base_hotkey = L"Ctrl+Alt+Q";
                    settings_.pinned_card.unlock_hotkey = L"Alt+Q";
                    const auto occupied_unlock = wardogs::parse_hotkey(L"Alt+Q");
                    struct OwnedHotkeyProbe {
                        int id;
                        bool owned;
                        ~OwnedHotkeyProbe() { if (owned) UnregisterHotKey(nullptr, id); }
                    } occupied{0x6011, RegisterHotKey(nullptr, 0x6011,
                        occupied_unlock.modifiers, occupied_unlock.virtual_key) != FALSE};
                    if (!occupied.owned) throw std::runtime_error("CI occupied-unlock reservation unavailable");
                    const auto preserved_target = target_;
                    handle_hotkey(8);
                    const bool resume_reserved = RegisterHotKey(nullptr, 0x6012,
                        pause_hotkey_.modifiers, pause_hotkey_.virtual_key) != FALSE;
                    const DWORD resume_error = resume_reserved ? ERROR_SUCCESS : GetLastError();
                    if (resume_reserved) UnregisterHotKey(nullptr, 0x6012);
                    const auto released_capture = wardogs::parse_hotkey(settings_.base_hotkey);
                    const bool capture_free = RegisterHotKey(nullptr, 0x6013,
                        released_capture.modifiers, released_capture.virtual_key) != FALSE;
                    if (capture_free) UnregisterHotKey(nullptr, 0x6013);
                    check("native_occupied_unlock_cannot_steal_capture_or_remove_independent_resume",
                        application_paused_ && hotkey_listener_.active() && !mouse_listener_.active() &&
                        !resume_reserved && resume_error == ERROR_HOTKEY_ALREADY_REGISTERED && capture_free &&
                        target_ == preserved_target && !busy_ &&
                        status_->text().contains(qtext(pause_hotkey_.display)));
                    dispatch_registered_hotkey(8, hotkey_listener_epoch_.load());
                    const auto effective_unlock = wardogs::parse_hotkey(settings_.pinned_card.unlock_hotkey);
                    check("native_independent_resume_recovers_full_set_around_the_still_occupied_unlock",
                        !application_paused_ && hotkey_listener_.active() && vehicle_mode_ &&
                        !settings_.middle_mouse_enabled && !mouse_listener_.active() && !busy_ &&
                        target_ == preserved_target && effective_unlock.virtual_key == 'Q' &&
                        (effective_unlock.modifiers & (MOD_CONTROL | MOD_ALT | MOD_SHIFT)) == (MOD_ALT | MOD_SHIFT));
                    settings_.middle_mouse_enabled = true;
                    register_mouse_trigger(settings_);
                    check("native_resume_middle_button_reenables_coordinate_listener_without_sight_observation",
                        !application_paused_ && hotkey_listener_.active() && mouse_listener_.active() &&
                        target_ == preserved_target && !hud_context_ && !hud_reading_ && !hud_busy_);
                }
            } catch (const std::exception& error) {
                set_status(QString::fromUtf8(error.what()), true);
                check("native_pause_registration_contract", false);
            }
            unregister_hotkeys();
            mouse_listener_.stop();
            application_paused_ = false;
            diagnostic_ = true;
            settings_ = pause_test_settings;
            pause_hotkey_ = pause_test_shortcut;
            update_action_labels();
            update_readiness();
        }
        bool every_direction_capture_allowed = true;
        bool unrelated_targets_unchanged = true;
        bool unrelated_targets_have_no_correction_prompt = true;
        for (const auto point : std::array{wardogs::Point{92, 90.6}, wardogs::Point{70, 92}, wardogs::Point{68, 70}}) {
            target_input_->setText(qtext(wardogs::format_point(point))); manual_target();
            OcrMessage any_direction;
            try { capture_impact_context(any_direction); }
            catch (const std::exception&) { every_direction_capture_allowed = false; }
            every_direction_capture_allowed = every_direction_capture_allowed && any_direction.impact_firing &&
                any_direction.impact_firing->target == point;
            const auto raw = wardogs::corrected_solution(base_, point, {wardogs::identity_rotation(), 0.0}, wardogs::Arc::high);
            unrelated_targets_unchanged = unrelated_targets_unchanged && high_result_ &&
                high_result_->mil == raw.mil && high_result_->bearing_deg == raw.bearing_deg;
            unrelated_targets_have_no_correction_prompt = unrelated_targets_have_no_correction_prompt &&
                !fire_control_summary_->text().contains(wardogs::i18n::text(QStringLiteral("\nПоправка предварительная: нужна серия согласованных попаданий."))) &&
                !fire_control_summary_->text().contains(wardogs::i18n::text(QStringLiteral("\nПоправка уточнена по серии попаданий.")));
        }
        check("SPH2_optional_capture_allows_near_direction_perpendicular_and_opposite_targets", every_direction_capture_allowed);
        check("SPH2_unrelated_targets_do_not_request_a_correction_series", unrelated_targets_have_no_correction_prompt);
        check("SPH2_local_history_never_changes_distant_targets_or_global_rotation", unrelated_targets_unchanged &&
              observation_count() == 2 && continuous_calibration_->global_calibration().rotation == wardogs::identity_rotation());
        check("SPH2_unrelated_current_target_does_not_claim_an_active_local_correction",
              vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("Табличный расчёт"))) &&
              !vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("Локальная поправка"))));
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        OcrMessage before_F4;
        capture_impact_context(before_F4);
        before_F4.success = true; before_F4.action = OcrAction::calibration_impact;
        before_F4.point = *target_; before_F4.text = wardogs::format_point(*target_);
        before_F4.assessment = wardogs::assess_ocr_result({before_F4.text, 0.99F, 0.99F});
        before_F4.input_epoch = input_epoch_; before_F4.calibration_epoch = calibration_epoch_;
        continuous_impact_->setText(QStringLiteral("92 90"));
        toggle_ghost_arc();
        finish_ocr(before_F4);
        check("SPH2_F4_discards_stale_optional_impact_without_changing_history",
              observation_count() == 2 && effective_vehicle_arc() == wardogs::Arc::low && !pending_ocr_ &&
              continuous_impact_->text().isEmpty());
        check("SPH2_changing_to_other_arc_keeps_its_raw_guidance",
              low_result_->mil == first_raw_low.mil && low_result_->bearing_deg == first_raw_low.bearing_deg);
        clear_continuous_calibration();
        check("SPH2_clearing_optional_corrections_restores_raw_guidance_without_new_setup",
              !continuous_calibration_ && target_ && base_set_ && low_result_ && high_result_ &&
              high_result_->mil == first_raw_high.mil && !ocr_hold_ && copy_button_->isEnabled());
        target_input_->setText(QStringLiteral("80 89")); manual_target();
        OcrMessage high_only_context;
        capture_impact_context(high_only_context);
        check("SPH2_high_only_fallback_matches_optional_impact", !low_result_ && high_result_ &&
              effective_vehicle_arc() == wardogs::Arc::high && high_only_context.impact_firing &&
              high_only_context.impact_firing->arc == wardogs::Arc::high && !continuous_calibration_);
        {
            const auto target_before_numeric_rejection = *target_;
            auto terrain_before_numeric_rejection = std::move(terrain_);
            const auto terrain_map_before_numeric_rejection = terrain_map_;
            terrain_map_.reset();
            reset_continuous_calibration();
            accept_manual_target({base_.x, base_.y + 8.0});
            OcrMessage first_high_only; capture_impact_context(first_high_only);
            const bool first_high_only_recorded = record_continuous_impact(
                {base_.x, base_.y + 8.4}, QStringLiteral("test"), *first_high_only.impact_firing);
            const auto supported_high = *high_result_;
            const auto supported_count = observation_count();
            const auto supported_history = history_;
            const auto supported_input_epoch = input_epoch_, supported_calibration_epoch = calibration_epoch_;
            OcrMessage unsupported_high; unsupported_high.action = OcrAction::calibration_impact;
            capture_impact_context(unsupported_high);
            unsupported_high.success = true; unsupported_high.point = {base_.x, base_.y + 9.5};
            unsupported_high.text = wardogs::format_point(unsupported_high.point);
            unsupported_high.assessment = wardogs::assess_ocr_result({unsupported_high.text, 0.99F, 0.99F});
            ocr_hold_ = true; clear_result(QStringLiteral("test high-only numeric rejection pending"));
            const auto commands_before_numeric_rejection = command_sequence_;
            finish_ocr(unsupported_high);
            const auto proposed_mil = QRegularExpression(QStringLiteral("([0-9]+\\.[0-9]+) MIL"))
                .match(status_->text());
            check("SPH2_one_available_arc_restoration_preserves_numeric_rejection_and_supported_guidance",
                  first_high_only_recorded && !low_result_ && high_result_ && !pending_ocr_ && !ocr_hold_ &&
                  high_result_->mil == supported_high.mil && high_result_->bearing_deg == supported_high.bearing_deg &&
                  observation_count() == supported_count && history_ == supported_history &&
                  input_epoch_ == supported_input_epoch && calibration_epoch_ == supported_calibration_epoch &&
                  command_sequence_ == commands_before_numeric_rejection + 1 && copy_button_->isEnabled() &&
                  failure_state_ && status_->property("error").toBool() && proposed_mil.hasMatch() &&
                  proposed_mil.captured(1).toDouble() > wardogs::sph2_mil_bounds(wardogs::Arc::high).second &&
                  status_->text().contains(QStringLiteral("1400")) && status_->text().contains(
                      wardogs::i18n::text(QStringLiteral("Поправка не применена: "))));
            reset_continuous_calibration();
            terrain_ = std::move(terrain_before_numeric_rejection);
            terrain_map_ = terrain_map_before_numeric_rejection;
            accept_manual_target(target_before_numeric_rejection);
        }
        {
            const auto saved_target = *target_;
            auto saved_terrain = std::move(terrain_);
            const auto saved_terrain_map = terrain_map_;
            const auto saved_preferred_arc = settings_.ghost_reticle.preferred_arc;
            terrain_map_.reset();
            settings_.ghost_reticle.preferred_arc = wardogs::Arc::high;
            reset_continuous_calibration();
            const auto polar = [this](double range, double bearing) {
                const auto angle = bearing * std::numbers::pi / 180.0;
                return wardogs::Point{base_.x + std::sin(angle) * range / 100.0,
                                      base_.y + std::cos(angle) * range / 100.0};
            };
            const std::array training_targets{polar(1800, 350), polar(2000, 0), polar(2200, 10)};
            const auto fresh_target = polar(2100, 5);
            const auto raw = wardogs::corrected_solution(base_, fresh_target,
                {wardogs::identity_rotation(), 0.0}, wardogs::Arc::high);
            const auto train = [&] {
                bool recorded = true;
                for (auto point : training_targets) {
                    accept_manual_target(point);
                    OcrMessage context; capture_impact_context(context);
                    recorded = recorded && record_continuous_impact(
                        impact_for(*context.impact_firing, 2.0, 0.0), QStringLiteral("test"),
                        *context.impact_firing);
                }
                accept_manual_target(fresh_target);
                return recorded;
            };
            check("SPH2_production_main_predicts_a_new_target_before_its_first_AltI",
                train() && observation_count() == 3 && high_result_ &&
                continuous_calibration_->assess(fresh_target, wardogs::Arc::high).bearing_prediction_applied &&
                std::abs(std::remainder(high_result_->bearing_deg - raw.bearing_deg, 360.0) - 2.0) < 0.1 &&
                high_result_->mil == raw.mil && fire_control_compact_->text().contains(
                    wardogs::i18n::text(QStringLiteral("Азимут: прогноз по %1 целям · предварительно")).arg(3)));
            check("SPH2_predicted_command_is_explicit_in_main_and_mini_card",
                vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("Прогноз азимута: "))) &&
                pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedContextCaption"))->text().contains(
                    wardogs::i18n::text(QStringLiteral(" · прогноз азимута"))));
            const auto saved_history = history_;
            toggle_application_pause();
            check("SPH2_pause_withdraws_transfer_and_rebuilds_visible_command_preserving_history",
                application_paused_ && observation_count() == 3 && history_ == saved_history &&
                target_ == fresh_target && high_result_->bearing_deg == raw.bearing_deg &&
                !continuous_calibration_->assess(fresh_target, wardogs::Arc::high).bearing_prediction_applied);
            toggle_application_pause();
            check("SPH2_resume_does_not_resurrect_pre_pause_bearing_prediction",
                !application_paused_ && high_result_->bearing_deg == raw.bearing_deg);
            check("SPH2_prediction_can_relearn_from_fresh_independent_targets", train() &&
                continuous_calibration_->assess(fresh_target, wardogs::Arc::high).bearing_prediction_applied);
            toggle_ghost_arc(); toggle_ghost_arc();
            check("SPH2_arc_change_withdraws_transfer_and_rebuilds_cached_values",
                observation_count() == 6 && high_result_->bearing_deg == raw.bearing_deg &&
                !continuous_calibration_->assess(fresh_target, wardogs::Arc::high).bearing_prediction_applied);
            reset_continuous_calibration();
            bool range_training_recorded = true;
            for (auto point : training_targets) {
                accept_manual_target(point);
                OcrMessage context; capture_impact_context(context);
                range_training_recorded = range_training_recorded && record_continuous_impact(
                    impact_for(*context.impact_firing, 0.0, 12.0), QStringLiteral("test"),
                    *context.impact_firing);
            }
            accept_manual_target(fresh_target);
            const auto range_assessment = continuous_calibration_->assess(fresh_target, wardogs::Arc::high);
            check("SPH2_normal_AltI_learns_MIL_for_a_supported_new_target_without_HUD_or_extra_actions",
                range_training_recorded && observation_count() == 3 && range_assessment.range_prediction_applied &&
                wardogs::displayed_firing_command(*high_result_).mil == std::round(raw.mil + 12.0) &&
                !hud_context_ && !hud_reading_ && !hud_busy_ &&
                fire_control_compact_->text().contains(
                    wardogs::i18n::text(QStringLiteral("MIL: прогноз по %1 целям · предварительно")).arg(3)) &&
                vehicle_note_->text().contains(wardogs::i18n::text(QStringLiteral("Прогноз MIL: %1 · предварительно\n")).arg(
                    wardogs::i18n::text(QStringLiteral("Навесная")).toLower())) &&
                pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedContextCaption"))->text().contains(
                    wardogs::i18n::text(QStringLiteral(" · прогноз MIL · предварительно"))));
            const auto range_station = accuracy_station_id_;
            // Render only our synthetic diagnostic widget, never game pixels.
            pinned_window_->ensurePolished();
            if (pinned_window_->layout()) pinned_window_->layout()->activate();
            const auto range_preview = wardogs::active_log_path().parent_path() /
                (settings_.language == wardogs::UiLanguage::english
                    ? L"range-learning-en.png" : L"range-learning-ru.png");
            check("SPH2_provisional_range_card_renders_without_HUD_capture",
                pinned_window_->grab().save(QString::fromStdWString(range_preview.wstring())));
            toggle_application_pause();
            check("SPH2_pause_changes_station_and_withdraws_MIL_prediction_but_preserves_local_history",
                application_paused_ && accuracy_station_id_ != range_station && observation_count() == 3 &&
                !continuous_calibration_->assess(fresh_target, wardogs::Arc::high).range_prediction_applied &&
                high_result_->mil == raw.mil);
            toggle_application_pause();
            check("SPH2_resume_does_not_restore_archived_or_pre_pause_MIL_predictions",
                !application_paused_ && high_result_->mil == raw.mil &&
                !continuous_calibration_->assess(fresh_target, wardogs::Arc::high).range_prediction_applied);
            reset_continuous_calibration();
            terrain_ = std::move(saved_terrain);
            terrain_map_ = saved_terrain_map;
            settings_.ghost_reticle.preferred_arc = saved_preferred_arc;
            accept_manual_target(saved_target);
        }
        target_input_->setText(QStringLiteral("80 81")); manual_target();
        start_ocr(OcrAction::calibration_impact);
        check("SPH2_no_solution_rejects_optional_impact_without_capture", !busy_ && !selecting_ && !continuous_calibration_);
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        ocr_hold_ = true;
        bool held_impact_rejected = false;
        try { OcrMessage held; capture_impact_context(held); }
        catch (const std::invalid_argument&) { held_impact_rejected = true; }
        check("SPH2_hidden_guidance_rejects_optional_impact", held_impact_rejected && !continuous_calibration_);
        ocr_hold_ = false; show_result(*target_);
        const auto target_before_failed_impact = target_;
        const auto history_before_failed_impact = history_;
        const auto calibration_before_failed_impact = calibration_epoch_;
        OcrMessage failed_impact;
        failed_impact.action = OcrAction::calibration_impact;
        capture_impact_context(failed_impact);
        failed_impact.input_epoch = input_epoch_;
        failed_impact.calibration_epoch = calibration_epoch_;
        failed_impact.error = QStringLiteral("test impact coordinate was not read");
        ocr_hold_ = true;
        clear_result(QStringLiteral("test impact capture pending"));
        finish_ocr(failed_impact);
        OcrMessage repeated_impact;
        bool failed_impact_can_repeat = true;
        try { capture_impact_context(repeated_impact); }
        catch (const std::exception&) { failed_impact_can_repeat = false; }
        check("SPH2_failed_impact_restores_guidance_and_allows_repeat_without_changing_state",
              failed_impact_can_repeat && !ocr_hold_ && low_result_ && high_result_ &&
              copy_button_->isEnabled() && target_ == target_before_failed_impact &&
              history_ == history_before_failed_impact && !continuous_calibration_ &&
              calibration_epoch_ == calibration_before_failed_impact);
        const wardogs::CaptureRegion missing_monitor{L"WARDOGS_TEST_MISSING_MONITOR", {0, 0, 100, 50}, {1000, 700}};
        start_ocr(missing_monitor, OcrAction::calibration_impact);
        check("SPH2_early_custom_impact_capture_failure_restores_existing_guidance",
              !busy_ && !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ &&
              target_ == target_before_failed_impact && history_ == history_before_failed_impact &&
              !continuous_calibration_ && calibration_epoch_ == calibration_before_failed_impact);
        auto failed_target = failed_impact;
        failed_target.action = OcrAction::target; failed_target.input_epoch = input_epoch_;
        finish_ocr(failed_target);
        check("SPH2_failed_target_keeps_guidance_hidden", ocr_hold_ && !low_result_ && !high_result_ &&
              !copy_button_->isEnabled() && target_ == target_before_failed_impact);
        auto stale_failed_impact = failed_impact;
        advance_input_epoch();
        check("SPH2_stale_failed_impact_cannot_restore_hidden_guidance",
              !restore_failed_impact_guidance(stale_failed_impact) && ocr_hold_ && !low_result_ && !high_result_);
        ocr_hold_ = false; show_result(*target_);
        ghost_window_->begin_adjustment(); ghost_window_->hide(); sync_ghost_solution();
        check("reticle_adjustment_restores_after_capture", ghost_window_->adjusting() && ghost_window_->isVisible());
        QKeyEvent cancel_adjustment(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(ghost_window_.get(), &cancel_adjustment);
        OcrMessage first_direct;
        capture_impact_context(first_direct);
        check("SPH2_first_impact_after_reset_always_has_frozen_firing_context", first_direct.impact_firing && !continuous_calibration_);
        const auto first_large_point = impact_for(*first_direct.impact_firing, 10.0, -100.0);
        const bool first_large_rejected = !record_continuous_impact(first_large_point, QStringLiteral("test"), *first_direct.impact_firing);
        check("SPH2_large_first_miss_does_not_publish_an_identity_or_partial_engine", first_large_rejected &&
              !continuous_calibration_ && low_result_ && high_result_ && !ocr_hold_ &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("Поправка не применена"))));
        continuous_impact_->clear(); record_manual_continuous_impact();
        check("SPH2_empty_manual_impact_does_not_create_correction_history", !continuous_calibration_ && low_result_ && high_result_);
        continuous_impact_->setText(qtext(wardogs::format_point(impact_for(*first_direct.impact_firing, 1.0, 10.0))));
        record_manual_continuous_impact();
        check("SPH2_first_manual_impact_is_optional_and_needs_no_prior_calibration", observation_count() == 1 && continuous_impact_->text().isEmpty());
        const bool conflicting_recorded = record_continuous_impact(
            impact_for(*first_direct.impact_firing, -2.9, -50.0), QStringLiteral("test"),
            *first_direct.impact_firing);
        check("SPH2_conflicting_optional_hits_explain_weakened_correction_without_extra_actions", conflicting_recorded &&
              observation_count() == 2 && low_result_ && high_result_ && !ocr_hold_ &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("Попадания расходятся; точность поправки ограничена"))));
        const auto prior_low = *low_result_; const auto prior_high = *high_result_;
        const auto prior_samples = observation_count(); const auto prior_history = history_;
        OcrMessage current_direct; capture_impact_context(current_direct);
        const bool large_rejected = !record_continuous_impact(impact_for(*current_direct.impact_firing, 10.0, -100.0),
                                                              QStringLiteral("test"), *current_direct.impact_firing);
        check("SPH2_rejected_large_miss_preserves_accepted_history_and_current_guidance", large_rejected &&
              observation_count() == prior_samples && history_ == prior_history && low_result_ && high_result_ &&
              low_result_->mil == prior_low.mil && high_result_->mil == prior_high.mil && !ocr_hold_);
        const auto epoch_before_busy_clear = calibration_epoch_;
        busy_ = true; ocr_hold_ = true; clear_result(QStringLiteral("test active coordinate read"));
        const auto arc_before_busy_switch = settings_.ghost_reticle.preferred_arc;
        const auto epoch_before_busy_switch = input_epoch_;
        toggle_ghost_arc();
        check("SPH2_arc_switch_preserves_pending_read", busy_ && ocr_hold_ &&
              input_epoch_ == epoch_before_busy_switch && calibration_epoch_ == epoch_before_busy_clear &&
              settings_.ghost_reticle.preferred_arc == arc_before_busy_switch);
        clear_continuous_calibration();
        check("SPH2_clear_during_active_read_preserves_history_and_does_not_restore_unaccepted_guidance",
              busy_ && ocr_hold_ && !low_result_ && !high_result_ && observation_count() == prior_samples &&
              calibration_epoch_ == epoch_before_busy_clear &&
              status_->text() == wardogs::i18n::text(QStringLiteral("Дождитесь окончания чтения координат перед сбросом поправок.")));
        busy_ = false; ocr_hold_ = false; show_result(*target_);
        const bool nonfinite_rejected = !record_continuous_impact({std::numeric_limits<double>::quiet_NaN(), 90},
                                                                 QStringLiteral("test"), *current_direct.impact_firing);
        check("SPH2_nonfinite_impact_preserves_existing_correction", nonfinite_rejected && observation_count() == prior_samples &&
              low_result_->mil == prior_low.mil && high_result_->mil == prior_high.mil);
        OcrMessage impact_review = current_direct;
        impact_review.success = true; impact_review.action = OcrAction::calibration_impact;
        impact_review.input_epoch = input_epoch_; impact_review.calibration_epoch = calibration_epoch_;
        impact_review.point = *target_; impact_review.text = L"x92.00 y90.00\nx70.00 y92.00";
        impact_review.assessment = wardogs::assess_ocr_result({impact_review.text, 0.99F, 0.98F});
        finish_ocr(impact_review);
        check("ambiguous_optional_impact_cannot_change_history", pending_ocr_ && observation_count() == prior_samples);
        const auto before_review_toggle = input_epoch_;
        const auto preferred_before_review = settings_.ghost_reticle.preferred_arc;
        toggle_ghost_arc();
        check("SPH2_arc_switch_preserves_pending_OCR_review",
              pending_ocr_ && ocr_hold_ && input_epoch_ == before_review_toggle &&
              pending_ocr_->input_epoch == input_epoch_ && settings_.ghost_reticle.preferred_arc == preferred_before_review);
        auto pending_failure = impact_review; pending_failure.success = false;
        check("SPH2_impact_failure_recovery_does_not_bypass_pending_review",
              !restore_failed_impact_guidance(pending_failure) && pending_ocr_ && ocr_hold_ &&
              !low_result_ && !high_result_ && observation_count() == prior_samples);
        {
            const auto review_before_retake = *pending_ocr_;
            OcrMessage recapture;
            const bool retake_prepared = replace_review_for_capture(OcrAction::calibration_impact, recapture);
            check("impact_retake_retains_frozen_shot_but_no_unconfirmed_coordinate_or_guidance",
                  retake_prepared && !pending_ocr_ && ocr_hold_ && !low_result_ && !high_result_ &&
                  !copy_button_->isEnabled() && recapture.input_epoch > review_before_retake.input_epoch &&
                  impact_snapshot_matches(recapture) && recapture.impact_command_id == review_before_retake.impact_command_id &&
                  recapture.impact_firing->bearing_deg == review_before_retake.impact_firing->bearing_deg &&
                  recapture.impact_firing->mil == review_before_retake.impact_firing->mil &&
                  !recapture.confirmed && !recapture.success && !recapture.assessment.selected && recapture.text.empty() &&
                  observation_count() == prior_samples && target_ == current_direct.impact_firing->target);
            auto retaken_ambiguous = recapture;
            retaken_ambiguous.success = true; retaken_ambiguous.point = *target_;
            retaken_ambiguous.text = impact_review.text; retaken_ambiguous.assessment = impact_review.assessment;
            finish_ocr(retaken_ambiguous);
            check("retaken_ambiguous_impact_cannot_apply_the_old_or_new_landing",
                  pending_ocr_ && ocr_hold_ && !low_result_ && !high_result_ && observation_count() == prior_samples);
            const auto region_before_impact_retake = region_;
            const auto automatic_before_impact_retake = settings_.automatic_chat_region;
            region_ = wardogs::CaptureRegion{L"WARDOGS_TEST_MISSING_MONITOR", {0, 0, 100, 50}, {1000, 700}};
            settings_.automatic_chat_region = false;
            start_ocr(OcrAction::calibration_impact);
            check("impact_hotkey_replaces_pending_review_and_failed_retake_restores_unchanged_shot",
                  !busy_ && !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ &&
                  observation_count() == prior_samples && history_ == prior_history &&
                  calibration_epoch_ == review_before_retake.calibration_epoch &&
                  low_result_->mil == prior_low.mil && high_result_->mil == prior_high.mil);
            finish_ocr(review_before_retake); confirm_ocr();
            check("replaced_impact_review_cannot_record_a_late_unconfirmed_landing",
                  !pending_ocr_ && !ocr_hold_ && observation_count() == prior_samples && low_result_ && high_result_);
            region_ = region_before_impact_retake;
            settings_.automatic_chat_region = automatic_before_impact_retake;
            impact_review.input_epoch = input_epoch_; impact_review.calibration_epoch = calibration_epoch_;
            finish_ocr(impact_review);
        }
        const auto commands_before_impact_acceptance = command_sequence_;
        ocr_candidates_->setCurrentText(QStringLiteral("92 90")); confirm_ocr();
        check("confirmed_optional_impact_uses_the_original_firing_snapshot", !pending_ocr_ &&
              !ocr_hold_ && observation_count() == prior_samples + 1 && target_ == current_direct.impact_firing->target);
        check("accepted_impact_publishes_each_corrected_arc_once_without_old_command_issuance",
              low_result_ && high_result_ && command_sequence_ == commands_before_impact_acceptance + 2);
        {
            const auto calibration_before_rejection = calibration_epoch_;
            const auto samples_before_rejection = observation_count();
            const auto low_before_rejection = *low_result_, high_before_rejection = *high_result_;
            OcrMessage rejected_capture;
            rejected_capture.action = OcrAction::calibration_impact;
            capture_impact_context(rejected_capture);
            rejected_capture.success = true;
            rejected_capture.point = impact_for(*rejected_capture.impact_firing, 10.0, -100.0);
            rejected_capture.text = wardogs::format_point(rejected_capture.point);
            rejected_capture.assessment = wardogs::assess_ocr_result({rejected_capture.text, 0.99F, 0.99F});
            ocr_hold_ = true; clear_result(QStringLiteral("test rejected impact capture pending"));
            const auto commands_before_rejection = command_sequence_;
            finish_ocr(rejected_capture);
            check("rejected_frozen_impact_restores_the_original_guidance_once_without_changing_calibration",
                  !ocr_hold_ && !pending_ocr_ && low_result_ && high_result_ &&
                  low_result_->mil == low_before_rejection.mil && high_result_->mil == high_before_rejection.mil &&
                  calibration_epoch_ == calibration_before_rejection && observation_count() == samples_before_rejection &&
                  command_sequence_ == commands_before_rejection + 2 && copy_button_->isEnabled());
        }
        impact_review.input_epoch = input_epoch_; impact_review.calibration_epoch = calibration_epoch_;
        finish_ocr(impact_review); clear_continuous_calibration(); confirm_ocr();
        check("clearing_optional_correction_discards_pending_impact_without_applying_it", !pending_ocr_ &&
              !continuous_calibration_ && !ocr_hold_ && low_result_ && high_result_ &&
              low_result_->mil == first_raw_low.mil);
        OcrMessage reset_stale; capture_impact_context(reset_stale);
        reset_stale.success = true; reset_stale.action = OcrAction::calibration_impact;
        reset_stale.point = *target_; reset_stale.text = wardogs::format_point(*target_);
        reset_stale.assessment = wardogs::assess_ocr_result({reset_stale.text, 0.99F, 0.99F});
        reset_stale.input_epoch = input_epoch_; reset_stale.calibration_epoch = calibration_epoch_;
        clear_continuous_calibration(); finish_ocr(reset_stale);
        check("SPH2_successful_impact_from_before_reset_cannot_recreate_correction", !continuous_calibration_ &&
              !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ && low_result_->mil == first_raw_low.mil);
        reset_stale.text = L"x92.00 y90.00\nx70.00 y92.00";
        reset_stale.assessment = wardogs::assess_ocr_result({reset_stale.text, 0.99F, 0.98F});
        finish_ocr(reset_stale);
        check("SPH2_ambiguous_impact_from_before_reset_cannot_open_a_new_review", !continuous_calibration_ &&
              !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ && low_result_->mil == first_raw_low.mil);
        reset_stale.success = false; reset_stale.error = QStringLiteral("test stale impact read failed");
        finish_ocr(reset_stale);
        check("SPH2_failed_impact_from_before_reset_cannot_hide_fresh_raw_guidance", !continuous_calibration_ &&
              !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ && low_result_->mil == first_raw_low.mil);
        OcrMessage terrain_stale; capture_impact_context(terrain_stale);
        terrain_stale.success = true; terrain_stale.action = OcrAction::calibration_impact;
        terrain_stale.point = *target_; terrain_stale.text = wardogs::format_point(*target_);
        terrain_stale.assessment = wardogs::assess_ocr_result({terrain_stale.text, 0.99F, 0.99F});
        terrain_stale.input_epoch = input_epoch_; terrain_stale.calibration_epoch = calibration_epoch_;
        const auto epoch_before_terrain = input_epoch_;
        on_terrain_changed(); finish_ocr(terrain_stale);
        check("SPH2_terrain_change_without_history_discards_first_optional_capture",
              input_epoch_ > epoch_before_terrain && !continuous_calibration_ && low_result_ && high_result_);
        OcrMessage before_map_change; capture_impact_context(before_map_change);
        before_map_change.success = true; before_map_change.action = OcrAction::calibration_impact;
        before_map_change.point = *target_; before_map_change.text = wardogs::format_point(*target_);
        before_map_change.assessment = wardogs::assess_ocr_result({before_map_change.text, 0.99F, 0.99F});
        before_map_change.input_epoch = input_epoch_; before_map_change.calibration_epoch = calibration_epoch_;
        record_continuous_impact(*target_, QStringLiteral("test"), *before_map_change.impact_firing);
        auto pending_base_for_map_change = before_map_change;
        pending_base_for_map_change.action = OcrAction::base;
        pending_base_for_map_change.force_review = true;
        base_capture_pending_ = true;
        finish_ocr(pending_base_for_map_change);
        check("map_change_fixture_has_an_unconfirmed_new_gun", pending_ocr_ && ocr_hold_ && base_capture_pending_);
        terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::sabatulo)));
        finish_ocr(before_map_change);
        check("changing_game_map_clears_coordinates_history_guidance_and_stale_impact", !map_confirmed_ &&
              !base_set_ && !target_ && history_.empty() && !continuous_calibration_ && !low_result_ && !high_result_ &&
              !copy_button_->isEnabled() && !pending_ocr_ && !ocr_hold_ && !base_capture_pending_);
        check("sabatulo_checks_local_heights_before_confirmation", terrain_loading_ &&
              current_game_map_ == wardogs::GameMap::sabatulo && !terrain_ && !terrain_map_ &&
              terrain_selector_->currentText() == wardogs::i18n::text(QStringLiteral("Сабатуло / Sabatulo")));
        const auto& catalog = wardogs::official_terrain_maps();
        const auto sabatulo = std::find_if(catalog.begin(), catalog.end(),
            [](const auto& spec) { return spec.map_id == "sabatulo"; });
        const bool sabatulo_available = sabatulo != catalog.end() && !wardogs::discover_available_terrain_maps(
            wardogs::default_terrain_directory(), wardogs::user_terrain_directory(), {*sabatulo}).installed.empty();
        check("sabatulo_uses_verified_package_or_requires_import", sabatulo != catalog.end() && wait_for_diagnostic_terrain() &&
              (sabatulo_available
                ? map_confirmed_ && settings_.last_game_map == current_game_map_ && terrain_ && terrain_map_ &&
                  terrain_->map_id() == "sabatulo" && terrain_height({81.6, 81.6}).has_value() &&
                  vehicle_note_->text() != wardogs::i18n::text(QStringLiteral("Выберите и подтвердите текущую карту")) &&
                  raw_result_->text() != wardogs::i18n::text(QStringLiteral("Выберите и подтвердите текущую карту"))
                : !map_confirmed_ && !terrain_ && !terrain_map_ && !import_terrain_->isHidden()));
        terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::training)));
        base_input_->setText(QStringLiteral("80 80")); manual_base();
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        auto same_map_pending_base = before_map_change;
        same_map_pending_base.action = OcrAction::base;
        same_map_pending_base.force_review = true;
        same_map_pending_base.input_epoch = input_epoch_;
        base_capture_pending_ = true;
        finish_ocr(same_map_pending_base);
        on_terrain_changed();
        check("same_map_confirmation_cannot_restore_an_unconfirmed_old_gun", map_confirmed_ &&
              !base_set_ && !target_ && !pending_ocr_ && !ocr_hold_ && !base_capture_pending_);
        base_input_->setText(QStringLiteral("80 80")); manual_base();
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        OcrMessage before_base_change; capture_impact_context(before_base_change);
        record_continuous_impact(*target_, QStringLiteral("test"), *before_base_change.impact_firing);
        check("SPH2_clean_target_hit_is_valid_optional_evidence", observation_count() == 1);
        base_input_->setText(QStringLiteral("81 80")); manual_base();
        check("SPH2_new_gun_position_clears_direct_history_without_legacy_rows",
              base_ == wardogs::Point{81, 80} && !target_ && !continuous_calibration_ && !has_calibration_data());
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        const auto new_base_raw = wardogs::corrected_solution(base_, *target_, {wardogs::identity_rotation(), 0.0}, wardogs::Arc::low);
        check("SPH2_new_gun_position_is_ready_for_immediate_raw_calculation",
              low_result_ && low_result_->mil == new_base_raw.mil && low_result_->bearing_deg == new_base_raw.bearing_deg);
        base_input_->setText(QStringLiteral("94.18 110.34")); manual_base();
        target_input_->setText(QStringLiteral("84.56 90.44")); manual_target();
        settings_.ghost_reticle.preferred_arc = wardogs::Arc::high;
        show_result(*target_);
        const auto field_low_before = *low_result_;
        const auto field_high_before = *high_result_;
        QTemporaryDir accuracy_archive_test;
        if (!accuracy_archive_test.isValid()) throw std::runtime_error("Cannot create accuracy archive fixture");
        const std::filesystem::path accuracy_archive_path{
            (accuracy_archive_test.path() + QStringLiteral("/observations.json")).toStdWString()};
        accuracy_writer_ = std::make_unique<wardogs::AccuracyObservationWriter>(accuracy_archive_path);
        const auto field_history_before = history_;
        OcrMessage field_context;
        capture_impact_context(field_context);
        const bool field_impact_recorded = record_continuous_impact(
            {83.57, 92.59}, QStringLiteral("test field replay"), *field_context.impact_firing);
        const auto field_landing = wardogs::corrected_solution(base_, {83.57, 92.59},
            {wardogs::identity_rotation(), 0.0}, wardogs::Arc::high);
        const double field_expected_bearing = field_high_before.bearing_deg + std::remainder(
            field_context.impact_firing->bearing_deg - field_landing.bearing_deg, 360.0);
        const double field_expected_mil = field_high_before.mil + field_context.impact_firing->mil - field_landing.mil;
        check("SPH2_confirmed_field_miss_accepts_237_m_without_arbitrary_angular_rejection",
              field_impact_recorded && observation_count() == 1 && high_result_ &&
              effective_vehicle_arc() == wardogs::Arc::high &&
              std::abs(high_result_->bearing_deg - field_expected_bearing) < 1e-6 &&
              std::abs(high_result_->mil - field_expected_mil) < 1e-6 &&
              !ocr_hold_ && !failure_state_ && copy_button_->isEnabled());
        check("SPH2_field_impact_preserves_target_history_and_unobserved_low_arc",
              target_ == field_context.impact_firing->target && history_ == field_history_before &&
              low_result_->bearing_deg == field_low_before.bearing_deg &&
              low_result_->mil == field_low_before.mil &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("промах 237 м"))) &&
              status_->text().contains(wardogs::i18n::text(QStringLiteral("Азимут -5.1°"))) &&
              status_->text().contains(QStringLiteral("MIL %1").arg(
                  wardogs::displayed_firing_command(*high_result_).mil - field_context.impact_firing->mil,
                  0, 'f', 1)));
        const auto field_corrected = *high_result_;
        OcrMessage field_outlier_context;
        capture_impact_context(field_outlier_context);
        const bool field_outlier_rejected = !record_continuous_impact(
            {97.50, 90.44}, QStringLiteral("test unrelated impact"), *field_outlier_context.impact_firing);
        check("SPH2_field_history_and_displayed_command_survive_geometrically_unrelated_impact",
              field_outlier_rejected && observation_count() == 1 &&
              high_result_->bearing_deg == field_corrected.bearing_deg &&
              high_result_->mil == field_corrected.mil && history_ == field_history_before &&
              target_ == field_context.impact_firing->target && !ocr_hold_);
        accuracy_writer_->stop();
        const auto archived_landings = wardogs::AccuracyObservationRepository(accuracy_archive_path).load();
        check("SPH2_normal_impact_automatically_archives_only_accepted_observation_without_HUD",
            archived_landings.size() == 1 && archived_landings.front().session_id == session_id_ &&
            archived_landings.front().station_id == accuracy_station_id_ &&
            archived_landings.front().impact == wardogs::Point{83.57, 92.59} &&
            archived_landings.front().firing.target == field_context.impact_firing->target &&
            archived_landings.front().firing.mil == field_context.impact_firing->mil &&
            archived_landings.front().recorded_at_utc_ms > 0 &&
            archived_landings.front().command_source == wardogs::AccuracyCommandSource::displayed_unverified &&
            !archived_landings.front().sight_verified && !archived_landings.front().discharge_observed);
        accuracy_writer_.reset();
        const auto damaged_archive_path = std::filesystem::path{
            (accuracy_archive_test.path() + QStringLiteral("/damaged.json")).toStdWString()};
        const QByteArray damaged_archive_bytes("not a valid observation archive");
        {
            QFile damaged(QString::fromStdWString(damaged_archive_path.wstring()));
            if (!damaged.open(QIODevice::WriteOnly) || damaged.write(damaged_archive_bytes) != damaged_archive_bytes.size())
                throw std::runtime_error("Cannot create damaged archive fixture");
        }
        std::string archive_failure;
        accuracy_writer_ = std::make_unique<wardogs::AccuracyObservationWriter>(damaged_archive_path,
            [&](std::string error) { if (!error.empty()) archive_failure = std::move(error); });
        OcrMessage archive_failure_context; capture_impact_context(archive_failure_context);
        const bool accepted_without_storage = record_continuous_impact(*target_, QStringLiteral("test storage failure"),
            *archive_failure_context.impact_firing);
        accuracy_writer_->stop();
        accuracy_writer_.reset();
        if (!archive_failure.empty()) accuracy_collection_failed(archive_failure);
        QFile damaged_after(QString::fromStdWString(damaged_archive_path.wstring()));
        const bool damaged_opened = damaged_after.open(QIODevice::ReadOnly);
        check("SPH2_archive_failure_preserves_accepted_guidance_and_old_bytes_without_a_modal_prompt",
            accepted_without_storage && observation_count() == 2 && !archive_failure.empty() &&
            damaged_opened && damaged_after.readAll() == damaged_archive_bytes &&
            target_ == field_context.impact_firing->target && high_result_ && low_result_ &&
            copy_button_->isEnabled() && !ocr_hold_ && !busy_ && !QApplication::activeModalWidget() &&
            status_->text().contains(wardogs::i18n::text(QStringLiteral("Автосохранение наблюдений недоступно. Расчёт и Alt+I продолжают работать; подробности в журнале."))));
        damaged_after.close();
        accuracy_storage_warning_ = false;
        clear_continuous_calibration();
        check("SPH2_clearing_field_correction_restores_original_973_MIL_command",
              !continuous_calibration_ && high_result_->bearing_deg == field_high_before.bearing_deg &&
              high_result_->mil == field_high_before.mil && !failure_state_);
        // Feed captured-HUD evidence without reading a desktop or synthesizing
        // input. The observed sight deliberately differs from our command.
        const auto prepare_observed_shot = [&](bool hidden_reticle = false, bool outside_selected_arc = false) {
            observed_shots_ = wardogs::ShotObservationSession{};
            hud_context_ = *current_shot_context();
            ++hud_epoch_;
            const auto stamp = GetTickCount64() - 600;
            observed_shots_.begin_context(*hud_context_, hud_epoch_, stamp - 1);
            const auto displayed = wardogs::displayed_firing_command(*high_result_);
            wardogs::AcceptedSightFrame frame;
            frame.id = 1; frame.timestamp_ms = stamp; frame.epoch = hud_epoch_;
            frame.context = *hud_context_; frame.foreground_verified = true;
            frame.firing_snapshot = {*target_, wardogs::Arc::high, displayed.bearing_deg + 0.3,
                                     displayed.mil - 2.0, target_height_delta(*target_)};
            frame.command_id = std::stoull(command_ids_[1]);
            frame.ammo = 40; frame.ammo_channel = "sph2_single_shell"; frame.stabilized = true;
            (void)observed_shots_.observe(frame, stamp);
            frame.id = 2; frame.timestamp_ms = stamp + 80;
            (void)observed_shots_.observe(frame, stamp + 80);
            const wardogs::ShotImpactQuery query{*hud_context_, hud_epoch_, *target_, target_height_delta(*target_)};
            (void)observed_shots_.fire_intent(query, stamp + 120, stamp + 120);
            if (hidden_reticle) {
                observed_shots_.invalidate_sight(stamp + 150);
                wardogs::DischargeFrameEvidence partial;
                partial.id = 3; partial.timestamp_ms = stamp + 180; partial.epoch = hud_epoch_;
                partial.context = *hud_context_; partial.foreground_verified = true;
                partial.ammo = 39; partial.ammo_channel = "sph2_single_shell"; partial.stabilized = true;
                (void)observed_shots_.observe_discharge(partial, stamp + 180);
                partial.id = 4; partial.timestamp_ms = stamp + 250;
                (void)observed_shots_.observe_discharge(partial, stamp + 250);
            } else {
                // Player changes aim before the reserve counter updates on screen.
                frame.firing_snapshot.bearing_deg += 5;
                frame.firing_snapshot.mil += 30;
                if (outside_selected_arc) frame.firing_snapshot.mil = 0.0;
                frame.ammo = 39; frame.id = 3; frame.timestamp_ms = stamp + 180;
                (void)observe_hud_frame(frame, stamp + 180);
                frame.id = 4; frame.timestamp_ms = stamp + 250;
                (void)observe_hud_frame(frame, stamp + 250);
            }
            return wardogs::FiringSnapshot{*target_, wardogs::Arc::high, displayed.bearing_deg + 0.3,
                                          displayed.mil - 2, target_height_delta(*target_)};
        };
        const auto actual_sight = prepare_observed_shot();
        OcrMessage observed_context; observed_context.action = OcrAction::calibration_impact;
        capture_impact_context(observed_context);
        check("SPH2_AltI_freezes_actual_prepress_HUD_instead_of_displayed_or_postshot_aim",
              observed_context.impact_hud_reservation &&
              observed_context.impact_firing->bearing_deg == actual_sight.bearing_deg &&
              observed_context.impact_firing->mil == actual_sight.mil &&
              observed_shots_.outstanding_shots() == 1);
        const bool observed_recorded = record_continuous_impact(*target_, QStringLiteral("test observed HUD"),
            *observed_context.impact_firing, &observed_context);
        check("SPH2_calibration_uses_actual_HUD_and_consumes_only_successfully_accepted_shot",
              observed_recorded && observation_count() == 1 && observed_shots_.outstanding_shots() == 0 &&
              std::abs(high_result_->bearing_deg - actual_sight.bearing_deg) < 1e-6 &&
              std::abs(high_result_->mil - actual_sight.mil) < 1e-6);
        bool observed_duplicate_rejected{};
        try { OcrMessage duplicate; capture_impact_context(duplicate); }
        catch (const std::invalid_argument&) { observed_duplicate_rejected = true; }
        check("SPH2_duplicate_AltI_cannot_relearn_a_consumed_HUD_shot", observed_duplicate_rejected && observation_count() == 1);
        reset_continuous_calibration(); show_result(*target_);
        const auto hidden_sight = prepare_observed_shot(true);
        OcrMessage hidden_context; hidden_context.action = OcrAction::calibration_impact;
        capture_impact_context(hidden_context);
        const bool hidden_recorded = record_continuous_impact(*target_, QStringLiteral("test hidden reload reticle"),
            *hidden_context.impact_firing, &hidden_context);
        check("SPH2_reload_shell_counter_confirms_frozen_sight_without_a_postshot_pose",
              hidden_context.impact_hud_reservation && hidden_recorded && observation_count() == 1 &&
              hidden_context.impact_firing->bearing_deg == hidden_sight.bearing_deg &&
              hidden_context.impact_firing->mil == hidden_sight.mil && observed_shots_.outstanding_shots() == 0);
        reset_continuous_calibration(); show_result(*target_);
        const auto outside_sight = prepare_observed_shot(false, true);
        OcrMessage outside_context; outside_context.action = OcrAction::calibration_impact;
        capture_impact_context(outside_context);
        const bool outside_recorded = record_continuous_impact(*target_, QStringLiteral("test changed postshot arc"),
            *outside_context.impact_firing, &outside_context);
        check("SPH2_postshot_aim_outside_selected_arc_keeps_independent_shell_evidence",
              outside_context.impact_hud_reservation && outside_recorded && observation_count() == 1 &&
              outside_context.impact_firing->mil == outside_sight.mil && observed_shots_.outstanding_shots() == 0);
        reset_continuous_calibration(); show_result(*target_);
        (void)prepare_observed_shot();
        OcrMessage observed_retry; observed_retry.action = OcrAction::calibration_impact;
        capture_impact_context(observed_retry);
        const bool observed_bad_rejected = !record_continuous_impact(
            {97.50,90.44}, QStringLiteral("test bad observed impact"), *observed_retry.impact_firing, &observed_retry);
        const bool observed_retry_recorded = record_continuous_impact(
            *target_, QStringLiteral("test retry observed impact"), *observed_retry.impact_firing, &observed_retry);
        check("SPH2_rejected_impact_releases_HUD_reservation_and_preserves_retry",
              observed_bad_rejected && observed_retry_recorded && observation_count() == 1 &&
              observed_shots_.outstanding_shots() == 0);
        reset_continuous_calibration(); show_result(*target_);
        (void)prepare_observed_shot();
        OcrMessage observed_stale; observed_stale.action = OcrAction::calibration_impact;
        capture_impact_context(observed_stale);
        reset_hud_observation();
        const bool observed_epoch_rejected = !record_continuous_impact(
            *target_, QStringLiteral("test canceled HUD"), *observed_stale.impact_firing, &observed_stale);
        check("SPH2_reset_cancels_frozen_HUD_before_any_calibration_mutation",
              observed_epoch_rejected && observation_count() == 0);
        reset_continuous_calibration(); show_result(*target_);
        (void)prepare_observed_shot();
        OcrMessage delayed_context; delayed_context.action = OcrAction::calibration_impact;
        capture_impact_context(delayed_context);
        hud_window_ = 1; // Never dereferenced; deliberately not the foreground HWND.
        observe_fire_intent({0, 0, 1, GetTickCount64()});
        const bool delayed_epoch_rejected = !record_continuous_impact(*target_,
            QStringLiteral("test delayed foreground press"), *delayed_context.impact_firing, &delayed_context);
        bool delayed_new_capture_rejected{};
        try { OcrMessage next; capture_impact_context(next); }
        catch (const std::invalid_argument&) { delayed_new_capture_rejected = true; }
        check("SPH2_delayed_game_press_after_focus_change_quarantines_old_and_new_AltI",
              hud_context_ && delayed_new_capture_rejected && delayed_epoch_rejected && observation_count() == 0);
        reset_continuous_calibration(); show_result(*target_);
        (void)prepare_observed_shot();
        hud_window_ = 1;
        observe_fire_intent({0, 0, 1, GetTickCount64(), true});
        bool coalesced_capture_rejected{};
        try { OcrMessage next; capture_impact_context(next); }
        catch (const std::invalid_argument&) { coalesced_capture_rejected = true; }
        check("SPH2_coalesced_physical_presses_never_leave_an_old_shot_falsely_unique",
              hud_context_ && coalesced_capture_rejected && observation_count() == 0);
        reset_continuous_calibration(); show_result(*target_);
        (void)prepare_observed_shot();
        hud_window_ = 1;
        observe_fire_intent({0, 0, 2, GetTickCount64(), true, true});
        bool cross_window_capture_rejected{};
        try { OcrMessage next; capture_impact_context(next); }
        catch (const std::invalid_argument&) { cross_window_capture_rejected = true; }
        check("SPH2_cross_window_press_batch_preserves_ambiguity_when_first_press_is_outside_game",
              hud_context_ && cross_window_capture_rejected && observation_count() == 0);
        reset_continuous_calibration(); show_result(*target_);
        // Explicit synthetic diagnostic evidence checks UI integration only.
        // It is not a captured game reading or a field accuracy measurement.
        // Sight HUD is deliberately absent from the player path. Command
        // calculation and Alt+I correction must work without reading the game.
        reset_hud_observation();
        accept_manual_target(*target_, "test_command_without_hud");
        enter_pinned_mode();
        const auto command_without_hud = wardogs::displayed_firing_command(*high_result_);
        const auto no_hud_geometry = pinned_window_->geometry();
        const auto command_frame = pinned_window_->findChild<QWidget*>(QStringLiteral("pinnedFrame"));
        sync_pinned_status();
        check("SPH2_player_card_has_no_sight_status_or_colored_alignment_frame",
            !pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedAimAlignment")) &&
            command_frame && !command_frame->property("aimAlignment").isValid() &&
            pinned_window_->geometry() == no_hud_geometry &&
            wardogs::displayed_firing_command(*high_result_).bearing_deg == command_without_hud.bearing_deg &&
            wardogs::displayed_firing_command(*high_result_).mil == command_without_hud.mil);
        check("SPH2_runtime_has_no_background_sight_worker_or_polling",
            !hud_context_ && !hud_reading_ && !hud_busy_);
        exit_game_mode();
        reset_continuous_calibration(); show_result(*target_);
        settings_.ghost_reticle.preferred_arc = wardogs::Arc::low;
        base_input_->setText(QStringLiteral("80 80")); manual_base();
        // Map changes deliberately clear earlier history. Seed this assertion
        // with current-map targets instead of relying on previous scenarios.
        for (int index = 0; index < 16; ++index)
            accept_manual_target({92.0 + index * 0.01, 90.0});
        const auto history_before_duplicate = history_;
        accept_manual_target(history_.front());
        check("recent_history_is_bounded_and_repeated_target_does_not_duplicate",
              history_.size() == 12 && history_ == history_before_duplicate);
        target_input_->setText(QStringLiteral("92 90")); manual_target();
        check("recent_targets_populated", history_.size() >= 3 && history_selector_->isEnabled() &&
              history_selector_->currentText() == qtext(wardogs::format_point(*target_)));
        click("copySolutionButton");
        check("clipboard_contains_real_solution", QApplication::clipboard()->text().contains(QStringLiteral("SPH-2")) &&
              QApplication::clipboard()->text().contains(QStringLiteral("MIL")));
        if (QGuiApplication::platformName() == QStringLiteral("windows")) {
            std::atomic<int> clipboard_lock_state{0};
            std::jthread clipboard_locker([&](std::stop_token stop) {
                const bool opened = OpenClipboard(nullptr) != FALSE;
                clipboard_lock_state.store(opened ? 1 : -1);
                if (opened) {
                    while (!stop.stop_requested()) Sleep(1);
                    CloseClipboard();
                }
            });
            QElapsedTimer lock_wait; lock_wait.start();
            while (clipboard_lock_state.load() == 0 && lock_wait.elapsed() < 1000) Sleep(1);
            const auto target_before_clipboard_error = target_;
            copy_solution();
            const bool copy_error_reported = failure_state_ &&
                !status_->text().contains(wardogs::i18n::text(QStringLiteral("Расчёт скопирован")));
            clipboard_locker.request_stop(); clipboard_locker.join();
            check("locked_clipboard_reports_failure_without_changing_guidance",
                  clipboard_lock_state.load() == 1 && copy_error_reported && target_ == target_before_clipboard_error &&
                  low_result_ && high_result_);
            copy_solution(); QApplication::processEvents();
            check("clipboard_recovers_after_external_lock_is_released", !failure_state_ &&
                  QApplication::clipboard()->text().contains(QStringLiteral("SPH-2")) &&
                  QApplication::clipboard()->text().contains(QStringLiteral("MIL")));
        }
        enter_pinned_mode(); QApplication::processEvents();
        check("pinned_card_visible", pinned_mode_ && pinned_window_->isVisible());
        {
            auto* control = pinned_window_->findChild<QToolButton*>(QStringLiteral("pinnedArcButton"));
            const auto before = effective_vehicle_arc();
            const auto original_target = target_;
            const auto original_history = history_;
            const bool available = control && control->isVisible() &&
                control->text().contains(qtext(settings_.ghost_arc_hotkey));
            if (available) control->click();
            check("pinned_arc_switch_changes_only_selection", available && before &&
                  effective_vehicle_arc() && effective_vehicle_arc() != before &&
                  target_ == original_target && history_ == original_history);
            continuous_arc_->click();
            check("pinned_and_main_arc_switch_share_state", effective_vehicle_arc() == before &&
                  settings_.ghost_reticle.preferred_arc == before);
        }
        {
            const auto saved_helpers = settings_.game_helpers;
            settings_.game_helpers.build.enabled = settings_.game_helpers.team.enabled = true;
            settings_.game_helpers.build.hotkey = L"Ctrl+F6";
            settings_.game_helpers.team.hotkey = L"Shift+F7";
            auto* build_status = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedBuildHelperStatus"));
            auto* team_status = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedTeamPikerStatus"));
            std::atomic_bool helper_foreground{true};
            const wardogs::GameHelperPlatform mock_platform{
                [&] { return helper_foreground.load(); }, [](bool) { return true; }, [] { return true; }};
            for (const auto mode : {wardogs::GameHelperMode::build, wardogs::GameHelperMode::team}) {
                game_helper_.start(mode, settings_.game_helpers, mock_platform);
                update_game_helper_status();
                check(mode == wardogs::GameHelperMode::build
                        ? "pinned_build_status_tracks_actual_worker_and_custom_key"
                        : "pinned_team_status_tracks_actual_worker_and_custom_key",
                    build_status && team_status && build_status->text().contains(QStringLiteral("Ctrl+F6")) &&
                    team_status->text().contains(QStringLiteral("Shift+F7")) &&
                    build_status->property("active").toBool() == (mode == wardogs::GameHelperMode::build) &&
                    team_status->property("active").toBool() == (mode == wardogs::GameHelperMode::team));
            }
            helper_foreground = false;
            for (int attempt = 0; game_helper_.running() && attempt < 100; ++attempt) {
                QApplication::processEvents(); Sleep(2);
            }
            update_game_helper_status();
            check("pinned_helpers_clear_highlight_after_worker_focus_loss",
                !game_helper_.running() && build_status && team_status &&
                !build_status->property("active").toBool() && !team_status->property("active").toBool());
            game_helper_.stop();
            settings_.game_helpers = saved_helpers;
            update_game_helper_status();
            check("pinned_helpers_restore_disabled_state_without_starting_input",
                build_status && team_status && build_status->property("helperState").toString() == QStringLiteral("off") &&
                team_status->property("helperState").toString() == QStringLiteral("off"));
        }
        const auto main_geometry_before_pin_test = geometry();
        const auto available = screen()->availableGeometry();
        pinned_window_->resize(pinned_window_->size().expandedTo(QSize(480, 230)));
        pinned_window_->move(available.topLeft() + QPoint(24, 24));
        QApplication::processEvents();
        const auto card_geometry_before_return = pinned_window_->geometry();
        const auto card_context = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedContextCaption"));
        const auto card_workflow = pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedWorkflowStatus"));
        check("pinned_context_matches_confirmed_map_and_retains_real_terrain_limitations",
              vehicle_mode_ && map_confirmed_ && current_game_map_ == wardogs::GameMap::training && !terrain_map_ &&
              card_context && card_context->text() == wardogs::i18n::text(QStringLiteral("Стрельбище")) +
                  wardogs::i18n::text(QStringLiteral(" · без высот")) +
                  wardogs::i18n::text(QStringLiteral(" · табличная настильная база")) &&
              !terrain_assistance_->text().isEmpty() &&
              card_context->toolTip().contains(terrain_assistance_->text()) &&
              card_context->accessibleDescription() == card_context->toolTip());
        check("pinned_ready_status_identifies_the_actual_selected_target",
              target_ == wardogs::Point{92, 90} && card_workflow && card_workflow->text() ==
                  wardogs::i18n::text(QStringLiteral("Цель: ")) + qtext(wardogs::format_point({92, 90})));
        const auto context_before_notice = card_context ? card_context->text() : QString{};
        set_status(wardogs::i18n::text(QStringLiteral("Настройки сохранены")));
        check("pinned_map_and_height_context_survive_unrelated_status",
              card_context && !context_before_notice.isEmpty() && card_context->text() == context_before_notice);
        exit_pinned_mode(); QApplication::processEvents();
        check("return_from_card_restores_main", !pinned_mode_ && isVisible());
        move(available.topLeft() + QPoint(90, 80));
        enter_pinned_mode(); QApplication::processEvents();
        check("pinned_reentry_preserves_position_and_size_independent_of_main",
              pinned_window_->geometry() == card_geometry_before_return);
        hide_for_selection();
        restore_after_selection(); QApplication::processEvents();
        check("pinned_selection_hide_show_preserves_user_geometry",
              pinned_window_->geometry() == card_geometry_before_return);
        SettingsDialog pinned_settings_snapshot(settings_);
        const auto opacity_before_snapshot = pinned_window_->opacity_percent();
        pinned_window_->set_opacity_percent(79);
        pinned_window_->set_locked(true);
        const auto settings_after_card_change = settings_from_dialog(pinned_settings_snapshot);
        check("settings_editor_snapshot_preserves_later_owned_card_changes",
              settings_after_card_change.pinned_card.locked &&
              settings_after_card_change.pinned_card.opacity_percent == 79 &&
              settings_after_card_change.pinned_card.placement == settings_.pinned_card.placement &&
              settings_after_card_change.pinned_card.mode_sizes == settings_.pinned_card.mode_sizes);
        pinned_window_->set_locked(false);
        pinned_window_->set_opacity_percent(opacity_before_snapshot);
        exit_pinned_mode();
        setGeometry(main_geometry_before_pin_test); QApplication::processEvents();
        check("mouse_foreground_filters_helpers", is_wardogs_window_title(L"WARDOGS") &&
              !is_wardogs_window_title(L"WarDogsDistanceCalculator.exe") && !is_wardogs_window_title(L"WARDOGSLauncher.exe") &&
              !is_wardogs_window_title(L"notepad.exe") && !is_wardogs_window_title(L"WARDOGS · notes") &&
              !is_wardogs_window_title(L"WARDOGS Fire Control"));
        check("game_caption_matches_observed_trailing_spaces", is_wardogs_window_title(L"Wardogs  "));
        check("game_caption_trims_unicode_whitespace", is_wardogs_window_title(L"\t\u00a0WaRdOgS\u2003\r\n") &&
              is_wardogs_window_title(L"\u3000WardogsClient\u202f"));
        check("game_caption_rejects_empty_or_only_whitespace", !is_wardogs_window_title(L"") &&
              !is_wardogs_window_title(L"\t\u00a0\u2003\u3000\r\n"));
        check("game_caption_padding_does_not_accept_helpers", !is_wardogs_window_title(L"  WARDOGS Fire Control  ") &&
              !is_wardogs_window_title(L"\u3000WARDOGSLauncher.exe\u2003") &&
              !is_wardogs_window_title(L"\tWARDOGS · notes\r\n"));
        const auto saved_region = region_;
        const auto saved_capture_monitor = last_capture_monitor_;
        region_ = wardogs::CaptureRegion{L"custom-monitor"};
        last_capture_monitor_ = L"captured-monitor";
        sync_ghost_monitor();
        check("capture_monitor_overrides_custom_region_for_reticle",
              ghost_window_->target_monitor_name() == QStringLiteral("captured-monitor") &&
              region_->monitor_device == L"custom-monitor");
        region_ = saved_region;
        last_capture_monitor_ = saved_capture_monitor;
        sync_ghost_monitor();
        if (!image_path.isEmpty()) {
            if (vehicle_mode_) toggle_mode();
            base_input_->setText(QStringLiteral("113 191")); manual_base();
            busy_ = true;
            OcrMessage context; context.action = OcrAction::target; context.input_epoch = input_epoch_;
            launch_ocr_worker(wardogs::load_image_file(std::filesystem::path{image_path.toStdWString()}), std::move(context));
            QElapsedTimer timer; timer.start();
            while (busy_ && timer.elapsed() < 10000) {
                QApplication::processEvents(QEventLoop::AllEvents, 20);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            check("real_ocr_worker_to_ui", !busy_ && target_.has_value() &&
                  std::abs(target_->x - 114.51) < 1e-8 && std::abs(target_->y - 191.81) < 1e-8 && mortar_mil_result_.has_value());
        }
        if (test_capture_window) {
            if (vehicle_mode_) toggle_mode();
            base_input_->setText(QStringLiteral("113 191")); manual_base();
            target_input_->setText(QStringLiteral("115 192")); manual_target();
            const auto before_capture = target_;
            const auto before_history = history_.size();
            settings_.game_integration_enabled = true;
            settings_.automatic_chat_region = true;
            // Cooperatively hand focus back to the test's own fixture, as a
            // user would return to the game before pressing its capture key.
            // Never send this message to a real game or an unverified process.
            // Exact production caption, including its two trailing spaces.
            const HWND fixture = FindWindowW(L"UnrealWindow", L"Wardogs  ");
            DWORD fixture_pid{};
            DWORD_PTR prepared{};
            const bool verified_fixture = fixture && capture_fixture_pid != 0 &&
                GetWindowThreadProcessId(fixture, &fixture_pid) && fixture_pid == capture_fixture_pid;
            bool fixture_ready = verified_fixture && GetForegroundWindow() == fixture;
            if (verified_fixture && !fixture_ready) {
                // Permission transfer is useful when this child owns focus,
                // but its failure says nothing about the parent's existing
                // foreground rights. Always ask the verified parent and
                // judge the actual foreground result, not this advisory API.
                const bool permission_transferred = AllowSetForegroundWindow(fixture_pid) != 0;
                wardogs::log_info(std::string("test.fixture_foreground_permission=") +
                                  (permission_transferred ? "1" : "0"));
                fixture_ready = SendMessageTimeoutW(fixture, WM_APP + 0x331, 0, 0,
                                                    SMTO_ABORTIFHUNG, 1000, &prepared) &&
                                prepared != 0 && GetForegroundWindow() == fixture;
            }
            check("native_test_fixture_returns_to_foreground", fixture_ready);
            start_ocr(OcrAction::target);
            QElapsedTimer timer; timer.start();
            while (busy_ && timer.elapsed() < 10000) {
                QApplication::processEvents(QEventLoop::AllEvents, 20);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            check("native_chat_capture_to_review_preserves_previous_target",
                  !busy_ && pending_ocr_ && target_ == before_capture &&
                  history_.size() == before_history && ocr_hold_ && !copy_button_->isEnabled());
            check("native_chat_capture_reads_golden_pair", pending_ocr_ &&
                  pending_ocr_->point == wardogs::Point{114.51, 191.81} &&
                  pending_ocr_->assessment.multiple_lines && pending_ocr_->force_review);
            MONITORINFOEXW captured_monitor{};
            captured_monitor.cbSize = sizeof(captured_monitor);
            check("native_capture_reticle_uses_game_monitor",
                  GetMonitorInfoW(MonitorFromWindow(fixture, MONITOR_DEFAULTTONULL), &captured_monitor) &&
                  ghost_window_->target_monitor_name() == QString::fromWCharArray(captured_monitor.szDevice));
            if (pending_ocr_) confirm_ocr();
            check("native_chat_confirmation_updates_real_solution", !pending_ocr_ &&
                  target_ == wardogs::Point{114.51, 191.81} && !ocr_hold_ && mortar_mil_result_);
            prepared = 0;
            if (verified_fixture) (void)AllowSetForegroundWindow(fixture_pid);
            const bool draft_ready = verified_fixture &&
                SendMessageTimeoutW(fixture, WM_APP + 0x331, 1, 0, SMTO_ABORTIFHUNG, 1000, &prepared) &&
                prepared != 0 && GetForegroundWindow() == fixture;
            check("native_active_draft_fixture_is_ready", draft_ready);
            const auto manual_backend = settings_.backend;
            settings_.backend = wardogs::OcrBackend::windows;
            settings_.automatic_chat_region = false;
            const auto wait_for_ocr = [&] {
                QElapsedTimer deadline; deadline.start();
                while ((busy_ || (mouse_timer_ && mouse_timer_->isActive())) && deadline.elapsed() < 10000) {
                    QApplication::processEvents(QEventLoop::AllEvents, 20);
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            };
            POINT map_cursor{700, 500};
            const bool converted = ClientToScreen(fixture, &map_cursor) != 0;
            const wardogs::MiddleMouseEvent map_event{map_cursor.x, map_cursor.y,
                reinterpret_cast<std::uintptr_t>(fixture)};
            OcrMessage delayed_map;
            delayed_map.map_coordinates = true;
            delayed_map.map_event = map_event;
            delayed_map.input_epoch = input_epoch_;
            finish_ocr(delayed_map);
            check("native_failed_map_schedules_bounded_retry", mouse_timer_->isActive() && map_retry_event_);
            start_ocr(OcrAction::base);
            check("native_alt_x_cancels_old_map_retry", !mouse_timer_->isActive() && !map_retry_event_);
            wait_for_ocr();
            check("native_alt_x_draft_sets_complete_base_without_review", !busy_ && !pending_ocr_ &&
                  base_set_ && base_ == wardogs::Point{98.74, 111.85} && !target_ && !ocr_hold_);
            check("native_automatic_workflow_is_independent_of_manual_windows_backend",
                  settings_.backend == wardogs::OcrBackend::windows && !pending_ocr_ &&
                  base_ == wardogs::Point{98.74, 111.85} && game_mode_);
            check("native_alt_x_ignores_stale_manual_region_setting",
                  !settings_.automatic_chat_region && !pending_ocr_ && !base_capture_pending_ &&
                  base_ == wardogs::Point{98.74, 111.85});
            check("native_base_automatically_arms_game_and_card_without_focus_theft", game_mode_ &&
                  pinned_mode_ && pinned_window_->isVisible() && GetForegroundWindow() == fixture);
            const auto target_before_viewport_change = target_;
            map_request_client_ = RECT{0, 0, 1, 1};
            OcrMessage changed_viewport;
            changed_viewport.success = true;
            changed_viewport.point = {99.51, 113.81};
            changed_viewport.map_coordinates = true;
            changed_viewport.map_event = map_event;
            changed_viewport.input_epoch = input_epoch_;
            finish_ocr(changed_viewport);
            check("native_viewport_change_before_apply_refuses_coordinates", target_ == target_before_viewport_change &&
                  !pending_ocr_ && ocr_hold_ && !mouse_timer_->isActive() && !mortar_mil_result_);
            start_map_ocr(map_event, false, OcrAction::target, true);
            check("native_middle_initial_capture_waits_for_game_render", !busy_ &&
                  mouse_timer_->isActive() && map_retry_event_ && ocr_hold_ && !mortar_mil_result_);
            check("native_pending_map_capture_hides_old_card_guidance",
                  pinned_window_ && pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedMortarMil")) &&
                  pinned_window_->findChild<QLabel*>(QStringLiteral("pinnedMortarMil"))->text().contains(QStringLiteral("—")));
            wait_for_ocr();
            check("native_delayed_middle_capture_reaches_temporal_consensus", !busy_ &&
                  !pending_ocr_ && target_ == wardogs::Point{99.51, 113.81} && !ocr_hold_ && mortar_mil_result_);
            start_map_ocr(map_event);
            wait_for_ocr();
            check("native_middle_map_fields_calculate_without_chat_or_review", converted &&
                  !busy_ && !pending_ocr_ && target_ == wardogs::Point{99.51, 113.81} &&
                  !ocr_hold_ && mortar_mil_result_ && !history_.empty() && history_.front() == *target_);
            const auto map_target = target_;
            {
                start_map_ocr(map_event);
                const bool pair_captured = busy_ && frozen_map_job_ && !queued_map_job_ &&
                    frozen_map_job_->context.map_snapshot_verified &&
                    frozen_map_job_->context.input_epoch == input_epoch_;
                const bool moved_after_pair = SetCursorPos(map_cursor.x + 1, map_cursor.y) != 0;
                wait_for_ocr();
                check("native_early_release_after_two_real_snapshots", pair_captured && moved_after_pair &&
                      !busy_ && !frozen_map_job_ && !pending_ocr_ && !ocr_hold_ &&
                      map_target && target_ == map_target && mortar_mil_result_ && map_retry_count_ == 0);
                (void)SetCursorPos(map_cursor.x, map_cursor.y);
                // Synthetic completion messages isolate pointer release after
                // two immutable, guarded fixture frames. Native pre/post
                // screenshot guards are exercised by the captures above.
                const auto fixture_client = map_capture_regions(map_event, 1.0).client;
                OcrMessage frozen_frame;
                frozen_frame.success = true;
                frozen_frame.point = {99.62, 113.81};
                frozen_frame.text = L"x99.62 y113.81";
                frozen_frame.assessment = wardogs::assess_ocr_result({frozen_frame.text, 0.99F, 0.99F});
                frozen_frame.map_coordinates = true; frozen_frame.map_event = map_event;
                frozen_frame.map_snapshot_verified = true;
                frozen_frame.map_anchor = wardogs::MapCaptureAnchor{{298, 276, 357, 291, 265, 202, 324, 221}, 1.0};
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_;
                ocr_hold_ = true; clear_result(QStringLiteral("test frozen map frames pending"));
                finish_ocr(frozen_frame); mouse_timer_->stop();
                const bool released_after_freeze = SetCursorPos(map_cursor.x + 1, map_cursor.y) != 0;
                finish_ocr(frozen_frame);
                check("native_two_guarded_frozen_frames_apply_after_pointer_release",
                      released_after_freeze && !pending_ocr_ && !ocr_hold_ && mortar_mil_result_ &&
                      target_ == frozen_frame.point && !mouse_timer_->isActive());
                (void)SetCursorPos(map_cursor.x, map_cursor.y);
                accept_manual_target(*map_target);
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_;
                ocr_hold_ = true; clear_result(QStringLiteral("test single frozen map frame pending"));
                (void)SetCursorPos(map_cursor.x + 1, map_cursor.y);
                finish_ocr(frozen_frame);
                check("native_one_guarded_frame_after_pointer_release_requires_review_without_retry",
                      pending_ocr_ && ocr_hold_ && !mortar_mil_result_ && target_ == map_target &&
                      !copy_button_->isEnabled() && !mouse_timer_->isActive());
                cancel_ocr_review(); (void)SetCursorPos(map_cursor.x, map_cursor.y);
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_;
                ocr_hold_ = true; clear_result(QStringLiteral("test frozen frame awaiting retry timer"));
                finish_ocr(frozen_frame); mouse_timer_->stop();
                (void)SetCursorPos(map_cursor.x + 1, map_cursor.y);
                QMetaObject::invokeMethod(mouse_timer_, "timeout", Qt::DirectConnection);
                check("native_pointer_release_between_frames_reviews_saved_candidate_without_second_vote",
                      pending_ocr_ && ocr_hold_ && !mortar_mil_result_ && target_ == map_target &&
                      input_epoch_ == frozen_frame.input_epoch && map_consensus_.frames() == 1 &&
                      map_consensus_.agreeing_frames() == 1 && map_frame_evidence_.verified_frames() == 1 &&
                      !map_retry_event_ && !map_request_context_ && !map_request_client_ &&
                      !mouse_timer_->isActive());
                cancel_ocr_review(); (void)SetCursorPos(map_cursor.x, map_cursor.y);
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_;
                ocr_hold_ = true; clear_result(QStringLiteral("test frozen frame before retry snapshot"));
                finish_ocr(frozen_frame); mouse_timer_->stop();
                (void)SetCursorPos(map_cursor.x + 1, map_cursor.y);
                start_map_ocr(map_event, true);
                check("native_pointer_release_before_retry_snapshot_reviews_once_without_new_capture",
                      pending_ocr_ && ocr_hold_ && !mortar_mil_result_ && target_ == map_target &&
                      input_epoch_ == frozen_frame.input_epoch && map_consensus_.frames() == 1 &&
                      map_consensus_.agreeing_frames() == 1 && map_frame_evidence_.verified_frames() == 1 &&
                      !map_retry_event_ && !mouse_timer_->isActive());
                cancel_ocr_review(); (void)SetCursorPos(map_cursor.x, map_cursor.y);
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_;
                ocr_hold_ = true; clear_result(QStringLiteral("test shifted frozen map anchor pending"));
                finish_ocr(frozen_frame); mouse_timer_->stop();
                ++frozen_frame.map_anchor->bounds[0];
                (void)SetCursorPos(map_cursor.x + 1, map_cursor.y);
                finish_ocr(frozen_frame);
                check("native_shifted_axis_anchor_after_pointer_release_stays_reviewable",
                      pending_ocr_ && ocr_hold_ && !mortar_mil_result_ && target_ == map_target &&
                      ocr_review_reason_->text().contains(wardogs::i18n::text(
                          QStringLiteral("подписи координат изменили положение между кадрами"))));
                cancel_ocr_review(); (void)SetCursorPos(map_cursor.x, map_cursor.y);
                advance_input_epoch(); map_request_client_ = fixture_client;
                frozen_frame.input_epoch = input_epoch_; frozen_frame.map_snapshot_verified = false;
                ocr_hold_ = true; clear_result(QStringLiteral("test unverified map frame pending"));
                finish_ocr(frozen_frame); mouse_timer_->stop();
                (void)SetCursorPos(map_cursor.x + 1, map_cursor.y);
                finish_ocr(frozen_frame);
                check("native_unverified_frozen_messages_cannot_apply_coordinates_after_pointer_release",
                      !pending_ocr_ && ocr_hold_ && !mortar_mil_result_ && target_ == map_target &&
                      !copy_button_->isEnabled() && !mouse_timer_->isActive());
                (void)SetCursorPos(map_cursor.x, map_cursor.y);
                accept_manual_target(*map_target);
            }
            auto moved_event = map_event; ++moved_event.x;
            start_map_ocr(moved_event);
            check("native_moved_pointer_refuses_stale_tooltip", !busy_ && ocr_hold_ &&
                  target_ == map_target && !mortar_mil_result_ && !copy_button_->isEnabled());
            start_map_ocr(map_event);
            start_map_ocr(map_event);
            check("native_latest_map_request_replaces_busy_work", busy_ && queued_map_job_ && ocr_hold_);
            wait_for_ocr();
            check("native_repeated_map_target_recovers_and_latest_job_applies", !busy_ &&
                  !queued_map_job_ && !pending_ocr_ && !ocr_hold_ && target_ == map_target && mortar_mil_result_);
            pinned_window_->move(screen()->availableGeometry().topLeft() + QPoint(30, 34));
            QApplication::processEvents();
            const auto card_origin_before_map_return = pinned_window_->pos();
            exit_game_mode();
            check("native_return_restores_main_and_cancels_inflight_capture", !game_mode_ && !pinned_mode_ &&
                  !mouse_listener_.active() && !queued_map_job_ && !map_retry_event_ && isVisible());
            prepared = 0;
            if (verified_fixture) (void)AllowSetForegroundWindow(fixture_pid);
            const bool returned_to_fixture = verified_fixture &&
                SendMessageTimeoutW(fixture, WM_APP + 0x331, 1, 0, SMTO_ABORTIFHUNG, 1000, &prepared) &&
                prepared != 0 && GetForegroundWindow() == fixture;
            if (returned_to_fixture) start_map_ocr(map_event);
            wait_for_ocr();
            check("native_map_capture_remains_ready_after_return_to_main", returned_to_fixture &&
                  !game_mode_ && pinned_mode_ && !pending_ocr_ && !ocr_hold_ &&
                  target_ == map_target && mortar_mil_result_);
            check("native_map_capture_after_return_preserves_card_monitor_position",
                  pinned_window_->pos() == card_origin_before_map_return);
            if (!vehicle_mode_) toggle_mode();
            base_input_->setText(QStringLiteral("85 105")); manual_base();
            target_input_->setText(QStringLiteral("99.51 113.81")); manual_target();
            settings_.automatic_chat_region = true;
            settings_.ghost_reticle.preferred_arc = wardogs::Arc::low;
            sync_ghost_solution();
            handle_hotkey(5);
            const auto sph_target_before_impact = target_;
            const auto sph_history_before_impact = history_;
            const auto sph_samples_before_impact = continuous_calibration_
                ? continuous_calibration_->sample_count() : 0U;
            auto failed_impact_event = map_event;
            ++failed_impact_event.x;
            start_map_ocr(failed_impact_event, false, OcrAction::calibration_impact);
            check("native_SPH2_early_map_impact_failure_restores_guidance_for_repeat", !busy_ && !pending_ocr_ &&
                  !ocr_hold_ && low_result_ && high_result_ && target_ == sph_target_before_impact &&
                  history_ == sph_history_before_impact &&
                  (continuous_calibration_ ? continuous_calibration_->sample_count() : 0U) ==
                      sph_samples_before_impact);
            start_map_ocr(map_event, false, OcrAction::calibration_impact, true);
            const bool impact_cancel_cursor_moved = SetCursorPos(map_cursor.x + 1, map_cursor.y) != 0;
            wait_for_ocr();
            check("native_SPH2_cancelled_map_retry_restores_same_shot_guidance", impact_cancel_cursor_moved &&
                  !busy_ && !pending_ocr_ && !ocr_hold_ && low_result_ && high_result_ &&
                  target_ == sph_target_before_impact && history_ == sph_history_before_impact &&
                  (continuous_calibration_ ? continuous_calibration_->sample_count() : 0U) == sph_samples_before_impact);
            (void)SetCursorPos(map_cursor.x, map_cursor.y);
            handle_hotkey(4);
            check("native_SPH2_AltI_uses_map_capture_with_immutable_high_arc", busy_ && ocr_hold_ &&
                  !pending_ocr_ && target_ == sph_target_before_impact);
            wait_for_ocr();
            check("native_SPH2_map_impact_records_without_chat_or_target_change", !busy_ && !pending_ocr_ &&
                  !ocr_hold_ && continuous_calibration_ &&
                  continuous_calibration_->sample_count() == sph_samples_before_impact + 1U &&
                  target_ == sph_target_before_impact && history_ == sph_history_before_impact &&
                  effective_vehicle_arc() == wardogs::Arc::high && continuous_impact_->text().isEmpty() &&
                  low_result_ && high_result_);
            pinned_window_->set_locked(true);
            handle_hotkey(6);
            check("native_unlock_hotkey_opens_pinned_controls", !pinned_window_->is_locked());
            handle_hotkey(7);
            check("native_return_hotkey_restores_main_without_changing_SPH2_base", isVisible() &&
                  !pinned_mode_ && base_ == wardogs::Point{85, 105} && target_ == sph_target_before_impact);
            exit_game_mode();
            settings_.automatic_chat_region = true;
            settings_.backend = manual_backend;
        }
        const QSize previous_size = size();
        const bool previous_vehicle_mode = vehicle_mode_;
        for (const bool test_vehicle : {false, true}) {
            if (vehicle_mode_ != test_vehicle) toggle_mode();
            QApplication::processEvents();
            resize(640, 500);
            QApplication::processEvents();
            QApplication::processEvents();
            const auto* coordinates = findChild<QGroupBox*>(QStringLiteral("coordinatesGroup"));
            const auto* scroll = findChild<QScrollArea*>(QStringLiteral("mainContentScroll"));
            const auto fits_group = [](const QWidget* child, const QWidget* group) {
                return child && group && group->rect().contains(
                    QRect(child->mapTo(group, QPoint{}), child->size()));
            };
            const bool inputs_fit = coordinates &&
                coordinates->height() >= coordinates->minimumSizeHint().height() &&
                fits_group(base_summary_, coordinates) && fits_group(target_summary_, coordinates) &&
                fits_group(base_input_, coordinates) && fits_group(target_input_, coordinates) &&
                base_input_->height() >= base_input_->minimumSizeHint().height() &&
                target_input_->height() >= target_input_->minimumSizeHint().height();
            const auto* results = test_vehicle ? vehicle_result_group_ : mortar_result_group_;
            const bool results_fit = results->height() >= results->minimumSizeHint().height() &&
                (test_vehicle
                    ? fits_group(low_solution_, results) && fits_group(high_solution_, results)
                    : fits_group(distance_, results) && fits_group(bearing_, results) && fits_group(mortar_mil_, results));
            check(test_vehicle ? "compact_SPH2_sections_not_clipped" : "compact_L81_sections_not_clipped",
                  inputs_fit && results_fit);
            check(test_vehicle ? "compact_SPH2_scrolls" : "compact_L81_scrolls",
                  scroll && scroll->widget()->height() > scroll->viewport()->height() &&
                  scroll->verticalScrollBar()->maximum() > 0);
            check(test_vehicle ? "compact_SPH2_status_stays_visible" : "compact_L81_status_stays_visible",
                  rect().contains(QRect(status_->mapTo(this, QPoint{}), status_->size())));
            set_status(wardogs::i18n::text(QStringLiteral("Навесная · Стрельбище: расчёт готов.\n"
                                      "Alt+I — распознать разрыв и учесть поправку для следующего выстрела.")));
            QApplication::processEvents();
            QApplication::processEvents();
            check(test_vehicle ? "compact_SPH2_multiline_status_not_clipped" : "compact_L81_multiline_status_not_clipped",
                  status_->hasHeightForWidth() &&
                  status_->height() >= status_->heightForWidth(status_->width()) &&
                  rect().contains(QRect(status_->mapTo(this, QPoint{}), status_->size())));
        }
        if (vehicle_mode_ != previous_vehicle_mode) toggle_mode();
        QApplication::processEvents();
        const auto original_language = settings_.language;
        const auto language_index = [](wardogs::UiLanguage value) { return value == wardogs::UiLanguage::english ? 1 : 0; };
        const auto recorded_base = base_;
        const auto recorded_target = target_;
        const auto recorded_history = history_;
        const auto recorded_epoch = input_epoch_;
        const auto recorded_map = current_game_map_;
        const auto recorded_arc = effective_vehicle_arc();
        for (int iteration = 0; iteration < 4; ++iteration) {
            language_selector_->setCurrentIndex(iteration % 2 == 0 ? 1 : 0);
            QApplication::processEvents();
            check("language_switch_preserves_calculation_state",
                base_ == recorded_base && target_ == recorded_target && history_ == recorded_history &&
                input_epoch_ == recorded_epoch && current_game_map_ == recorded_map &&
                effective_vehicle_arc() == recorded_arc);
        }
        language_selector_->setCurrentIndex(1);
        target_input_->setText(QStringLiteral("84 83"));
        manual_target();
        check("english_new_result_uses_meters",
            distance_->text().endsWith(QStringLiteral(" m")) &&
            !raw_result_->text().contains(QRegularExpression(QStringLiteral("\\p{Cyrillic}"))));
        copy_solution();
        check("english_clipboard_fully_localized",
            QApplication::clipboard()->text().contains(QStringLiteral("Gun")) &&
            !QApplication::clipboard()->text().contains(QRegularExpression(QStringLiteral("\\p{Cyrillic}"))));
        for (int worker_language : {0, 1}) {
            language_selector_->setCurrentIndex(worker_language);
            OcrMessage queued_review;
            queued_review.action = OcrAction::target;
            queued_review.success = true;
            queued_review.force_review = true;
            queued_review.input_epoch = input_epoch_;
            queued_review.point = {84, 83};
            queued_review.text = L"x84, y83";
            queued_review.evidence_review_reason = QStringLiteral("текст координат обрезан у края");
            language_selector_->setCurrentIndex(1 - worker_language);
            finish_ocr(std::move(queued_review));
            check("queued_ocr_review_uses_language_at_completion",
                pending_ocr_ && ocr_review_reason_->text().contains(
                    wardogs::i18n::text(QStringLiteral("текст координат обрезан у края"))) &&
                (settings_.language == wardogs::UiLanguage::russian ||
                    !ocr_review_reason_->text().contains(QRegularExpression(QStringLiteral("\\p{Cyrillic}")))));
            discard_ocr_review();
        }
        language_selector_->setCurrentIndex(1);
        OcrMessage language_review;
        language_review.action = OcrAction::target; language_review.success = true;
        language_review.input_epoch = input_epoch_; language_review.point = {84, 83};
        language_review.text = L"x81.25, y83.50\nx84.00, y83.00";
        language_review.assessment = wardogs::assess_ocr_result({language_review.text, 0.92F, 0.62F});
        finish_ocr(std::move(language_review));
        const auto entered_review = QStringLiteral("84.123456 83.987654");
        ocr_candidates_->setCurrentText(entered_review);
        const auto review_epoch = input_epoch_;
        language_selector_->setCurrentIndex(0);
        language_selector_->setCurrentIndex(1);
        check("language_switch_preserves_pending_ocr_and_entered_coordinates",
            pending_ocr_.has_value() && ocr_hold_ && input_epoch_ == review_epoch &&
            ocr_candidates_->currentText() == entered_review && !copy_button_->isEnabled());
        discard_ocr_review();
        language_selector_->setCurrentIndex(language_index(original_language));
        // Exercise the planning callbacks against the actual main-window state,
        // including stale OCR epochs, out-of-range cards and gun restoration.
        if (vehicle_mode_) toggle_mode();
        terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(wardogs::GameMap::training)));
        map_confirmed_ = true;
        ocr_hold_ = false;
        accept_manual_base({0, 0});
        accept_manual_target({5, 0});
        QTemporaryDir planning_storage;
        if (!planning_storage.isValid()) throw std::runtime_error("Unable to create isolated planning fixture directory");
        {
            PlanningDialog planning([this] { return planning_context(); },
                [this](auto kind, auto point, auto map, auto weapon) {
                    apply_planning_point(kind, point, map, weapon);
                }, this, std::filesystem::path(planning_storage.path().toStdWString()));
            check("planning_entry_is_available", planning_storage.isValid() &&
                  findChild<QPushButton*>(QStringLiteral("planningButton")));
            const auto press = [&](const char* name) {
                if (auto* button = planning.findChild<QPushButton*>(QString::fromUtf8(name))) button->click();
                QApplication::processEvents();
            };
            const auto epoch = input_epoch_;
            OcrMessage planning_stale_ocr;
            planning_stale_ocr.action = OcrAction::target;
            planning_stale_ocr.input_epoch = epoch;
            planning_stale_ocr.point = {4, 4};
            pending_ocr_ = planning_stale_ocr;
            press("correctRight");
            check("planning_correction_uses_gun_frame_and_invalidates_old_ocr",
                target_ && std::abs(target_->x - 5) < 1e-12 &&
                std::abs(target_->y + .1) < 1e-12 && input_epoch_ > epoch &&
                !pending_ocr_ && mortar_mil_result_ && history_.front() == *target_);
            const wardogs::Point precise{std::nextafter(0.1234567890123456, 1.0), -0.0};
            accept_manual_base(precise);
            planning.refresh();
            auto* name = planning.findChild<QLineEdit*>(QStringLiteral("missionName"));
            name->setText(QStringLiteral("CI exact gun"));
            press("saveFiringPosition");
            accept_manual_base({1, 1});
            accept_manual_target({5, 1});
            planning.refresh();
            auto* saved = planning.findChild<QListWidget*>(QStringLiteral("savedFireMissions"));
            saved->setCurrentRow(0);
            continuous_calibration_.emplace(base_, wardogs::PlatformCalibration{wardogs::identity_rotation(), 0.0});
            press("restoreFireMission");
            check("planning_restore_preserves_exact_gun_and_clears_target_and_calibration",
                base_ == precise && std::signbit(base_.y) && !target_ && !continuous_calibration_ &&
                !mortar_mil_result_ && !low_result_ && !high_result_);
            accept_manual_base({0, 0});
            accept_manual_target({6.7, 0});
            planning.refresh();
            planning.findChild<QComboBox*>(QStringLiteral("correctionStep"))->setCurrentIndex(3);
            press("correctAdd");
            check("planning_out_of_range_correction_hides_previous_mil",
                target_ && std::abs(target_->x - 7.7) < 1e-12 &&
                !mortar_mil_result_ && mortar_mil_->text() == wardogs::i18n::text(QStringLiteral("Вне диапазона")));
            bool wrong_map_rejected = false;
            try { apply_planning_point(wardogs::FireMissionKind::target, {5, 0},
                                      wardogs::GameMap::other, wardogs::AnalysisWeapon::l81); }
            catch (const std::invalid_argument&) { wrong_map_rejected = true; }
            check("planning_owner_rechecks_confirmed_map", wrong_map_rejected && target_->x > 7.6);
        }
        OcrMessage automatic_base;
        automatic_base.success = true;
        automatic_base.action = OcrAction::base;
        automatic_base.point = {80, 80};
        automatic_base.text = L"x80.00 y80.00";
        automatic_base.assessment = wardogs::assess_ocr_result({automatic_base.text, 0.99F, 0.99F});
        automatic_base.input_epoch = input_epoch_;
        automatic_base.calibration_epoch = calibration_epoch_;
        finish_ocr(automatic_base);
        check("automatic_base_acceptance_is_exercised_before_log_audit",
              base_set_ && base_ == automatic_base.point && !target_ && !pending_ocr_ && !ocr_hold_);
        resize(previous_size);
        QApplication::processEvents();
        QApplication::clipboard()->setMimeData(previous_clipboard.release());
        check("battle_diagnostics_flush_while_application_is_open", wardogs::flush_session_log());
        QFile diagnostic_log(QString::fromStdWString(wardogs::active_log_path().wstring()));
        const bool log_readable = diagnostic_log.open(QIODevice::ReadOnly);
        const auto log_bytes = log_readable ? diagnostic_log.readAll() : QByteArray{};
        check("battle_diagnostics_use_separate_diagnostic_file", log_readable &&
              wardogs::active_log_path().filename() == L"diagnostic.log");
        for (const auto* event : {"coordinates.accepted action=base source=manual",
                                 "coordinates.accepted action=target source=history",
                                 "coordinates.accepted action=base source=planning",
                                 "coordinates.accepted action=base source=ocr_auto",
                                 "coordinates.accepted action=target source=ocr_confirmed",
                                 "ocr.review_required", "ocr.review_confirmed", "ocr.review_cancelled",
                                 "weapon.selected", "guidance.arc_selected", "continuous.impact_recorded",
                                 "continuous.cleared", "solution.l81", "terrain.solution",
                                 "low_available=0 high_available=1", "selected_arc=unavailable"}) {
            const auto name = std::string("battle_log_contains_") + event;
            check(name.c_str(), log_bytes.contains(event));
        }
        return {{QStringLiteral("passed"), passed}, {QStringLiteral("checks"), checks},
                {QStringLiteral("version"), QStringLiteral(WARDOGS_VERSION)},
                {QStringLiteral("boundary"), QStringLiteral("Diagnostic user paths; live game focus/fullscreen/hits not simulated")}};
    }

protected:
    void closeEvent(QCloseEvent* event) override {
        closing_ = true;
        advance_input_epoch();
        if (mouse_timer_) mouse_timer_->stop();
        unregister_hotkeys();
        mouse_listener_.stop();
        if (ghost_window_) ghost_window_->hide();
        if (pinned_window_) pinned_window_->hide();
        if (tray_) tray_->hide();
        if (worker_.joinable()) { worker_.request_stop(); worker_.join(); }
        event->accept();
        QApplication::quit();
    }

    void resizeEvent(QResizeEvent* event) override {
        QMainWindow::resizeEvent(event);
        if (tools_layout_) {
            const bool narrow = width() < 780;
            for (auto* button : {mode_button_, game_button_, pin_button_, ghost_button_, pause_button_}) tools_layout_->removeWidget(button);
            tools_layout_->addWidget(mode_button_, 0, 0);
            tools_layout_->addWidget(game_button_, 0, 1);
            tools_layout_->addWidget(pin_button_, narrow ? 1 : 0, narrow ? 0 : 2);
            tools_layout_->addWidget(ghost_button_, narrow ? 1 : 0, narrow ? 1 : 3);
            tools_layout_->addWidget(pause_button_, narrow ? 1 : 0, narrow ? 2 : 4);
        }
        if (workspace_layout_) {
            const bool compact = width() < 900;
            workspace_layout_->setDirection(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
            if (side_panel_) side_panel_->setMaximumWidth(compact ? QWIDGETSIZE_MAX : 290);
        }
    }

    bool nativeEvent(const QByteArray& event_type, void* message,
                     qintptr* result) override {
        if (handle_frameless_native_event(this, message, result)) return true;
        return QMainWindow::nativeEvent(event_type, message, result);
    }

private:
    wardogs::AppSettings settings_{};
    QJsonObject clipboard_copy_diagnostics_;
    wardogs::Point base_{};
    bool base_set_{};
    bool base_capture_pending_{};
    bool diagnostic_{};
    wardogs::updates::Controller* updates_{};
    bool closing_{};
    bool selecting_{};
    bool game_mode_{};
    std::uint64_t input_epoch_{1};
    QString startup_error_;
    std::deque<wardogs::Point> history_;
    std::optional<wardogs::Point> target_;
    std::optional<OcrMessage> pending_ocr_;
    std::optional<CapturedOcrJob> queued_map_job_;
    // A second, independently captured frame for this request. Unlike
    // queued_map_job_ it must never supersede the first frame's evidence.
    std::optional<CapturedOcrJob> frozen_map_job_;
    std::optional<wardogs::MiddleMouseEvent> map_retry_event_;
    unsigned map_retry_count_{};
    wardogs::MapCaptureConsensus map_consensus_;
    wardogs::MapCaptureFrameEvidence map_frame_evidence_;
    std::optional<OcrMessage> map_best_result_;
    std::optional<OcrMessage> map_request_context_;
    OcrAction map_retry_action_{OcrAction::target};
    std::optional<RECT> map_request_client_;
    std::optional<std::chrono::steady_clock::time_point> map_requested_at_;
    bool ocr_hold_{};
    wardogs::TerrainDiscovery terrain_discovery_;
    std::unique_ptr<wardogs::TerrainTaskRunner> terrain_tasks_;
    std::unique_ptr<wardogs::TerrainSyncController> terrain_sync_;
    bool terrain_syncing_{};
    std::uint64_t terrain_generation_{};
    bool terrain_loading_{};
    bool terrain_importing_{};
    bool enter_game_after_terrain_{};
    bool terrain_had_data_{};
    bool terrain_different_map_{};
    std::unique_ptr<wardogs::TerrainPackage> terrain_;
    std::optional<wardogs::InstalledTerrainMap> terrain_map_;
    wardogs::GameMap current_game_map_{wardogs::GameMap::unselected};
    bool map_confirmed_{};
    std::optional<wardogs::ContinuousCalibration> continuous_calibration_;
    std::optional<wardogs::ImpactFeedback> last_impact_feedback_;
    std::optional<bool> continuous_source_hud_;
    double last_impact_consistency_{};
    std::array<std::pair<double,double>, 2> active_aim_offsets_{};
    QLabel *fire_control_summary_{}, *terrain_assistance_{};
    QLabel *fire_control_compact_{}, *next_step_{};
    std::array<QLabel*, 3> workflow_steps_{};
    QToolButton *session_toggle_{}, *fire_details_toggle_{};
    QWidget* fire_details_{};
    QPushButton *fire_control_reset_{};
    struct AnalysisCache {
        wardogs::Point base, target;
        wardogs::GameMap map;
        const wardogs::TerrainPackage* terrain;
        std::array<std::optional<wardogs::FiringAnalysis>, 2> arcs;
        wardogs::Sph2HeightPolicy height_policy;
    };
    std::optional<AnalysisCache> automatic_analysis_;
    QString recent_history_error_;
    std::uint64_t calibration_epoch_{};
    const std::string session_id_{QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString()};
    std::uint64_t accuracy_station_generation_{1};
    std::string accuracy_station_id_{session_id_ + ":1"};
    std::unique_ptr<wardogs::AccuracyObservationWriter> accuracy_writer_;
    bool accuracy_storage_warning_{};
    std::uint64_t observation_sequence_{};
    std::uint64_t command_sequence_{};
    std::array<std::string, 2> command_ids_{};
    std::optional<wardogs::CaptureRegion> region_;
    std::wstring last_capture_monitor_;
    std::unique_ptr<wardogs::RapidOcr> rapid_;
    std::mutex rapid_initialization_;
    std::jthread rapid_warmup_;
    std::unique_ptr<wardogs::WindowsOcr> windows_;
    wardogs::GlobalHotkeyListener hotkey_listener_;
    wardogs::GameHelperRunner game_helper_;
    wardogs::ReloadHelperRunner reload_helper_;
    wardogs::ReloadTrigger reload_trigger_;
    HWND reload_trigger_window_{};
    bool reload_cycle_started_{};
    bool reload_diagnostics_armed_{};
    std::shared_ptr<ReloadCaptureContext> reload_capture_context_;
    wardogs_ui::ReloadRegionTracker reload_region_tracker_;
    std::atomic_bool reload_diagnostics_saving_{false};
    std::jthread reload_diagnostics_writer_;
    bool displayed_reload_waiting_{};
    wardogs::ReloadHelperState displayed_reload_state_{wardogs::ReloadHelperState::stopped};
    int displayed_reload_count_{};
    wardogs::GameHelperMode last_started_helper_{wardogs::GameHelperMode::none};
    wardogs::GameHelperMode displayed_helper_mode_{wardogs::GameHelperMode::none};
    wardogs::GameHelperStopReason displayed_helper_reason_{wardogs::GameHelperStopReason::none};
    std::string displayed_helper_error_;
    QTimer* game_helper_status_timer_{};
    QTimer* reload_trigger_timer_{};
    QPushButton *helpers_button_{}, *stop_helpers_button_{};
    wardogs::GlobalMouseListener mouse_listener_;
    std::atomic_uint64_t hotkey_listener_epoch_{};
    std::atomic_uint64_t mouse_listener_epoch_{};
    wardogs::Hotkey pause_hotkey_{wardogs::parse_hotkey(L"Ctrl+Alt+P")};
    bool application_paused_{};
    std::uint64_t paused_capture_floor_{};
    QTimer* mouse_timer_{};
    QSystemTrayIcon* tray_{};
    std::uint64_t pending_mouse_epoch_{};
    HANDLE show_event_{};
    QWinEventNotifier *unlock_notifier_{}, *show_notifier_{};
    HANDLE unlock_event_{};
    std::jthread worker_;
    QTimer* hud_freshness_timer_{};
    bool hud_busy_{};
    wardogs::ShotObservationSession observed_shots_;
    std::optional<wardogs::ShotEvidenceContext> hud_context_;
    std::uint64_t hud_epoch_{};
    std::uint64_t hud_frame_sequence_{};
    std::uintptr_t hud_window_{};
    std::optional<wardogs::SphHudReading> hud_reading_;
    std::uint64_t hud_reading_at_ms_{};
    std::optional<wardogs::Point> hud_reading_target_;
    std::uint64_t hud_reading_epoch_{};
    std::atomic_bool busy_{false};
    SelectionOverlay selector_;
    std::unique_ptr<PinnedResultWindow> pinned_window_;
    std::unique_ptr<GhostReticleWindow> ghost_window_;
    std::optional<wardogs::CorrectedSolution> low_result_;
    std::optional<wardogs::CorrectedSolution> high_result_;
    std::optional<double> mortar_mil_result_;
    bool vehicle_mode_{};
    bool pinned_mode_{};
    bool ghost_enabled_{};
    bool failure_state_{};
    QFrame* app_frame_{};
    QGridLayout* tools_layout_{};
    QBoxLayout* workspace_layout_{};
    QWidget* side_panel_{};
    DirectionPlot* direction_plot_{};
    QComboBox* history_selector_{};
    QComboBox* language_selector_{};
    QPushButton *game_button_{}, *copy_button_{}, *pause_button_{};
    QToolButton* calibration_toggle_{};
    QLabel* readiness_{};
    QLabel *quick_guide_{}, *quick_state_{};
    QToolButton* manual_toggle_{};
    QLabel *base_summary_{}, *target_summary_{}, *distance_{}, *bearing_{},
        *mortar_mil_{};
    QLabel *raw_result_{}, *engine_summary_{}, *region_summary_{}, *ocr_text_{}, *status_{};
    QGroupBox* ocr_review_{};
    QLabel* ocr_review_reason_{};
    QComboBox* ocr_candidates_{};
    QLabel *terrain_summary_{}, *calibration_summary_{}, *vehicle_note_{};
    QLineEdit *base_input_{}, *target_input_{};
    QLineEdit *continuous_aim_{}, *continuous_impact_{};
    QPushButton *region_button_{}, *base_button_{}, *target_button_{},
        *quick_target_button_{};
    QPushButton *ghost_button_{}, *mode_button_{}, *pin_button_{},
        *calibration_ocr_{}, *calibration_manual_{}, *continuous_arc_{},
        *clear_continuous_{};
    QComboBox *terrain_selector_{};
    QPushButton *confirm_map_{}, *import_terrain_{};
    QGroupBox *terrain_group_{}, *calibration_group_{}, *mortar_result_group_{},
        *vehicle_result_group_{};
    VehicleSolutionWidget *low_solution_{}, *high_solution_{};

    bool require_game_integration(bool allow_paused = false) {
        if (application_paused_ && !allow_paused) {
            set_status(wardogs::i18n::text(QStringLiteral("Захват на паузе · возобновить: %1"))
                .arg(qtext(pause_hotkey_.display)));
            return false;
        }
        if (diagnostic_ || settings_.game_integration_enabled) return true;
        set_status(wardogs::i18n::text(QStringLiteral("Включите захват: Настройки → Основные → отключите «Только ручной ввод». Разрешение BULKHEAD не подтверждено.")), true);
        return false;
    }

    void discard_ocr_review() {
        if (pending_ocr_)
            wardogs::log_info(std::string("ocr.review_discarded action=") +
                action_name(pending_ocr_->action) + " epoch=" + std::to_string(input_epoch_));
        pending_ocr_.reset();
        if (ocr_review_) ocr_review_->hide();
    }

    void advance_input_epoch(bool preserve_review = false) {
        ++input_epoch_;
        queued_map_job_.reset();
        frozen_map_job_.reset();
        map_retry_event_.reset();
        map_consensus_ = {};
        map_frame_evidence_ = {};
        map_best_result_.reset();
        map_request_context_.reset();
        map_request_client_.reset();
        map_requested_at_.reset();
        if (mouse_timer_) mouse_timer_->stop();
        if (preserve_review && pending_ocr_) pending_ocr_->input_epoch = input_epoch_;
        else discard_ocr_review();
    }

    bool impact_snapshot_matches(const OcrMessage& context) const {
        return context.action == OcrAction::calibration_impact &&
            context.input_epoch == input_epoch_ && context.calibration_epoch == calibration_epoch_ &&
            map_confirmed_ && vehicle_mode_ && base_set_ && target_ && !base_capture_pending_ &&
            context.impact_target && *context.impact_target == *target_ && context.impact_firing &&
            context.impact_firing->target == *target_;
    }

    bool replace_review_for_capture(OcrAction action, OcrMessage& context) {
        if (!pending_ocr_) return true;
        if (pending_ocr_->action == OcrAction::base && action != OcrAction::base) {
            set_status(wardogs::i18n::text(QStringLiteral("Сначала завершите чтение нового орудия или отклоните его захват")), true);
            return false;
        }
        if (action == OcrAction::calibration_impact && pending_ocr_->action != action) {
            set_status(wardogs::i18n::text(QStringLiteral("Сначала подтвердите или отклоните предыдущий захват")), true);
            return false;
        }
        const auto previous = *pending_ocr_;
        if (action == OcrAction::calibration_impact && !impact_snapshot_matches(previous)) {
            advance_input_epoch();
            ocr_hold_ = true;
            clear_result(wardogs::i18n::text(QStringLiteral("Наводка недоступна · заново задайте цель SPH-2")));
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Исходные данные изменились. Захватите координаты заново.")), true);
            return false;
        }
        // Retaking an optional impact retains the original displayed shot,
        // never its unconfirmed coordinate, assessment or confirmation flag.
        context = {};
        context.action = action;
        if (action == OcrAction::calibration_impact) {
            context.impact_target = previous.impact_target;
            context.impact_firing = previous.impact_firing;
            context.impact_computed = previous.impact_computed;
            context.impact_observation_id = previous.impact_observation_id;
            context.impact_command_id = previous.impact_command_id;
            context.impact_hud_reservation = previous.impact_hud_reservation;
        }
        wardogs::log_info(std::string("ocr.review_replaced previous_action=") + action_name(previous.action) +
            " action=" + action_name(action) + " epoch=" + std::to_string(input_epoch_));
        advance_input_epoch();
        context.input_epoch = input_epoch_;
        context.calibration_epoch = calibration_epoch_;
        ocr_hold_ = true;
        clear_result(wardogs::i18n::text(QStringLiteral("Распознавание нового захвата · предыдущая наводка скрыта")));
        update_readiness();
        set_status(wardogs::i18n::text(QStringLiteral("Предыдущая проверка отменена · считываю координаты заново")));
        return true;
    }

    void confirm_ocr() {
        if (!pending_ocr_) return;
        if (pending_ocr_->input_epoch != input_epoch_ ||
            (pending_ocr_->action == OcrAction::calibration_impact &&
             pending_ocr_->calibration_epoch != calibration_epoch_)) {
            discard_ocr_review();
            set_status(wardogs::i18n::text(QStringLiteral("Исходные данные изменились. Захватите координаты заново.")), true);
            return;
        }
        try {
            auto message = *pending_ocr_;
            message.point = wardogs::parse_manual_coordinate(ocr_candidates_->currentText().toStdWString());
            if (message.action == OcrAction::target)
                (void)wardogs::calculate_shot(base_, message.point);
            message.confirmed = true;
            log_coordinate_event("ocr.review_confirmed", action_name(message.action),
                                 "user", message.point);
            discard_ocr_review();
            ocr_hold_ = false;
            finish_ocr(std::move(message));
        } catch (const std::exception& error) {
            set_status(wardogs::i18n::text(QStringLiteral("Проверьте координаты: ")) + error_text(error), true);
        }
    }

    void cancel_ocr_review() {
        if (!pending_ocr_) return;
        log_coordinate_event("ocr.review_cancelled", action_name(pending_ocr_->action),
                             "user", pending_ocr_->point);
        if (pending_ocr_->action == OcrAction::base) base_capture_pending_ = false;
        advance_input_epoch();
        ocr_hold_ = false;
        if (target_ && base_set_) show_result(*target_);
        update_readiness();
        set_status(wardogs::i18n::text(QStringLiteral("Захват отклонён. Восстановлен предыдущий расчёт.")));
    }

    void update_game_button() {
        if (!game_button_) return;
        if (game_mode_) game_button_->setText(wardogs::i18n::text(QStringLiteral("Вернуться · ")) + qtext(settings_.exit_game_mode_hotkey));
        else game_button_->setText(!settings_.game_integration_enabled
            ? wardogs::i18n::text(QStringLiteral("Игровые функции"))
            : map_confirmed_ ? wardogs::i18n::text(QStringLiteral("В игру"))
                             : wardogs::i18n::text(QStringLiteral("Подтвердить карту и в игру")));
    }

    void remember_accepted_point(wardogs::FireMissionKind kind, wardogs::Point point) {
        if (diagnostic_ || !map_confirmed_) return;
        try {
            wardogs::FireMissionRepository repository(wardogs::recent_fire_missions_path());
            (void)repository.remember(current_game_map_, vehicle_mode_ ? wardogs::FireMissionWeapon::sph2
                                                                      : wardogs::FireMissionWeapon::l81,
                                      kind, point);
            recent_history_error_.clear();
        } catch (const std::exception& error) {
            recent_history_error_ = QString::fromUtf8(error.what());
            wardogs::log_warning("history.accepted_point_save_failed error=" + std::string(error.what()));
        }
    }

    wardogs::Sph2HeightPolicy sph2_height_policy() const noexcept {
        if (continuous_calibration_) return continuous_calibration_->height_policy();
        return settings_.sph2_low_height_model
            ? wardogs::Sph2HeightPolicy::retained_approximation
            : wardogs::Sph2HeightPolicy::empirical_flat_low;
    }

    void refresh_sph2_height_policy() {
        automatic_analysis_.reset();
        invalidate_corrections();
        if (vehicle_mode_ && base_set_ && target_ && map_confirmed_ && !ocr_hold_ && !base_capture_pending_)
            (void)show_result(*target_);
    }

    void cache_automatic_analysis(const wardogs::Shot& shot) {
        if (automatic_analysis_ && automatic_analysis_->base == shot.base &&
            automatic_analysis_->target == shot.target && automatic_analysis_->map == current_game_map_ &&
            automatic_analysis_->terrain == terrain_.get() &&
            automatic_analysis_->height_policy == sph2_height_policy()) return;
        AnalysisCache cache{shot.base, shot.target, current_game_map_, terrain_.get(), {}, sph2_height_policy()};
        for (std::size_t index = 0; index < 2; ++index) {
            try {
                wardogs::FiringAnalysisRequest request;
                request.weapon = wardogs::AnalysisWeapon::sph2;
                request.sph2_height_policy = sph2_height_policy();
                request.arc = index == 0 ? wardogs::Arc::low : wardogs::Arc::high;
                request.base = shot.base; request.target = shot.target;
                if (terrain_) request.terrain = [this](wardogs::Point point) { return terrain_->height_at(point); };
                // No assumed gravity, speed, flight time, or Alt+I timestamp.
                cache.arcs[index] = wardogs::analyze_firing(request);
            } catch (const std::exception& error) {
                wardogs::log_warning("analysis.automatic_failed error=" + std::string(error.what()));
            }
        }
        automatic_analysis_ = std::move(cache);
    }

    void update_fire_control() {
        if (!fire_control_summary_) return;
        const auto arc = effective_vehicle_arc();
        const bool ready = map_confirmed_ && base_set_ && target_ && arc &&
                           !base_capture_pending_ && !ocr_hold_;
        fire_control_reset_->setEnabled(has_calibration_data());
        bool correction_provisional = false;
        std::optional<wardogs::ObservationAssessment> prediction_assessment;
        QString text;
        if (!ready) text = wardogs::i18n::text(QStringLiteral("Подтвердите карту, задайте орудие и цель. Пристрелка появится после первого наблюдения попадания."));
        else {
            text = wardogs::i18n::text(QStringLiteral("Наблюдений: %1 · %2 у попадания — автоматическая поправка, цель остаётся на месте."))
                .arg(continuous_calibration_ ? continuous_calibration_->sample_count() : 0U)
                .arg(qtext(settings_.impact_hotkey));
            if (last_impact_feedback_ && last_impact_feedback_->target == *target_ && last_impact_feedback_->arc == *arc) {
                const auto& feedback = *last_impact_feedback_;
                const auto signed_value = [](double value, int precision = 1) {
                    if (std::abs(value) < 0.05) value = 0.0;
                    return (value > 0.0 ? QStringLiteral("+") : QString{}) + QString::number(value, 'f', precision);
                };
                text += wardogs::i18n::text(QStringLiteral("\nПоследний промах: %1 м · вправо + / влево −: %2 м · перелёт + / недолёт −: %3 м."))
                    .arg(QString::number(feedback.miss_m, 'f', 0), signed_value(feedback.right_m), signed_value(feedback.far_m));
                text += wardogs::i18n::text(QStringLiteral("\nУчтённое изменение: азимут %1° · MIL %2 · по таблице %3 м."))
                    .arg(signed_value(feedback.bearing_change_deg), signed_value(feedback.mil_change), signed_value(feedback.table_range_change_m));
                if (last_impact_consistency_ < 0.35)
                    text += wardogs::i18n::text(QStringLiteral("\nНаблюдения расходятся: точность поправки ограничена."));
            }
            if (continuous_calibration_) {
                const auto assessment = continuous_calibration_->assess(*target_, *arc, target_height_delta(*target_));
                prediction_assessment = assessment;
                correction_provisional = assessment.provisional &&
                    (assessment.local_observation_count > 0 || assessment.range_prediction_applied);
                text += wardogs::i18n::text(QStringLiteral("\nРядом с целью: %1 наблюдений · учтено: %2."))
                    .arg(assessment.local_observation_count).arg(assessment.accepted_observation_count);
                if (assessment.local_observation_count > 0)
                    text += assessment.provisional
                        ? wardogs::i18n::text(QStringLiteral("\nПоправка предварительная: нужна серия согласованных попаданий."))
                        : wardogs::i18n::text(QStringLiteral("\nПоправка уточнена по серии попаданий."));
                if (assessment.scatter_available)
                    text += wardogs::i18n::text(QStringLiteral("\nРазброс оценок поправки ≈%1 м; это не вероятность попадания."))
                        .arg(assessment.empirical_scatter_m, 0, 'f', 1);
                if (assessment.bearing_prediction_applied)
                    text += wardogs::i18n::text(QStringLiteral("\nАзимут заранее уточнён по %1 разным целям этой стоянки. Проверочная ошибка боковой модели ≈%2 м; это не радиус попадания. После поворота орудия заново задайте его позицию."))
                        .arg(assessment.bearing_prediction_target_count)
                        .arg(assessment.bearing_prediction_residual_m, 0, 'f', 1);
                if (assessment.range_prediction_applied)
                    text += wardogs::i18n::text(QStringLiteral("\nMIL заранее уточнён по %1 разным целям этой стоянки. Проверочная ошибка по таблице ≈%2 м; прогноз предварительный."))
                        .arg(assessment.range_prediction_target_count)
                        .arg(assessment.range_prediction_residual_m, 0, 'f', 1);
            }
            text += wardogs::i18n::text(QStringLiteral("\nПравее / левее — градусы азимута. Дальше / ближе — MIL: настильная + / −, навесная − / +."));
            if (has_calibration_data()) {
                const auto [bearing_offset,mil_offset] = active_aim_offsets_[*arc == wardogs::Arc::low ? 0U : 1U];
                text += wardogs::i18n::text(QStringLiteral("\nВ текущей команде учтено: азимут %1° · MIL %2. При смене цели или дуги влияние поправки может уменьшиться."))
                    .arg(bearing_offset,0,'f',1).arg(mil_offset,0,'f',1);
            }
        }
        fire_control_summary_->setText(text);
        if (fire_control_compact_) {
            QString compact = wardogs::i18n::text(QStringLiteral("Поправка необязательна · попадание: %1")).arg(qtext(settings_.impact_hotkey));
            if (prediction_assessment && prediction_assessment->bearing_prediction_applied)
                compact = wardogs::i18n::text(QStringLiteral("Азимут: прогноз по %1 целям · предварительно"))
                    .arg(prediction_assessment->bearing_prediction_target_count);
            if (prediction_assessment && prediction_assessment->range_prediction_applied)
                compact = wardogs::i18n::text(QStringLiteral("MIL: прогноз по %1 целям · предварительно"))
                    .arg(prediction_assessment->range_prediction_target_count);
            if (ready && last_impact_feedback_ && last_impact_feedback_->target == *target_ && last_impact_feedback_->arc == *arc) {
                const auto& feedback = *last_impact_feedback_;
                compact = wardogs::i18n::text(QStringLiteral("Промах %1 м · поправка уже учтена")).arg(feedback.miss_m, 0, 'f', 0);
                const auto [azimuth, mil] = active_aim_offsets_[*arc == wardogs::Arc::low ? 0U : 1U];
                compact += wardogs::i18n::text(QStringLiteral("\nАзимут %1° · MIL %2")).arg(azimuth, 0, 'f', 1).arg(mil, 0, 'f', 1);
                if (last_impact_consistency_ < 0.35)
                    compact += wardogs::i18n::text(QStringLiteral(" · наблюдения расходятся"));
                else if (correction_provisional)
                    compact += wardogs::i18n::text(QStringLiteral(" · предварительно"));
            }
            fire_control_compact_->setText(compact);
            fire_control_compact_->setToolTip(text);
        }
        terrain_assistance_->clear();
        if (!ready) return;
        if (!terrain_) {
            terrain_assistance_->setText(wardogs::i18n::text(QStringLiteral("Профиль земли не проверен: нет высот. Здания и препятствия не определяются.")));
            return;
        }
        const auto index = *arc == wardogs::Arc::low ? 0U : 1U;
        if (!automatic_analysis_ || !automatic_analysis_->arcs[index]) {
            terrain_assistance_->setText(wardogs::i18n::text(QStringLiteral("Оценка профиля земли недоступна.")));
            return;
        }
        const auto& analysis = *automatic_analysis_->arcs[index];
        QString ground;
        switch (analysis.clearance.status) {
        case wardogs::TerrainClearanceStatus::clear_at_samples:
            ground = wardogs::i18n::text(QStringLiteral("По приближённой модели пересечений земли в проверенных точках нет.")); break;
        case wardogs::TerrainClearanceStatus::blocked:
            ground = wardogs::i18n::text(QStringLiteral("Приближённая дуга пересекает землю на ≈%1 м от орудия."))
                .arg(analysis.clearance.first_blocked_distance_m.value_or(0.0), 0, 'f', 0);
            if (const auto& other = automatic_analysis_->arcs[1U - index];
                other && other->clearance.status == wardogs::TerrainClearanceStatus::clear_at_samples &&
                (*arc == wardogs::Arc::low ? high_result_.has_value() : low_result_.has_value()))
                ground += wardogs::i18n::text(QStringLiteral(" Проверьте другую траекторию через %1; она не переключается автоматически."))
                    .arg(qtext(settings_.ghost_arc_hotkey));
            break;
        case wardogs::TerrainClearanceStatus::incomplete:
            ground = wardogs::i18n::text(QStringLiteral("Профиль земли неполный: часть высот недоступна.")); break;
        default:
            ground = wardogs::i18n::text(QStringLiteral("Оценка профиля земли недоступна.")); break;
        }
        terrain_assistance_->setText(ground + wardogs::i18n::text(QStringLiteral("\nЭто номинальная модель без поправки попадания; здания и высота ствола не учтены.")));
    }

    void update_readiness() {
        update_pause_controls();
        update_game_button();
        update_fire_control();
        if (quick_state_)
            quick_state_->setText(base_set_
                ? wardogs::i18n::text(QStringLiteral("Орудие задано: ")) + qtext(wardogs::format_point(base_)) +
                    (base_capture_pending_ ? wardogs::i18n::text(QStringLiteral("\nНовое орудие ещё не прочитано · повторите %1 или проверьте захват.")).arg(qtext(settings_.base_hotkey))
                     : ocr_hold_ ? wardogs::i18n::text(QStringLiteral("\nНовый захват ещё не подтверждён · прежняя наводка скрыта."))
                     : target_ ? wardogs::i18n::text(QStringLiteral("\nЦель: ")) + qtext(wardogs::format_point(*target_))
                               : settings_.game_integration_enabled && settings_.middle_mouse_enabled
                                   ? wardogs::i18n::text(QStringLiteral("\nГотово. Ставьте отметки средней кнопкой на карте."))
                                   : settings_.game_integration_enabled
                                       ? wardogs::i18n::text(QStringLiteral("\nУкажите цель или нажмите «В игру»."))
                                       : wardogs::i18n::text(QStringLiteral("\nВведите координаты цели.")))
                : settings_.game_integration_enabled
                    ? wardogs::i18n::text(QStringLiteral("Орудие ещё не задано · M → ПКМ → Отметить координаты → ")) + qtext(settings_.base_hotkey)
                    : wardogs::i18n::text(QStringLiteral("Орудие ещё не задано · введите его координаты вручную.")));
        if (quick_state_ && !map_confirmed_)
            quick_state_->setText(wardogs::i18n::text(QStringLiteral("Сначала выберите и подтвердите текущую карту выше.")));
        else if (quick_state_ && vehicle_mode_ && target_ && !ocr_hold_ && !base_capture_pending_)
            quick_state_->setText(quick_state_->text() + QStringLiteral("\n") + sph2_workflow_hint());
        if (quick_state_ && !recent_history_error_.isEmpty()) quick_state_->setText(quick_state_->text() + QStringLiteral("\n") +
            wardogs::i18n::text(QStringLiteral("История не сохранена: ")) + wardogs::i18n::text(recent_history_error_));
        if (!readiness_) return;
        const auto capture = application_paused_ ? wardogs::i18n::text(QStringLiteral("Ⅱ Захват на паузе"))
            : !settings_.game_integration_enabled ? wardogs::i18n::text(QStringLiteral("○ Захват выключен"))
            : settings_.middle_mouse_enabled ? wardogs::i18n::text(QStringLiteral("✓ %1: чат · средняя кнопка: карта")).arg(qtext(settings_.base_hotkey))
                                             : wardogs::i18n::text(QStringLiteral("✓ Орудие: автопоиск в чате"));
        const bool guidance_ready = map_confirmed_ && base_set_ && !base_capture_pending_ && !ocr_hold_ &&
            (vehicle_mode_ ? low_result_.has_value() || high_result_.has_value() : mortar_mil_result_.has_value());
        const std::array<bool, 3> complete{map_confirmed_, base_set_ && !base_capture_pending_, guidance_ready};
        const std::array<QString, 3> labels{wardogs::i18n::text(QStringLiteral("Карта")),
            wardogs::i18n::text(QStringLiteral("Орудие")), wardogs::i18n::text(QStringLiteral("Цель"))};
        for (std::size_t index = 0; index < workflow_steps_.size(); ++index) {
            if (auto* step = workflow_steps_[index]) {
                step->setText((complete[index] ? QStringLiteral("✓ ") : QString::number(index + 1) + QStringLiteral(" · ")) + labels[index]);
                if (step->property("complete").toBool() != complete[index]) {
                    step->setProperty("complete", complete[index]);
                    step->style()->unpolish(step); step->style()->polish(step);
                }
            }
        }
        if (next_step_) {
            QString next;
            if (application_paused_) next = wardogs::i18n::text(QStringLiteral("Захват на паузе · возобновить: %1"))
                .arg(qtext(pause_hotkey_.display));
            else if (terrain_loading_) next = wardogs::i18n::text(QStringLiteral("Проверяю карту… Окно остаётся доступным."));
            else if (!map_confirmed_) next = wardogs::i18n::text(QStringLiteral("Выберите карту текущего матча и подтвердите её."));
            else if (busy_) next = wardogs::i18n::text(QStringLiteral("Считываю координаты…"));
            else if (ocr_hold_ || pending_ocr_) next = wardogs::i18n::text(QStringLiteral("Проверьте распознанные координаты или повторите захват."));
            else if (base_capture_pending_) next = wardogs::i18n::text(QStringLiteral("Повторите захват орудия: %1. Прежняя наводка скрыта.")).arg(qtext(settings_.base_hotkey));
            else if (!base_set_) next = settings_.game_integration_enabled
                ? wardogs::i18n::text(QStringLiteral("M → ПКМ у орудия → Mark Coordinates → %1")).arg(qtext(settings_.base_hotkey))
                : wardogs::i18n::text(QStringLiteral("Введите координаты орудия в блоке ниже."));
            else if (!target_) next = settings_.game_integration_enabled
                ? (settings_.middle_mouse_enabled
                    ? wardogs::i18n::text(QStringLiteral("На карте игры нажмите среднюю кнопку у цели."))
                    : wardogs::i18n::text(QStringLiteral("Захватите цель: %1. Или откройте «Ввод вручную».")).arg(qtext(settings_.target_hotkey)))
                : wardogs::i18n::text(QStringLiteral("Задайте координаты цели. Enter — рассчитать."));
            else next = guidance_ready ? wardogs::i18n::text(QStringLiteral("Наводка готова. Установите азимут и MIL в игре."))
                : wardogs::i18n::text(QStringLiteral("Для этой цели нет наводки. Проверьте дальность и траекторию."));
            if (!recent_history_error_.isEmpty()) next += QStringLiteral("\n") +
                wardogs::i18n::text(QStringLiteral("История не сохранена: ")) + wardogs::i18n::text(recent_history_error_);
            next_step_->setText(next);
            next_step_->setToolTip(quick_state_->text());
        }
        if (quick_guide_) quick_guide_->setVisible(!guidance_ready);
        readiness_->setText(wardogs::i18n::text(QStringLiteral("%1 Карта подтверждена\n%2 Орудие задано\n%3\n%4 Цель рассчитана"))
            .arg(map_confirmed_ ? QStringLiteral("✓") : QStringLiteral("○"))
            .arg(base_set_ && !base_capture_pending_ ? QStringLiteral("✓") : QStringLiteral("○"))
            .arg(capture)
            .arg(guidance_ready ? QStringLiteral("✓") : QStringLiteral("○")));
    }

    void log_coordinate_event(const char* event, const char* action,
                              const char* source, wardogs::Point point) {
        std::ostringstream diagnostic;
        diagnostic.imbue(std::locale::classic());
        diagnostic.precision(17);
        diagnostic << event << " action=" << action << " source=" << source
                   << " point=" << point.x << ',' << point.y
                   << " map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                   << " map_confirmed=" << map_confirmed_
                   << " weapon=" << (vehicle_mode_ ? "sph2" : "l81")
                   << " input_epoch=" << input_epoch_ << " calibration_epoch=" << calibration_epoch_;
        wardogs::log_info(diagnostic.str());
    }

    void remember_target(wardogs::Point target, const char* source = "manual") {
        log_coordinate_event("coordinates.accepted", "target", source, target);
        remember_accepted_point(wardogs::FireMissionKind::target, target);
        const auto existing = std::find(history_.begin(), history_.end(), target);
        if (existing != history_.end()) history_.erase(existing);
        history_.push_front(target);
        if (history_.size() > 12) history_.pop_back();
        QSignalBlocker blocker(history_selector_);
        history_selector_->clear();
        for (const auto& point : history_) history_selector_->addItem(qtext(wardogs::format_point(point)));
        history_selector_->setCurrentIndex(0);
        history_selector_->setEnabled(true);
    }

    void copy_solution() {
        if (!map_confirmed_ || !base_set_ || !target_ || base_capture_pending_ || ocr_hold_) return;
        try {
        const auto shot = wardogs::calculate_shot(base_, *target_);
        const auto selected = vehicle_mode_ ? effective_vehicle_arc() : std::nullopt;
        const auto bearing = selected
            ? (*selected == wardogs::Arc::low ? low_solution_ : high_solution_)->bearing_text()
            : qtext(wardogs::format_bearing(shot.angle));
        QString text = wardogs::i18n::text(QStringLiteral("%1 | Орудие %2 | Цель %3 | %4 | %5"))
            .arg(vehicle_mode_ ? QStringLiteral("SPH-2") : QStringLiteral("L81"))
            .arg(qtext(wardogs::format_point(base_)), qtext(wardogs::format_point(*target_)),
                 wardogs::i18n::text(qtext(wardogs::format_distance_meters(shot.distance))), bearing);
        if (vehicle_mode_) {
            if (selected) text += *selected == wardogs::Arc::low
                ? wardogs::i18n::text(QStringLiteral(" | Выбрана: настильная")) : wardogs::i18n::text(QStringLiteral(" | Выбрана: навесная"));
            const auto append_command = [&](wardogs::Arc arc) {
                const bool low = arc == wardogs::Arc::low;
                const auto& solution = low ? low_result_ : high_result_;
                if (!solution) return;
                const auto command = wardogs::displayed_firing_command(*solution);
                const auto format = wardogs::i18n::text(low
                    ? QStringLiteral(" | Настильная: %1 / %2 MIL / по таблице ≈%3 м")
                    : QStringLiteral(" | Навесная: %1 / %2 MIL / по таблице ≈%3 м"));
                text += format.arg(qtext(wardogs::format_bearing(command.bearing_deg)))
                    .arg(command.mil, 0, 'f', 0).arg(std::round(command.table_distance_m), 0, 'f', 0);
            };
            if (selected) {
                append_command(*selected);
                append_command(*selected == wardogs::Arc::low ? wardogs::Arc::high : wardogs::Arc::low);
            }
        } else if (mortar_mil_result_) text += QStringLiteral(" | %1 MIL").arg(qRound(*mortar_mil_result_));
        auto* clipboard = QApplication::clipboard();
        const DWORD sequence_before = diagnostic_ ? GetClipboardSequenceNumber() : 0;
        clipboard->setText(text);
        if (diagnostic_) clipboard_copy_diagnostics_ = {
            {QStringLiteral("sequence_before"), static_cast<qint64>(sequence_before)},
            {QStringLiteral("sequence_after_set"), static_cast<qint64>(GetClipboardSequenceNumber())},
            {QStringLiteral("owned_after_set"), clipboard->ownsClipboard()},
            {QStringLiteral("matches_after_set"), clipboard->text() == text}};
        if (QGuiApplication::platformName() == QStringLiteral("windows")) {
            if (!clipboard->ownsClipboard())
                throw std::runtime_error("Буфер обмена недоступен. Повторите копирование.");
            // Materialize this app's text instead of leaving a delayed OLE
            // object whose subsequent message processing can lose ownership.
            const HRESULT flushed = OleFlushClipboard();
            if (diagnostic_) clipboard_copy_diagnostics_.insert(
                QStringLiteral("flush_hresult"), static_cast<qint64>(flushed));
            if (FAILED(flushed))
                throw std::runtime_error("Не удалось сохранить расчёт в буфере обмена. Повторите копирование.");
        }
        if (clipboard->text() != text)
            throw std::runtime_error("Расчёт не записан в буфер обмена. Повторите копирование.");
        set_status(wardogs::i18n::text(QStringLiteral("Расчёт скопирован")));
        } catch (const std::exception& error) {
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось скопировать расчёт: ")) + error_text(error), true);
        }
    }

    void cancel_map_capture(const QString& reason) {
        const auto context = map_request_context_;
        if (context) restore_failed_impact_guidance(*context);
        advance_input_epoch();
        update_readiness();
        set_status(reason, true);
        wardogs::log_info("capture.map_cancelled epoch=" + std::to_string(input_epoch_));
    }

    void finish_map_capture_request(OcrMessage& message) {
        mouse_timer_->stop();
        frozen_map_job_.reset();
        map_retry_event_.reset();
        map_request_context_.reset();
        map_request_client_.reset();
        if (map_requested_at_)
            message.elapsed_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - *map_requested_at_).count();
        map_requested_at_.reset();
    }

    bool review_map_candidate_after_cursor_move(wardogs::MiddleMouseEvent event, const char* stage) {
        if (busy_ || queued_map_job_ || !map_request_client_ || !map_best_result_ ||
            !map_best_result_->success || !map_best_result_->map_snapshot_verified ||
            map_best_result_->input_epoch != input_epoch_ ||
            (map_best_result_->action == OcrAction::calibration_impact &&
             map_best_result_->calibration_epoch != calibration_epoch_)) return false;
        const auto change = map_source_change(event, map_request_client_);
        const auto completion = wardogs::complete_map_capture(wardogs::MapCaptureDecision::retry,
            change == MapSourceChange::none || change == MapSourceChange::cursor,
            change == MapSourceChange::none, map_best_result_.has_value(),
            map_frame_evidence_.frozen_pair_verified());
        if (change != MapSourceChange::cursor || completion != wardogs::MapCaptureDecision::review) return false;
        auto message = *map_best_result_;
        message.force_review = true;
        const auto reason = map_consensus_.conflict()
            ? QStringLiteral("координаты в отдельных кадрах расходятся")
            : QStringLiteral("курсор перемещён до подтверждения координат двумя кадрами");
        if (message.evidence_review_reason.isEmpty()) message.evidence_review_reason = reason;
        else message.evidence_review_reason += QStringLiteral("; ") + reason;
        for (const auto& candidate : map_consensus_.candidates())
            if (std::find(message.assessment.candidates.begin(), message.assessment.candidates.end(), candidate) ==
                message.assessment.candidates.end()) message.assessment.candidates.push_back(candidate);
        message.assessment.ambiguous = message.assessment.candidates.size() > 1;
        // This is the saved candidate, not another independently captured
        // frame. Bypass temporal observation so it cannot cast a second vote.
        message.map_event.reset();
        finish_map_capture_request(message);
        wardogs::log_info(std::string("ocr.frozen_map_completed stage=") + stage +
            " epoch=" + std::to_string(input_epoch_) + " accepted=0 verified_frames=" +
            std::to_string(map_frame_evidence_.verified_frames()) +
            " anchors_agree=" + std::to_string(map_frame_evidence_.anchors_agree()));
        finish_ocr(std::move(message));
        return true;
    }

    void setup_tray() {
        mouse_timer_ = new QTimer(this);
        mouse_timer_->setSingleShot(true);
        connect(mouse_timer_, &QTimer::timeout, this, [this] {
            if (!closing_ && !application_paused_ && settings_.game_integration_enabled &&
                (settings_.middle_mouse_enabled || map_retry_action_ == OcrAction::calibration_impact) &&
                base_set_ && !base_capture_pending_ && !selecting_ && map_retry_event_ &&
                !QApplication::activeModalWidget() &&
                pending_mouse_epoch_ == input_epoch_) {
                const auto event = *map_retry_event_;
                const auto change = map_source_change(event, map_request_client_);
                if (change == MapSourceChange::none)
                    start_map_ocr(event, true, map_retry_action_);
                else {
                    log_map_source_change("retry_timer", change, input_epoch_);
                    if (!review_map_candidate_after_cursor_move(event, "retry_timer"))
                        cancel_map_capture(wardogs::i18n::text(QStringLiteral("Курсор или окно изменились. Повторите захват этой точки.")));
                }
            } else if (map_retry_event_ && pending_mouse_epoch_ == input_epoch_) {
                wardogs::log_info("capture.map_guard stage=retry_timer reason=request_state epoch=" +
                    std::to_string(input_epoch_));
                cancel_map_capture(wardogs::i18n::text(QStringLiteral("Повторное чтение отменено. Вернитесь в игру и нажмите среднюю кнопку на цели.")));
            }
        });
        if (diagnostic_ || !QSystemTrayIcon::isSystemTrayAvailable()) return;
        tray_ = new QSystemTrayIcon(wardogs_application_icon(), this);
        tray_->setToolTip(QStringLiteral("WARDOGS Fire Control"));
        auto* menu = new QMenu(this);
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Открыть расчёт"))), &QAction::triggered, this, [this] { exit_game_mode(); });
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Помощники"))), &QAction::triggered, this, &MainWindow::edit_game_helpers);
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Остановить помощников"))), &QAction::triggered, this, &MainWindow::stop_game_helper);
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Мини-карточка"))), &QAction::triggered, this, &MainWindow::enter_pinned_mode);
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Снять блокировку карточки"))), &QAction::triggered, this, [this] { unlock_pinned_window("tray"); });
        menu->addSeparator();
        connect(menu->addAction(wardogs::i18n::text(QStringLiteral("Завершить"))), &QAction::triggered, this, &QWidget::close);
        tray_->setContextMenu(menu);
        connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) exit_game_mode();
        });
        tray_->show();
    }

    void register_mouse_trigger() { register_mouse_trigger(settings_); }

    void register_mouse_trigger(const wardogs::AppSettings& settings) {
        const auto listener_epoch = ++mouse_listener_epoch_;
        if (diagnostic_) return;
        mouse_listener_.stop();
        if (application_paused_ || !settings.game_integration_enabled ||
            !settings.middle_mouse_enabled) return;
        const QPointer<MainWindow> self(this);
        mouse_listener_.start([self, listener_epoch](wardogs::MiddleMouseEvent event) {
            if (self) QMetaObject::invokeMethod(self, [self, event, listener_epoch] {
                if (!self || self->application_paused_ || listener_epoch != self->mouse_listener_epoch_) return;
                if (!self || self->closing_ || !wardogs_is_foreground() ||
                    reinterpret_cast<HWND>(event.foreground_window) != GetForegroundWindow()) return;
                if (!self->settings_.game_integration_enabled || !self->settings_.middle_mouse_enabled) return;
                if (self->selecting_ || QApplication::activeModalWidget()) {
                    wardogs::log_info("map.request_ignored reason=modal_or_selection");
                    return;
                }
                if (!self->base_set_) {
                    wardogs::log_info("map.request_ignored reason=base_not_set");
                    self->set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте орудие: M → ПКМ → Отметить координаты → ")) +
                                     qtext(self->settings_.base_hotkey), true);
                    return;
                }
                wardogs::log_info("map.middle_request_accepted");
                self->start_map_ocr(event, false, OcrAction::target, true);
            }, Qt::QueuedConnection);
        });
    }

    void enter_game_mode(bool explicit_confirmation = false) {
        if (!require_game_integration()) return;
        if (busy_ || selecting_) { set_status(wardogs::i18n::text(QStringLiteral("Дождитесь окончания текущего действия"))); return; }
        // Clicking the clearly labelled button explicitly confirms the selected
        // map. A stored last-map preference alone still never confirms a match.
        if (!map_confirmed_) {
            if (!explicit_confirmation) {
                set_status(wardogs::i18n::text(QStringLiteral("Перед игрой выберите и подтвердите текущую карту.")), true);
                return;
            }
            on_terrain_changed();
            if (!map_confirmed_) {
                enter_game_after_terrain_ = terrain_loading_;
                terrain_selector_->setFocus();
                return;
            }
        }
        game_mode_ = true;
        try { if (!mouse_listener_.active()) register_mouse_trigger(); }
        catch (const std::exception& error) {
            game_mode_ = false;
            set_status(wardogs::i18n::text(QStringLiteral("Режим игры не включён: ")) + error_text(error), true);
            return;
        }
        game_button_->setText(wardogs::i18n::text(QStringLiteral("Вернуться · ")) + qtext(settings_.exit_game_mode_hotkey));
        if (tray_) tray_->setToolTip(wardogs::i18n::text(QStringLiteral("WARDOGS · режим игры · ")) + qtext(settings_.exit_game_mode_hotkey));
        enter_pinned_mode();
        set_status((settings_.middle_mouse_enabled
            ? (base_set_ ? wardogs::i18n::text(QStringLiteral("Орудие: ")) + qtext(wardogs::format_point(base_)) +
                          wardogs::i18n::text(QStringLiteral("\nСредняя кнопка — цель · возврат "))
                         : wardogs::i18n::text(QStringLiteral("M → ПКМ → Отметить координаты → ")) + qtext(settings_.base_hotkey) + wardogs::i18n::text(QStringLiteral(". Возврат — ")))
            : wardogs::i18n::text(QStringLiteral("Режим игры: захват цели — ")) + qtext(settings_.target_hotkey) + wardogs::i18n::text(QStringLiteral(". Возврат — ")))
            + qtext(settings_.exit_game_mode_hotkey));
        update_readiness();
    }

    void exit_game_mode() {
        enter_game_after_terrain_ = false;
        game_mode_ = false;
        advance_input_epoch(true);
        if (mouse_timer_) mouse_timer_->stop();
        if (selecting_) selector_.cancel();
        update_game_button();
        if (tray_) tray_->setToolTip(QStringLiteral("WARDOGS Fire Control"));
        if (pinned_mode_) exit_pinned_mode();
        else { showNormal(); raise(); activateWindow(); }
        update_readiness();
        set_status(pending_ocr_
            ? wardogs::i18n::text(QStringLiteral("Сложный захват: проверьте координаты или повторите чтение в игре."))
            : ocr_hold_ ? wardogs::i18n::text(QStringLiteral("Новый захват не завершён. Повторите чтение в игре; прежняя наводка скрыта."))
                        : wardogs::i18n::text(QStringLiteral("Расчёт открыт. Для игры вернитесь в WARDOGS.")), pending_ocr_.has_value() || ocr_hold_);
    }

    QDialog* make_help_dialog(bool notices) {
        enter_game_after_terrain_ = false;
        auto* dialog = new QDialog(this);
        dialog->setObjectName(notices ? QStringLiteral("noticeDialog") : QStringLiteral("tutorialDialog"));
        dialog->setWindowTitle(notices ? wardogs::i18n::text(QStringLiteral("Лицензии и источники")) : wardogs::i18n::text(QStringLiteral("Как пользоваться WARDOGS Fire Control")));
        dialog->resize(680, 570);
        auto* layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(24, 24, 24, 20);
        auto* browser = new QTextBrowser;
        browser->setOpenExternalLinks(true);
        browser->setObjectName(QStringLiteral("helpText"));
        browser->setStyleSheet(QStringLiteral("QTextBrowser { background:#111b28; border:0; padding:12px; }"));
        browser->document()->setDefaultStyleSheet(QStringLiteral(
            "body { color:#dbe5ef; font-size:14px; } h2 { color:#edf4ff; font-size:24px; } "
            "h3 { color:#63d8c5; font-size:17px; margin-top:20px; } p { margin-top:8px; margin-bottom:14px; } "
            "a { color:#63d8c5; } td { padding:10px; }"));
        const auto capture_setup = wardogs::i18n::text(QStringLiteral(
            "Для автоматического захвата: Настройки → Основные → отключите «Только ручной ввод»."));
        const auto capture_disabled = wardogs::i18n::text(QStringLiteral(
            "Игровой захват, глобальные клавиши и окна поверх игры выключены."));
        const auto target_step = settings_.middle_mouse_enabled
            ? wardogs::i18n::text(QStringLiteral("Нажмите <b>среднюю кнопку мыши</b> у цели на карте. Держите курсор на месте до расчёта."))
            : settings_.automatic_chat_region
                ? wardogs::i18n::text(QStringLiteral("В игре: <b>M → ПКМ у цели → Mark Coordinates → %1</b>. Средняя кнопка выключена."))
                      .arg(qtext(settings_.target_hotkey))
                : wardogs::i18n::text(QStringLiteral("Покажите X/Y цели в своей области и нажмите <b>%1</b>. Если область ещё не выбрана, выделите строку координат по запросу. Средняя кнопка выключена."))
                      .arg(qtext(settings_.target_hotkey));
        const QString content = notices
            ? wardogs::i18n::text(QStringLiteral("<h2>Лицензии и источники</h2><p>Основной код: Rico217 / Ricoz217, MIT.<br>Доработка и интерфейс: SoNiX.</p>"
                "<p>Qt 6: LGPL v3 / GPL v3. ONNX Runtime: MIT. PaddleOCR: Apache 2.0. Zstandard: BSD / GPL v2.</p>"
                "<p>Полные тексты сохранены рядом с приложением в LICENSE, THIRD_PARTY_NOTICES.md, models и licenses.</p>"
                "<p>Рельеф: данные сообщества Apollyon, уведомление TERRAIN_DATA_NOTICE.md. Они не перелицензируются MIT.</p>"
                "<p>Неофициальный инструмент для игры WARDOGS. Не связан с BULKHEAD.</p>"
                "<p><a href='https://github.com/Ricoz217/WarDogs_Distance_Calculator'>Исходный проект</a></p>"))
            : !settings_.game_integration_enabled
                ? wardogs::i18n::text(QStringLiteral("<h2>Первый расчёт вручную</h2><p>%1</p>"
                    "<h3>1 · Карта и орудие</h3><p>Выберите и подтвердите карту, затем выберите L81 или SPH-2 кнопкой орудия.</p>"
                    "<h3>2 · Координаты</h3><p>Раскройте <b>Ввод вручную</b>. Введите позицию орудия и нажмите <b>Задать</b>. Затем введите цель и нажмите <b>Enter</b> или <b>Рассчитать</b>.<br>Пример пары X/Y: <b>12.34 56.78</b>.</p>"
                    "<h3>3 · Наводка</h3><p>Установите показанные <b>азимут и MIL</b> в игре. Для SPH-2 используйте выбранную траекторию, отмеченную галочкой.</p>"
                    "<p>%2</p>"))
                      .arg(capture_disabled, capture_setup)
                : wardogs::i18n::text(QStringLiteral("<h2>Первый расчёт</h2><p>%6</p>"
                "<h3>1 · Карта и орудие</h3><p>Выберите карту текущего матча, подтвердите её и выберите L81 или SPH-2 кнопкой орудия.</p>"
                "<h3>2 · Позиция орудия</h3><p>В игре: <b>M → ПКМ у орудия → Mark Coordinates → %1</b>.<br>Координаты читаются из поля чата. Отправлять сообщение не нужно.</p>"
                "<h3>3 · Цель и наводка</h3><p>%5<br>Установите показанные <b>азимут и MIL</b> в игре. Возврат к окну: <b>%2</b>.</p>"
                "<p><b>SPH-2:</b> %3 меняет траекторию. После выстрела %4 на точке попадания уточняет наводку. Это необязательно; цель остаётся прежней.</p>"))
                .arg(qtext(settings_.base_hotkey), qtext(settings_.exit_game_mode_hotkey),
                     qtext(settings_.ghost_arc_hotkey), qtext(settings_.impact_hotkey), target_step, capture_setup);
        wardogs::i18n::bind_html(browser, content);
        if (notices) layout->addWidget(browser, 1);
        else {
            auto* tabs = new QTabWidget;
            tabs->setObjectName(QStringLiteral("helpTabs"));
            tabs->addTab(browser, wardogs::i18n::text(QStringLiteral("Начало")));
            auto* keys = new QTextBrowser;
            keys->setObjectName(QStringLiteral("helpKeys"));
            keys->document()->setDefaultStyleSheet(browser->document()->defaultStyleSheet());
            wardogs::i18n::bind_html(keys, wardogs::i18n::text(QStringLiteral(
                "<h2>Клавиши текущего профиля</h2><p>%8</p><table width='100%' cellspacing='5' cellpadding='10'>"
                "<tr bgcolor='#152234'><td>Позиция орудия</td><td><b>%1</b></td></tr>"
                "<tr bgcolor='#152234'><td>Захват цели</td><td><b>%2</b></td></tr>"
                "<tr bgcolor='#152234'><td>Цель на карте</td><td><b>%7</b></td></tr>"
                "<tr bgcolor='#152234'><td>Попадание SPH-2</td><td><b>%3</b></td></tr>"
                "<tr bgcolor='#152234'><td>Траектория SPH-2</td><td><b>%4</b></td></tr>"
                "<tr bgcolor='#152234'><td>Вернуться к расчёту</td><td><b>%5</b></td></tr>"
                "<tr bgcolor='#152234'><td>Разблокировать карточку</td><td><b>%6</b></td></tr></table>"
                "<p>Сочетания меняются в настройках → Клавиши.</p>"))
                .arg(qtext(settings_.base_hotkey), qtext(settings_.target_hotkey), qtext(settings_.impact_hotkey),
                     qtext(settings_.ghost_arc_hotkey), qtext(settings_.exit_game_mode_hotkey), qtext(settings_.pinned_card.unlock_hotkey),
                     settings_.game_integration_enabled && settings_.middle_mouse_enabled
                         ? wardogs::i18n::text(QStringLiteral("Средняя кнопка мыши"))
                         : wardogs::i18n::text(QStringLiteral("Выключено")),
                     settings_.game_integration_enabled
                         ? wardogs::i18n::text(QStringLiteral("Захват работает, когда окно WARDOGS находится на переднем плане."))
                         : capture_disabled));
            tabs->addTab(keys, wardogs::i18n::text(QStringLiteral("Клавиши")));
            auto* troubleshooting = new QTextBrowser;
            troubleshooting->setObjectName(QStringLiteral("helpTroubleshooting"));
            troubleshooting->document()->setDefaultStyleSheet(browser->document()->defaultStyleSheet());
            wardogs::i18n::bind_html(troubleshooting, wardogs::i18n::text(QStringLiteral(
                "<h2>Если не работает</h2><p>%4</p>"
                "<h3>Координаты не прочитаны</h3><p>Покажите целиком X и Y, уберите перекрывающие подписи и повторите захват. Сомнительное чтение скрывает старую наводку до проверки.</p>"
                "<h3>Захват возле курсора не помогает</h3><p>На карте: ПКМ у цели → Mark Coordinates → %1. Либо раскройте «Ввод вручную»: вставьте пару X/Y и нажмите Enter. Формат: <b>12.34 56.78</b>.</p>"
                "<h3>Карта не подтверждается</h3><p>Дождитесь загрузки карт. Если связь прервалась, нажмите «Повторить». Можно также импортировать локальный пакет высот. Выберите и подтвердите карту матча вручную.</p>"
                "<h3>Карточка не видна поверх игры</h3><p>Попробуйте оконный режим без рамки. Возврат к расчёту: %2. Блокировка карточки снимается через %3.</p>"
                "<h3>Как читать результат</h3><p>«До цели» — расстояние на карте. Азимут и MIL — значения для установки в игре. «По таблице ≈» — вторичная оценка дальности этой команды. Высоты SPH-2 и профиль земли приближённые; здания не проверяются. L81 использует игровую таблицу без высотной поправки.</p>"
                "<p>После перемещения орудия задайте его позицию заново. Попадание записывайте до смены цели или траектории. Расчёт не отслеживает выстрел автоматически.</p>"))
                .arg(qtext(settings_.target_hotkey), qtext(settings_.exit_game_mode_hotkey), qtext(settings_.pinned_card.unlock_hotkey),
                     settings_.game_integration_enabled ? capture_setup : capture_disabled + QStringLiteral(" ") + capture_setup));
            tabs->addTab(troubleshooting, wardogs::i18n::text(QStringLiteral("Если не работает")));
            layout->addWidget(tabs, 1);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->button(QDialogButtonBox::Close)->setText(wardogs::i18n::text(QStringLiteral("Понятно")));
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        if (!notices) {
            auto* licenses = buttons->addButton(wardogs::i18n::text(QStringLiteral("Лицензии")), QDialogButtonBox::ActionRole);
            connect(licenses, &QPushButton::clicked, dialog, [this] {
                std::unique_ptr<QDialog> notice(make_help_dialog(true));
                notice->exec();
            });
        }
        layout->addWidget(buttons);
        wardogs::i18n::watch(dialog);
        return dialog;
    }

    void show_tutorial() {
        std::unique_ptr<QDialog> dialog(make_help_dialog(false));
        dialog->exec();
    }

    void build_ui() {
        app_frame_ = new QFrame;
        app_frame_->setObjectName(QStringLiteral("appFrame"));
        app_frame_->setProperty("error", false);
        auto* outer = new QVBoxLayout(app_frame_);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);
        outer->addWidget(new WindowTitleBar(this));
        auto* content = new QWidget;
        content->setObjectName(QStringLiteral("mainContent"));
        content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* root = new QVBoxLayout(content);
        root->setSizeConstraint(QLayout::SetMinimumSize);
        root->setContentsMargins(20, 12, 20, 12);
        root->setSpacing(8);

        auto* heading = new QHBoxLayout;
        auto* brand = new QVBoxLayout;
        auto* title = new QLabel(QStringLiteral("WARDOGS"));
        title->setObjectName(QStringLiteral("brandTitle"));
        auto* subtitle = new QLabel(wardogs::i18n::text(QStringLiteral("FIRE CONTROL  /  ОГНЕВОЙ РАСЧЁТ")));
        subtitle->setObjectName(QStringLiteral("brandSubtitle"));
        brand->addWidget(title);
        brand->addWidget(subtitle);
        subtitle->hide();
        heading->addLayout(brand, 1);
        auto* badge = new QLabel(QStringLiteral("v") + QStringLiteral(WARDOGS_VERSION));
        badge->setObjectName(QStringLiteral("versionBadge"));
        badge->setFixedHeight(32);
        heading->addWidget(badge);
        language_selector_ = new QComboBox;
        language_selector_->setObjectName(QStringLiteral("languageSelector"));
        language_selector_->addItem(QStringLiteral("RU"), static_cast<int>(wardogs::UiLanguage::russian));
        language_selector_->addItem(QStringLiteral("EN"), static_cast<int>(wardogs::UiLanguage::english));
        language_selector_->setCurrentIndex(settings_.language == wardogs::UiLanguage::english ? 1 : 0);
        language_selector_->setFixedWidth(76);
        language_selector_->setToolTip(wardogs::i18n::text(QStringLiteral("Язык интерфейса · сохраняется автоматически")));
        language_selector_->setAccessibleName(wardogs::i18n::text(QStringLiteral("Язык интерфейса")));
        heading->addWidget(language_selector_);
        helpers_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Помощники")));
        helpers_button_->setObjectName(QStringLiteral("gameHelpersButton"));
        helpers_button_->setToolTip(wardogs::i18n::text(QStringLiteral("Build helper и Team Piker · отдельные настройки")));
        heading->addWidget(helpers_button_);
        connect(helpers_button_, &QPushButton::clicked, this, &MainWindow::edit_game_helpers);
        stop_helpers_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Стоп")));
        stop_helpers_button_->setObjectName(QStringLiteral("stopGameHelpersButton"));
        stop_helpers_button_->setVisible(false);
        heading->addWidget(stop_helpers_button_);
        connect(stop_helpers_button_, &QPushButton::clicked, this, &MainWindow::stop_game_helper);
        game_helper_status_timer_ = new QTimer(this);
        game_helper_status_timer_->setInterval(100);
        connect(game_helper_status_timer_, &QTimer::timeout, this, &MainWindow::update_game_helper_status);
        if (!diagnostic_) game_helper_status_timer_->start();
        reload_trigger_timer_ = new QTimer(this);
        reload_trigger_timer_->setTimerType(Qt::PreciseTimer);
        reload_trigger_timer_->setInterval(10);
        connect(reload_trigger_timer_, &QTimer::timeout, this, &MainWindow::poll_reload_trigger);
        if (!diagnostic_) reload_trigger_timer_->start();
        connect(language_selector_, &QComboBox::currentIndexChanged, this, [this](int index) {
            change_language(index == 1 ? wardogs::UiLanguage::english : wardogs::UiLanguage::russian);
        });
        auto* help_button = new QPushButton(QStringLiteral("?"));
        help_button->setObjectName(QStringLiteral("helpButton"));
        help_button->setFixedSize(36, 36);
        help_button->setToolTip(wardogs::i18n::text(QStringLiteral("Как пользоваться")));
        help_button->setAccessibleName(wardogs::i18n::text(QStringLiteral("Как пользоваться")));
        auto* settings_button = new QPushButton;
        settings_button->setObjectName(QStringLiteral("settingsButton"));
        settings_button->setIcon(ui_icon(UiGlyph::settings));
        settings_button->setFixedSize(36, 36);
        settings_button->setToolTip(wardogs::i18n::text(QStringLiteral("Настройки")));
        settings_button->setAccessibleName(wardogs::i18n::text(QStringLiteral("Настройки")));
        heading->addWidget(help_button);
        heading->addWidget(settings_button);
        auto* update_button = new QPushButton(QStringLiteral("↻"));
        update_button->setObjectName(QStringLiteral("checkUpdatesButton"));
        update_button->setFixedSize(36, 36);
        update_button->setToolTip(wardogs::i18n::text(QStringLiteral("Проверить обновления GitHub")));
        update_button->setAccessibleName(wardogs::i18n::text(QStringLiteral("Проверить обновления GitHub")));
        update_button->setEnabled(!diagnostic_);
        heading->addWidget(update_button);
        root->addLayout(heading);
        if (!diagnostic_) {
            updates_ = new wardogs::updates::Controller(this, QStringLiteral(WARDOGS_VERSION),
                QApplication::applicationDirPath());
            updates_->set_before_install([this] {
                if (busy_.load() || selecting_) {
                    QMessageBox::information(this, wardogs::i18n::text(QStringLiteral("Обновления")),
                        wardogs::i18n::text(QStringLiteral("Завершите захват координат перед установкой обновления.")));
                    return false;
                }
                exit_game_mode();
                return true;
            });
            root->addWidget(updates_->banner_widget());
            connect(update_button, &QPushButton::clicked, updates_, [this] { updates_->check(true); });
        }

        tools_layout_ = new QGridLayout;
        auto* tools = tools_layout_;
        mode_button_ = new QPushButton;
        mode_button_->setObjectName(QStringLiteral("weaponButton"));
        mode_button_->setIconSize(QSize(22, 22));
        mode_button_->setMinimumHeight(30);
        game_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Начать игру")));
        game_button_->setObjectName(QStringLiteral("gameButton"));
        game_button_->setProperty("primary", true);
        game_button_->setMinimumHeight(30);
        game_button_->setToolTip(wardogs::i18n::text(QStringLiteral("Скрыть окно и включить захват цели средней кнопкой в WARDOGS")));
        pin_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Мини-карточка")));
        pin_button_->setObjectName(QStringLiteral("pinButton"));
        pin_button_->setIcon(pin_icon());
        pin_button_->setMinimumHeight(30);
        ghost_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Прицел")));
        ghost_button_->setObjectName(QStringLiteral("ghostButton"));
        ghost_button_->setCheckable(true);
        ghost_button_->setIcon(ui_icon(UiGlyph::reticle));
        ghost_button_->setToolTip(wardogs::i18n::text(QStringLiteral("Шкала наводки поверх игры")));
        tools->addWidget(mode_button_, 0, 0);
        tools->addWidget(game_button_, 0, 1);
        tools->addWidget(pin_button_, 0, 2);
        tools->addWidget(ghost_button_, 0, 3);
        pause_button_ = new QPushButton;
        pause_button_->setObjectName(QStringLiteral("pauseCaptureButton"));
        pause_button_->setMinimumHeight(30);
        tools->addWidget(pause_button_, 0, 4);
        connect(pause_button_, &QPushButton::clicked, this, [this] { toggle_application_pause(); });
        update_pause_controls();
        tools->setColumnStretch(0, 1);
        tools->setColumnStretch(1, 1);
        root->addLayout(tools);
        update_mode_button();

        workspace_layout_ = new QBoxLayout(QBoxLayout::LeftToRight);
        workspace_layout_->setSpacing(18);
        auto* work = new QWidget;
        work->setObjectName(QStringLiteral("workPanel"));
        work->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* work_layout = new QVBoxLayout(work);
        work_layout->setSizeConstraint(QLayout::SetMinimumSize);
        work_layout->setContentsMargins(0, 0, 0, 0);
        work_layout->setSpacing(8);

        auto* quick = new QGroupBox(wardogs::i18n::text(QStringLiteral("Следующий шаг")));
        quick->setObjectName(QStringLiteral("quickWorkflow"));
        quick->setTitle({});
        auto* quick_layout = new QVBoxLayout(quick);
        quick_layout->setContentsMargins(12, 8, 12, 8);
        quick_layout->setSpacing(6);
        quick_guide_ = new QLabel;
        quick_guide_->setObjectName(QStringLiteral("quickGuide"));
        quick_guide_->setWordWrap(true);
        quick_state_ = new QLabel;
        quick_state_->setObjectName(QStringLiteral("quickState"));
        quick_state_->setWordWrap(true);
        auto* steps = new QHBoxLayout;
        for (std::size_t index = 0; index < workflow_steps_.size(); ++index) {
            auto* step = new QLabel;
            step->setObjectName(QStringLiteral("workflowStep%1").arg(index + 1));
            step->setProperty("workflowStep", true);
            step->setAlignment(Qt::AlignCenter);
            step->setWordWrap(true);
            workflow_steps_[index] = step;
            steps->addWidget(step, 1);
        }
        quick_layout->addLayout(steps);
        next_step_ = new QLabel;
        next_step_->setObjectName(QStringLiteral("nextStep"));
        next_step_->setWordWrap(true);
        quick_layout->addWidget(next_step_);
        work_layout->addWidget(quick);

        auto* planning_button = new QPushButton(wardogs::i18n::text(QStringLiteral("Позиции и полёт")));
        planning_button->setObjectName(QStringLiteral("planningButton"));
        planning_button->setToolTip(wardogs::i18n::text(QStringLiteral("История и именованные точки, перенос цели, измерения времени и профиль рельефа")));
        work_layout->addWidget(planning_button);
        connect(planning_button, &QPushButton::clicked, this, [this] {
            enter_game_after_terrain_ = false;
            PlanningDialog dialog([this] { return planning_context(); },
                [this](auto kind, auto point, auto map, auto weapon) {
                    apply_planning_point(kind, point, map, weapon);
                }, this);
            dialog.exec();
        });

        manual_toggle_ = new QToolButton;
        manual_toggle_->setObjectName(QStringLiteral("manualControlsToggle"));
        manual_toggle_->setText(wardogs::i18n::text(QStringLiteral("Ввод вручную")));
        manual_toggle_->setCheckable(true);
        manual_toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        manual_toggle_->setArrowType(Qt::RightArrow);
        work_layout->addWidget(manual_toggle_);
        auto* coordinates = new QGroupBox(wardogs::i18n::text(QStringLiteral("Координаты")));
        coordinates->setObjectName(QStringLiteral("coordinatesGroup"));
        coordinates->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* coordinate_layout = new QVBoxLayout(coordinates);
        coordinate_layout->setContentsMargins(16, 23, 16, 15);
        coordinate_layout->setSpacing(9);
        base_summary_ = new QLabel;
        base_summary_->setObjectName(QStringLiteral("baseSummary"));
        target_summary_ = new QLabel;
        target_summary_->setObjectName(QStringLiteral("targetSummary"));
        base_input_ = new QLineEdit;
        base_input_->setObjectName(QStringLiteral("baseInput"));
        base_input_->setPlaceholderText(wardogs::i18n::text(QStringLiteral("x12.34, y56.78  или  12.34 56.78")));
        base_input_->setAccessibleName(wardogs::i18n::text(QStringLiteral("Координаты орудия")));
        auto* paste_base = new QPushButton;
        paste_base->setProperty("quiet", true);
        paste_base->setText(wardogs::i18n::text(QStringLiteral("Вставить")));
        paste_base->setObjectName(QStringLiteral("pasteBaseButton"));
        paste_base->setToolTip(wardogs::i18n::text(QStringLiteral("Задать орудие из скопированной пары X/Y одним нажатием")));
        connect(paste_base, &QPushButton::clicked, this, [this] { paste_coordinates(true); });
        auto* manual_base = new QPushButton(wardogs::i18n::text(QStringLiteral("Задать")));
        manual_base->setObjectName(QStringLiteral("manualBaseButton"));
        manual_base->setIcon(ui_icon(UiGlyph::location));
        auto* base_row = new QHBoxLayout;
        base_row->addWidget(base_input_, 1);
        base_row->addWidget(paste_base);
        base_row->addWidget(manual_base);
        coordinate_layout->addWidget(base_summary_);
        coordinate_layout->addLayout(base_row);
        target_input_ = new QLineEdit;
        target_input_->setObjectName(QStringLiteral("targetInput"));
        target_input_->setPlaceholderText(wardogs::i18n::text(QStringLiteral("Координаты цели из карты или чата")));
        target_input_->setAccessibleName(wardogs::i18n::text(QStringLiteral("Координаты цели")));
        auto* paste_target = new QPushButton;
        paste_target->setProperty("quiet", true);
        paste_target->setText(wardogs::i18n::text(QStringLiteral("Вставить")));
        paste_target->setObjectName(QStringLiteral("pasteTargetButton"));
        paste_target->setToolTip(wardogs::i18n::text(QStringLiteral("Рассчитать цель из скопированной пары X/Y одним нажатием")));
        connect(paste_target, &QPushButton::clicked, this, [this] { paste_coordinates(false); });
        auto* manual_target = new QPushButton(wardogs::i18n::text(QStringLiteral("Рассчитать")));
        manual_target->setObjectName(QStringLiteral("manualTargetButton"));
        manual_target->setProperty("primary", true);
        manual_target->setIcon(ui_icon(UiGlyph::target));
        auto* target_row = new QHBoxLayout;
        target_row->addWidget(target_input_, 1);
        target_row->addWidget(paste_target);
        target_row->addWidget(manual_target);
        coordinate_layout->addWidget(target_summary_);
        coordinate_layout->addLayout(target_row);
        work_layout->addWidget(coordinates);
        coordinates->hide();

        ocr_review_ = new QGroupBox(wardogs::i18n::text(QStringLiteral("ПРОВЕРЬТЕ КООРДИНАТЫ OCR")));
        ocr_review_->setObjectName(QStringLiteral("ocrReview"));
        auto* review_layout = new QVBoxLayout(ocr_review_);
        ocr_review_reason_ = new QLabel;
        ocr_review_reason_->setObjectName(QStringLiteral("ocrReviewReason"));
        ocr_review_reason_->setWordWrap(true);
        review_layout->addWidget(ocr_review_reason_);
        ocr_candidates_ = new QComboBox;
        ocr_candidates_->setObjectName(QStringLiteral("ocrCandidates"));
        ocr_candidates_->setEditable(true);
        ocr_candidates_->setAccessibleName(wardogs::i18n::text(QStringLiteral("Подтверждаемые координаты OCR")));
        review_layout->addWidget(ocr_candidates_);
        auto* review_buttons = new QHBoxLayout;
        auto* confirm = new QPushButton(wardogs::i18n::text(QStringLiteral("Применить проверенные координаты")));
        confirm->setObjectName(QStringLiteral("confirmOcrButton"));
        confirm->setProperty("primary", true);
        auto* cancel = new QPushButton(wardogs::i18n::text(QStringLiteral("Отклонить")));
        cancel->setObjectName(QStringLiteral("cancelOcrButton"));
        review_buttons->addWidget(confirm);
        review_buttons->addWidget(cancel);
        review_layout->addLayout(review_buttons);
        review_layout->addWidget(new QLabel(wardogs::i18n::text(QStringLiteral("Можно исправить X и Y перед применением."))));
        connect(confirm, &QPushButton::clicked, this, &MainWindow::confirm_ocr);
        connect(cancel, &QPushButton::clicked, this, &MainWindow::cancel_ocr_review);
        work_layout->addWidget(ocr_review_);
        ocr_review_->hide();

        mortar_result_group_ = new QGroupBox(wardogs::i18n::text(QStringLiteral("02  РЕШЕНИЕ ДЛЯ L81")));
        mortar_result_group_->setObjectName(QStringLiteral("mortarResultGroup"));
        mortar_result_group_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* result_layout = new QVBoxLayout(mortar_result_group_);
        result_layout->setContentsMargins(12, 23, 12, 11);
        auto* cards = new QHBoxLayout;
        cards->setSpacing(8);
        cards->addWidget(result_card(wardogs::i18n::text(QStringLiteral("ДАЛЬНОСТЬ")), QStringLiteral("#f0b45d"), distance_), 1);
        cards->addWidget(result_card(wardogs::i18n::text(QStringLiteral("АЗИМУТ")), QStringLiteral("#63d8c5"), bearing_), 1);
        cards->addWidget(result_card(wardogs::i18n::text(QStringLiteral("НАВОДКА · MIL")), QStringLiteral("#c4b5fd"), mortar_mil_), 1);
        distance_->setObjectName(QStringLiteral("mainDistance"));
        bearing_->setObjectName(QStringLiteral("mainBearing"));
        mortar_mil_->setObjectName(QStringLiteral("mainMil"));
        mortar_mil_->setToolTip(wardogs::i18n::text(QStringLiteral("Игровая шкала наведения L81 из таблицы дальности. MIL — не расстояние в милях.")));
        raw_result_ = new QLabel(wardogs::i18n::text(QStringLiteral("Укажите положение орудия и цель")));
        raw_result_->setObjectName(QStringLiteral("rawResult"));
        raw_result_->setWordWrap(true);
        raw_result_->setAlignment(Qt::AlignCenter);
        result_layout->addLayout(cards);
        result_layout->addWidget(raw_result_);
        work_layout->addWidget(mortar_result_group_);

        vehicle_result_group_ = new QGroupBox(wardogs::i18n::text(QStringLiteral("Наводка SPH-2")));
        vehicle_result_group_->setObjectName(QStringLiteral("vehicleResultGroup"));
        vehicle_result_group_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* vehicle_results = new QVBoxLayout(vehicle_result_group_);
        vehicle_results->setContentsMargins(12, 20, 12, 10);
        low_solution_ = new VehicleSolutionWidget(wardogs::Arc::low);
        high_solution_ = new VehicleSolutionWidget(wardogs::Arc::high);
        vehicle_results->addWidget(low_solution_);
        vehicle_results->addWidget(high_solution_);
        vehicle_note_ = new QLabel(wardogs::i18n::text(QStringLiteral("Табличный расчёт · рельеф не учтён. Поправка по попаданию необязательна.")));
        vehicle_note_->setObjectName(QStringLiteral("rawResult"));
        vehicle_note_->setWordWrap(true);
        vehicle_results->addWidget(vehicle_note_);
        vehicle_result_group_->hide();
        work_layout->addWidget(vehicle_result_group_);
        copy_button_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Скопировать расчёт")));
        copy_button_->setObjectName(QStringLiteral("copySolutionButton"));
        copy_button_->setProperty("quiet", true);
        copy_button_->setEnabled(false);
        work_layout->addWidget(copy_button_);

        auto* ocr = new QGroupBox(wardogs::i18n::text(QStringLiteral("Захват координат")));
        ocr->setObjectName(QStringLiteral("ocrGroup"));
        ocr->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* ocr_layout = new QVBoxLayout(ocr);
        ocr_layout->setContentsMargins(16, 23, 16, 13);
        ocr_layout->setSpacing(9);
        engine_summary_ = new QLabel;
        engine_summary_->setObjectName(QStringLiteral("muted"));
        region_summary_ = new QLabel;
        region_summary_->setObjectName(QStringLiteral("regionSummary"));
        region_summary_->setWordWrap(true);
        ocr_layout->addWidget(engine_summary_);
        ocr_layout->addWidget(region_summary_);
        auto* coordinate_hint = new QLabel(wardogs::i18n::text(QStringLiteral(
            "M → правая кнопка → Mark Coordinates.\n"
            "Пара X/Y появится в поле чата. Можно читать её до отправки.")));
        coordinate_hint->setObjectName(QStringLiteral("coordinateHint"));
        coordinate_hint->setWordWrap(true);
        ocr_layout->addWidget(coordinate_hint);
        auto* actions = new QGridLayout;
        region_button_ = new QPushButton;
        base_button_ = new QPushButton;
        target_button_ = new QPushButton;
        quick_target_button_ = new QPushButton;
        region_button_->setObjectName(QStringLiteral("regionButton"));
        base_button_->setObjectName(QStringLiteral("captureBaseButton"));
        target_button_->setObjectName(QStringLiteral("captureTargetButton"));
        quick_target_button_->setObjectName(QStringLiteral("quickTargetButton"));
        region_button_->setIcon(ui_icon(UiGlyph::scan));
        base_button_->setIcon(ui_icon(UiGlyph::location));
        target_button_->setIcon(ui_icon(UiGlyph::target));
        quick_target_button_->setIcon(ui_icon(UiGlyph::scan));
        actions->addWidget(region_button_, 0, 0);
        actions->addWidget(base_button_, 0, 1);
        actions->addWidget(target_button_, 1, 0);
        actions->addWidget(quick_target_button_, 1, 1);
        ocr_layout->addLayout(actions);
        ocr_text_ = new QLabel(wardogs::i18n::text(QStringLiteral("Текст: —")));
        ocr_text_->setObjectName(QStringLiteral("ocrText"));
        ocr_text_->setWordWrap(true);
        ocr_text_->setTextFormat(Qt::PlainText);
        ocr_layout->addWidget(ocr_text_);
        work_layout->addWidget(ocr);
        ocr->hide();
        connect(manual_toggle_, &QToolButton::toggled, this, [coordinates, ocr, this](bool expanded) {
            coordinates->setVisible(expanded);
            ocr->setVisible(expanded && settings_.game_integration_enabled);
            manual_toggle_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        });

        terrain_group_ = new QGroupBox(wardogs::i18n::text(QStringLiteral("Карта")));
        terrain_group_->setObjectName(QStringLiteral("terrainControls"));
        terrain_group_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        terrain_group_->setTitle({});
        auto* terrain_layout = new QVBoxLayout(terrain_group_);
        terrain_layout->setContentsMargins(12, 8, 12, 8);
        terrain_selector_ = new QComboBox;
        terrain_selector_->setObjectName(QStringLiteral("gameMapSelector"));
        for (const auto map : {wardogs::GameMap::unselected, wardogs::GameMap::bakurani,
                               wardogs::GameMap::ozeti, wardogs::GameMap::zestafona,
                               wardogs::GameMap::sabatulo,
                               wardogs::GameMap::training, wardogs::GameMap::other})
            terrain_selector_->addItem(game_map_name(map), static_cast<int>(map));
        terrain_selector_->setCurrentIndex(terrain_selector_->findData(static_cast<int>(settings_.last_game_map)));
        terrain_selector_->setToolTip(wardogs::i18n::text(QStringLiteral("Выберите текущую карту. После запуска подтвердите прошлый выбор; программа не определяет карту игры автоматически.")));
        auto* map_row = new QHBoxLayout;
        map_row->addWidget(terrain_selector_, 1);
        confirm_map_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Подтвердить карту")));
        confirm_map_->setObjectName(QStringLiteral("confirmGameMap"));
        map_row->addWidget(confirm_map_);
        import_terrain_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Подключить карты высот…")));
        import_terrain_->setObjectName(QStringLiteral("importTerrain"));
        import_terrain_->setProperty("quiet", true);
        import_terrain_->setToolTip(wardogs::i18n::text(QStringLiteral("Выберите папку с одним или несколькими пакетами высот. Поддерживаются bakurani.wdt, ozeti.wdt, zestafona.wdt и sabatulo.wdt.")));
        terrain_summary_ = new QLabel;
        terrain_summary_->setObjectName(QStringLiteral("muted"));
        terrain_summary_->setWordWrap(true);
        terrain_layout->addLayout(map_row);
        terrain_layout->addWidget(terrain_summary_);
        terrain_layout->addWidget(import_terrain_);
        work_layout->insertWidget(0, terrain_group_);

        calibration_toggle_ = new QToolButton;
        calibration_toggle_->setObjectName(QStringLiteral("calibrationToggle"));
        calibration_toggle_->setText(wardogs::i18n::text(QStringLiteral("Поправки по попаданию")));
        calibration_toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        calibration_toggle_->setArrowType(Qt::RightArrow);
        calibration_toggle_->setCheckable(true);
        calibration_toggle_->hide();
        calibration_group_ = build_calibration_group();
        calibration_group_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        calibration_group_->hide();
        work_layout->addWidget(calibration_toggle_);
        work_layout->addWidget(calibration_group_);
        auto* fire_control = new QGroupBox(wardogs::i18n::text(QStringLiteral("Пристрелка")));
        fire_control->setObjectName(QStringLiteral("fireControlGroup"));
        fire_control->setAccessibleName(fire_control->title());
        fire_control->setTitle({});
        auto* fire_layout = new QVBoxLayout(fire_control);
        fire_layout->setContentsMargins(12, 8, 12, 8);
        fire_layout->setSpacing(6);
        fire_control_compact_ = new QLabel;
        fire_control_compact_->setObjectName(QStringLiteral("fireControlCompact"));
        fire_control_compact_->setWordWrap(true);
        auto* fire_compact_row = new QHBoxLayout;
        fire_compact_row->addWidget(fire_control_compact_, 1);
        fire_layout->addLayout(fire_compact_row);
        fire_details_toggle_ = new QToolButton;
        fire_details_toggle_->setObjectName(QStringLiteral("fireControlDetailsToggle"));
        fire_details_toggle_->setText(wardogs::i18n::text(QStringLiteral("Подробности поправки")));
        fire_details_toggle_->setCheckable(true);
        fire_details_toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        fire_details_toggle_->setArrowType(Qt::RightArrow);
        fire_compact_row->addWidget(fire_details_toggle_);
        fire_details_ = new QWidget;
        fire_details_->setObjectName(QStringLiteral("fireControlDetails"));
        auto* fire_details_layout = new QVBoxLayout(fire_details_);
        fire_details_layout->setContentsMargins(0, 4, 0, 0);
        fire_control_summary_ = new QLabel;
        fire_control_summary_->setObjectName(QStringLiteral("fireControlSummary"));
        fire_control_summary_->setWordWrap(true);
        fire_details_layout->addWidget(fire_control_summary_);
        terrain_assistance_ = new QLabel;
        terrain_assistance_->setObjectName(QStringLiteral("terrainAssistance"));
        terrain_assistance_->setWordWrap(true);
        fire_layout->addWidget(terrain_assistance_);
        fire_control_reset_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Сбросить поправки")));
        fire_control_reset_->setObjectName(QStringLiteral("resetFireControl"));
        fire_control_reset_->setProperty("quiet", true);
        connect(fire_control_reset_, &QPushButton::clicked, this, &MainWindow::clear_continuous_calibration);
        fire_details_layout->addWidget(fire_control_reset_);
        fire_layout->addWidget(fire_details_);
        fire_details_->hide();
        connect(fire_details_toggle_, &QToolButton::toggled, this, [this](bool expanded) {
            fire_details_->setVisible(expanded);
            fire_details_toggle_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        });
        work_layout->insertWidget(work_layout->indexOf(planning_button), fire_control);
        work_layout->insertWidget(work_layout->indexOf(fire_control), vehicle_result_group_);
        fire_control->hide();
        work_layout->addStretch();

        side_panel_ = new QWidget;
        side_panel_->setObjectName(QStringLiteral("sidePanel"));
        side_panel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        side_panel_->setMaximumWidth(290);
        auto* side = new QVBoxLayout(side_panel_);
        side->setSizeConstraint(QLayout::SetMinimumSize);
        side->setContentsMargins(0, 0, 0, 0);
        side->setSpacing(15);
        auto* readiness_group = new QGroupBox(wardogs::i18n::text(QStringLiteral("ПЕРЕД ВЫСТРЕЛОМ")));
        readiness_group->setObjectName(QStringLiteral("readinessGroup"));
        readiness_group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* readiness_layout = new QVBoxLayout(readiness_group);
        readiness_layout->setContentsMargins(16, 23, 16, 15);
        readiness_ = new QLabel;
        readiness_->setObjectName(QStringLiteral("readiness"));
        readiness_->setWordWrap(true);
        readiness_layout->addWidget(readiness_);
        readiness_layout->addWidget(quick_guide_);
        readiness_layout->addWidget(quick_state_);
        side->addWidget(readiness_group);
        direction_plot_ = new DirectionPlot;
        side->addWidget(direction_plot_);
        auto* history_group = new QGroupBox(wardogs::i18n::text(QStringLiteral("Недавние цели")));
        history_group->setObjectName(QStringLiteral("historyGroup"));
        history_group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* history_layout = new QVBoxLayout(history_group);
        history_layout->setContentsMargins(16, 23, 16, 15);
        history_selector_ = new QComboBox;
        history_selector_->setObjectName(QStringLiteral("targetHistory"));
        history_selector_->setPlaceholderText(wardogs::i18n::text(QStringLiteral("Пока нет целей")));
        history_selector_->setEnabled(false);
        history_layout->addWidget(history_selector_);
        auto* history_note = new QLabel(wardogs::i18n::text(QStringLiteral("До 12 целей в этом сеансе.\nВыберите цель для нового расчёта.")));
        history_note->setObjectName(QStringLiteral("muted"));
        history_note->setWordWrap(true);
        history_layout->addWidget(history_note);
        side->addWidget(history_group);
        auto* reconnect_maps = new QPushButton(wardogs::i18n::text(QStringLiteral("Подключить карты высот…")));
        reconnect_maps->setObjectName(QStringLiteral("reconnectTerrain"));
        connect(reconnect_maps, &QPushButton::clicked, this, [this] { import_local_terrain(); });
        side->addWidget(reconnect_maps);
        auto* tip = new QLabel;
        tip->setObjectName(QStringLiteral("gameTip"));
        tip->setWordWrap(true);
        side->addWidget(tip);
        side->addStretch();
        workspace_layout_->addWidget(work, 1);
        workspace_layout_->addWidget(side_panel_);
        side_panel_->hide();
        session_toggle_ = new QToolButton;
        session_toggle_->setObjectName(QStringLiteral("sessionDetailsToggle"));
        session_toggle_->setText(wardogs::i18n::text(QStringLiteral("История и направление")));
        session_toggle_->setCheckable(true);
        session_toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        session_toggle_->setArrowType(Qt::RightArrow);
        connect(session_toggle_, &QToolButton::toggled, this, [this](bool expanded) {
            side_panel_->setVisible(expanded);
            session_toggle_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        });
        work_layout->removeWidget(planning_button);
        work_layout->removeWidget(manual_toggle_);
        auto* secondary_actions = new QHBoxLayout;
        secondary_actions->addWidget(manual_toggle_);
        secondary_actions->addWidget(session_toggle_);
        secondary_actions->addWidget(planning_button);
        work_layout->insertLayout(work_layout->count() - 1, secondary_actions);
        root->addLayout(workspace_layout_);
        status_ = new QLabel(wardogs::i18n::text(QStringLiteral("Готово. Задайте орудие по подсказке выше — дополнительных настроек не требуется.")));
        status_->setObjectName(QStringLiteral("status"));
        status_->setWordWrap(true);
        status_->setTextFormat(Qt::PlainText);
        QSizePolicy status_policy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        status_policy.setHeightForWidth(true);
        status_->setSizePolicy(status_policy);
        auto* scroll = new QScrollArea;
        scroll->setObjectName(QStringLiteral("mainContentScroll"));
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setObjectName(QStringLiteral("mainContentViewport"));
        scroll->setWidget(content);
        outer->addWidget(scroll, 1);
        auto* footer = new QWidget;
        auto* footer_layout = new QVBoxLayout(footer);
        footer_layout->setContentsMargins(24, 8, 24, 12);
        footer_layout->addWidget(status_);
        outer->addWidget(footer);
        setCentralWidget(app_frame_);
        update_readiness();
        update_terrain_summary();

        connect(manual_base, &QPushButton::clicked, this, [this] { this->manual_base(); });
        connect(base_input_, &QLineEdit::returnPressed, this, [this] { this->manual_base(); });
        connect(manual_target, &QPushButton::clicked, this, [this] { this->manual_target(); });
        connect(target_input_, &QLineEdit::returnPressed, this, [this] { this->manual_target(); });
        connect(mode_button_, &QPushButton::clicked, this, &MainWindow::toggle_mode);
        connect(ghost_button_, &QPushButton::clicked, this, [this](bool enabled) { set_ghost_enabled(enabled); });
        connect(pin_button_, &QPushButton::clicked, this, &MainWindow::enter_pinned_mode);
        connect(game_button_, &QPushButton::clicked, this, [this] {
            if (game_mode_) exit_game_mode();
            else if (!diagnostic_ && !settings_.game_integration_enabled) edit_settings();
            else enter_game_mode(true);
        });
        connect(terrain_selector_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) { on_terrain_changed(); });
        connect(confirm_map_, &QPushButton::clicked, this, [this] { on_terrain_changed(); });
        connect(import_terrain_, &QPushButton::clicked, this, [this] { import_local_terrain(); });
        connect(region_button_, &QPushButton::clicked, this, [this] { begin_region_setup(); });
        connect(base_button_, &QPushButton::clicked, this, [this] { start_ocr(OcrAction::base); });
        connect(target_button_, &QPushButton::clicked, this, [this] { start_ocr(OcrAction::target); });
        connect(quick_target_button_, &QPushButton::clicked, this, &MainWindow::begin_quick_target);
        connect(settings_button, &QPushButton::clicked, this, &MainWindow::edit_settings);
        connect(help_button, &QPushButton::clicked, this, [this] { show_tutorial(); });
        connect(copy_button_, &QPushButton::clicked, this, [this] { copy_solution(); });
        connect(history_selector_, qOverload<int>(&QComboBox::activated), this, [this](int index) {
            recall_target(index);
        });
        connect(calibration_toggle_, &QToolButton::toggled, this, [this](bool expanded) {
            calibration_group_->setVisible(expanded && vehicle_mode_);
            calibration_toggle_->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        });
    }

    QGroupBox* build_calibration_group() {
        auto* group = new QGroupBox;
        auto* layout = new QGridLayout(group);
        layout->setContentsMargins(14, 14, 14, 14);
        layout->setHorizontalSpacing(8);
        layout->setVerticalSpacing(7);
        layout->addWidget(new QLabel, 0, 0);
        layout->addWidget(new QLabel(wardogs::i18n::text(QStringLiteral("Текущая цель"))), 0, 1);
        layout->addWidget(new QLabel(wardogs::i18n::text(QStringLiteral("Фактическое попадание"))), 0, 2);
        layout->addWidget(new QLabel(wardogs::i18n::text(QStringLiteral("Траектория"))), 0, 3);
        continuous_aim_ = new QLineEdit;
        continuous_aim_->setObjectName(QStringLiteral("continuousAim"));
        continuous_aim_->setReadOnly(true);
        continuous_aim_->setPlaceholderText(wardogs::i18n::text(QStringLiteral("Текущая цель")));
        continuous_impact_ = new QLineEdit;
        continuous_impact_->setObjectName(QStringLiteral("continuousImpact"));
        continuous_impact_->setPlaceholderText(wardogs::i18n::text(QStringLiteral("OCR или вручную")));
        continuous_arc_ = make_arc_button();
        continuous_arc_->setToolTip(wardogs::i18n::text(QStringLiteral("Траектория для поправок")));
        layout->addWidget(new QLabel(wardogs::i18n::text(QStringLiteral("Поправка"))), 1, 0);
        layout->addWidget(continuous_aim_, 1, 1);
        layout->addWidget(continuous_impact_, 1, 2);
        layout->addWidget(continuous_arc_, 1, 3);

        calibration_ocr_ = new QPushButton(wardogs::i18n::text(QStringLiteral("OCR попадания")));
        calibration_ocr_->setIcon(ui_icon(UiGlyph::scan));
        calibration_ocr_->setProperty("quiet", true);
        calibration_manual_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Записать попадание")));
        calibration_manual_->setIcon(ui_icon(UiGlyph::location));
        calibration_manual_->setProperty("quiet", true);
        clear_continuous_ = new QPushButton(wardogs::i18n::text(QStringLiteral("Сбросить поправки")));
        clear_continuous_->setObjectName(QStringLiteral("clearContinuousCalibration"));
        clear_continuous_->setIcon(ui_icon(UiGlyph::clear));
        clear_continuous_->setProperty("quiet", true);
        layout->addWidget(calibration_ocr_, 2, 0, 1, 2);
        layout->addWidget(calibration_manual_, 2, 2, 1, 2);
        layout->addWidget(clear_continuous_, 3, 0, 1, 4);
        calibration_summary_ = new QLabel(
            wardogs::i18n::text(QStringLiteral("Можно стрелять сразу. Если нужно, запишите промах по текущей цели: он уточнит только эту траекторию рядом с целью.")));
        calibration_summary_->setObjectName(QStringLiteral("muted"));
        calibration_summary_->setWordWrap(true);
        layout->addWidget(calibration_summary_, 4, 0, 1, 4);
        connect(calibration_ocr_, &QPushButton::clicked, this,
                [this] { start_ocr(OcrAction::calibration_impact); });
        connect(calibration_manual_, &QPushButton::clicked, this,
                &MainWindow::record_manual_continuous_impact);
        connect(continuous_impact_, &QLineEdit::returnPressed, this,
                &MainWindow::record_manual_continuous_impact);
        connect(clear_continuous_, &QPushButton::clicked, this,
                &MainWindow::clear_continuous_calibration);
        update_continuous_controls();
        return group;
    }

    QPushButton* make_arc_button() {
        auto* button = new QPushButton;
        button->setObjectName(QStringLiteral("arcToggle"));
        button->setToolTip(wardogs::i18n::text(QStringLiteral("Переключить настильную / навесную траекторию")));
        set_arc_button(button, wardogs::Arc::low);
        connect(button, &QPushButton::clicked, this, &MainWindow::toggle_ghost_arc);
        return button;
    }

    static void set_arc_button(QPushButton* button, wardogs::Arc arc) {
        const bool high = arc == wardogs::Arc::high;
        button->setText(high ? wardogs::i18n::text(QStringLiteral("Навесная")) : wardogs::i18n::text(QStringLiteral("Настильная")));
        button->setProperty("trajectory", high ? QStringLiteral("high")
                                                : QStringLiteral("low"));
        button->setProperty("highlighted", high);
        button->style()->unpolish(button);
        button->style()->polish(button);
        button->update();
    }

    void update_mode_button() {
        mode_button_->setIcon(weapon_mode_icon(vehicle_mode_));
        mode_button_->setText(vehicle_mode_ ? wardogs::i18n::text(QStringLiteral("SPH-2 · Артиллерия")) : wardogs::i18n::text(QStringLiteral("L81 · Миномёт")));
        mode_button_->setToolTip(vehicle_mode_
            ? wardogs::i18n::text(QStringLiteral("Переключить на миномёт L81"))
            : wardogs::i18n::text(QStringLiteral("Переключить на SPH-2")));
        mode_button_->setAccessibleName(vehicle_mode_
            ? wardogs::i18n::text(QStringLiteral("SPH-2: переключить на L81"))
            : wardogs::i18n::text(QStringLiteral("L81: переключить на SPH-2")));
    }

    void toggle_mode() {
        reset_hud_observation();
        advance_input_epoch();
        invalidate_accuracy_predictions();
        vehicle_mode_ = !vehicle_mode_;
        try { register_mouse_trigger(); }
        catch (const std::exception& error) {
            wardogs::log_warning("mouse.registration_failed error=" + std::string(error.what()));
            set_status(error_text(error), true);
        }
        wardogs::log_info(std::string("weapon.selected weapon=") + (vehicle_mode_ ? "sph2" : "l81"));
        update_mode_button();
        update_action_labels();
        terrain_group_->show();
        calibration_toggle_->setVisible(vehicle_mode_);
        calibration_group_->setVisible(vehicle_mode_ && calibration_toggle_->isChecked());
        findChild<QGroupBox*>(QStringLiteral("fireControlGroup"))->setVisible(vehicle_mode_);
        vehicle_result_group_->setVisible(vehicle_mode_);
        mortar_result_group_->setVisible(!vehicle_mode_);
        if (target_) {
            const bool warning = show_result(*target_);
            if (!warning)
                set_status(vehicle_mode_
                    ? sph2_workflow_hint()
                    : wardogs::i18n::text(QStringLiteral("L81: дальность, азимут и табличная наводка для 132–684 м.")));
        } else {
            set_status(vehicle_mode_
                ? wardogs::i18n::text(QStringLiteral("SPH-2: задайте орудие и цель. Поправка по попаданию необязательна."))
                : wardogs::i18n::text(QStringLiteral("L81: дальность, азимут и табличная наводка для 132–684 м.")));
        }
        if (ocr_hold_) set_status(wardogs::i18n::text(QStringLiteral("Проверка OCR отменена при смене орудия. Наводка скрыта · введите или захватите цель заново.")), true);
        sync_pinned_result();
        sync_ghost_solution();
        fit_window_to_content();
        QTimer::singleShot(0, this, [this] { fit_window_to_content(); });
    }

    void fit_window_to_content() {
        const QRect available = screen() ? screen()->availableGeometry() : QRect(0, 0, 1280, 900);
        const int max_width = std::max(320, available.width() - 32);
        const int max_height = std::max(240, available.height() - 48);
        setMinimumSize(std::min(640, max_width), std::min(420, max_height));
        resize(std::min(880, max_width), std::min(720, max_height));
    }

    void change_language(wardogs::UiLanguage value) {
        if (value == settings_.language) return;
        wardogs::i18n::watch(this);
        settings_.language = value;
        wardogs::i18n::set_language(value);
        update_coordinates();
        update_action_labels();
        update_engine_summary();
        update_region_summary();
        if (tray_) tray_->setToolTip(game_mode_
            ? wardogs::i18n::text(QStringLiteral("WARDOGS · режим игры · ")) + qtext(settings_.exit_game_mode_hotkey)
            : QStringLiteral("WARDOGS Fire Control"));
        if (!diagnostic_) {
            try { wardogs::save_settings(settings_); }
            catch (const std::exception& error) {
                set_status(wardogs::i18n::text(QStringLiteral("Язык изменён для этого сеанса. Сохранить не удалось: ")) + error_text(error), true);
            }
            wardogs_ui::install_unlock_jump_list_task();
        }
        updateGeometry();
    }

    static QString game_map_name(wardogs::GameMap map) {
        switch (map) {
        case wardogs::GameMap::unselected: return wardogs::i18n::text(QStringLiteral("Выберите текущую карту…"));
        case wardogs::GameMap::bakurani: return wardogs::i18n::text(QStringLiteral("Бакурани / Bakurani"));
        case wardogs::GameMap::ozeti: return wardogs::i18n::text(QStringLiteral("Озети / Ozeti"));
        case wardogs::GameMap::zestafona: return wardogs::i18n::text(QStringLiteral("Зестафона / Zestafona"));
        case wardogs::GameMap::sabatulo: return wardogs::i18n::text(QStringLiteral("Сабатуло / Sabatulo"));
        case wardogs::GameMap::training: return wardogs::i18n::text(QStringLiteral("Стрельбище · высот нет"));
        case wardogs::GameMap::other: return wardogs::i18n::text(QStringLiteral("Другая карта · высот нет"));
        }
        return wardogs::i18n::text(QStringLiteral("Выберите текущую карту…"));
    }

    static QString game_map_card_name(wardogs::GameMap map) {
        // The selector explains height availability; the mini card has its own
        // current height state and should name the map without duplicating it.
        if (map == wardogs::GameMap::training)
            return wardogs::i18n::text(QStringLiteral("Стрельбище"));
        if (map == wardogs::GameMap::other)
            return wardogs::i18n::text(QStringLiteral("Другая карта"));
        return game_map_name(map);
    }

    wardogs::GameMap selected_game_map() const {
        return static_cast<wardogs::GameMap>(terrain_selector_->currentData().toInt());
    }

    void update_terrain_summary(std::optional<double> height_delta = std::nullopt) {
        terrain_summary_->setToolTip({});
        // Map instructions are already the next action. Keep the full status
        // for diagnostics/tooltips; an actual missing-height failure shows it.
        terrain_summary_->hide();
        confirm_map_->setEnabled(!terrain_loading_ && selected_game_map() != wardogs::GameMap::unselected);
        import_terrain_->setEnabled(!terrain_importing_);
        confirm_map_->setVisible(!map_confirmed_);
        import_terrain_->setVisible(!map_confirmed_ && !terrain_loading_ && !terrain_syncing_ &&
            wardogs::game_map_has_terrain(selected_game_map()) &&
            std::none_of(terrain_discovery_.installed.begin(), terrain_discovery_.installed.end(), [&](const auto& map) {
                return qtext(std::wstring{wardogs::game_map_key(selected_game_map())}) == QString::fromStdString(map.spec.map_id);
            }));
        if (terrain_loading_) {
            terrain_summary_->setText(wardogs::i18n::text(QStringLiteral("Проверяю карту… Окно остаётся доступным.")));
            terrain_selector_->setToolTip(terrain_summary_->text());
            return;
        }
        if (!map_confirmed_) {
            terrain_summary_->setText(selected_game_map() == wardogs::GameMap::unselected
                ? wardogs::i18n::text(QStringLiteral("Перед расчётом выберите карту, на которой играете."))
                : wardogs::i18n::text(QStringLiteral("Подтвердите текущую карту перед расчётом. Прошлый выбор не определяет новый матч.")));
            terrain_selector_->setToolTip(terrain_summary_->text());
            return;
        }
        if (!terrain_map_) {
            terrain_summary_->setText(wardogs::i18n::text(QStringLiteral("Карта подтверждена · без высот")));
            terrain_summary_->setToolTip(game_map_card_name(current_game_map_) +
                wardogs::i18n::text(QStringLiteral(". Рельеф не учтён: высоты орудия и цели считаются равными.")));
            terrain_selector_->setToolTip(terrain_summary_->toolTip());
            return;
        }
        auto text = game_map_name(current_game_map_) +
                    (vehicle_mode_ ? wardogs::i18n::text(QStringLiteral(" · высоты подключены для SPH-2"))
                                   : wardogs::i18n::text(QStringLiteral(" · L81 использует прежнюю таблицу без поправки высоты")));
        if (current_game_map_ == wardogs::GameMap::sabatulo || terrain_map_->compact())
            text += wardogs::i18n::text(QStringLiteral("\nСетка земли ≈ 8 м. Крыши и мосты не учитываются."));
        if (vehicle_mode_ && base_set_ && height_delta) {
            const auto base_height = terrain_->height_at(base_);
            if (base_height) text += wardogs::i18n::text(QStringLiteral("\nВысота по карте · орудие: %1 м")).arg(*base_height, 0, 'f', 1);
            if (target_) {
                const auto target_height = terrain_->height_at(*target_);
                if (target_height) text += wardogs::i18n::text(QStringLiteral(" · цель: %1 м")).arg(*target_height, 0, 'f', 1);
            }
        }
        if (height_delta) {
            const auto value = QString::number(*height_delta, 'f', 1);
            text += wardogs::i18n::text(QStringLiteral(" · перепад высоты цели ")) +
                    (*height_delta >= 0.0 ? QStringLiteral("+") : QString{}) +
                    value + QStringLiteral(" m");
        }
        terrain_summary_->setToolTip(text);
        terrain_selector_->setToolTip(text);
        terrain_summary_->setText(vehicle_mode_
            ? (terrain_map_->embedded() ? wardogs::i18n::text(QStringLiteral("Карта подтверждена · высоты встроены"))
                                       : wardogs::i18n::text(QStringLiteral("Карта подтверждена · высоты подключены")))
            : wardogs::i18n::text(QStringLiteral("Карта подтверждена · L81 без поправки высоты")));
    }

    std::optional<double> terrain_height(wardogs::Point point) {
        if (!map_confirmed_) throw std::invalid_argument("Сначала выберите и подтвердите текущую карту");
        if (!terrain_) {
            if (wardogs::game_map_has_terrain(current_game_map_))
                throw std::invalid_argument("Для выбранной карты не загружены проверенные данные высот");
            return 0.0;
        }
        return terrain_->height_at(point);
    }

    double target_height_delta(wardogs::Point target) {
        const auto base_height = terrain_height(base_);
        const auto target_height = terrain_height(target);
        if (!base_height)
            throw std::invalid_argument("Орудие находится за пределами высотной карты");
        if (!target_height)
            throw std::invalid_argument("Цель находится за пределами высотной карты");
        return *target_height - *base_height;
    }

    void on_terrain_changed() {
        ++terrain_generation_;
        terrain_loading_ = false;
        enter_game_after_terrain_ = false;
        automatic_analysis_.reset();
        const bool incomplete_base = base_capture_pending_;
        const bool incomplete_target = ocr_hold_ || pending_ocr_.has_value();
        advance_input_epoch();
        ++calibration_epoch_;
        const auto selected = selected_game_map();
        const bool different_map = current_game_map_ != wardogs::GameMap::unselected && selected != current_game_map_;
        const bool had_data = has_calibration_data();
        terrain_had_data_ = had_data;
        terrain_different_map_ = different_map;
        map_confirmed_ = false;
        terrain_.reset();
        terrain_map_.reset();
        current_game_map_ = selected;
        wardogs::log_info("terrain.selection_requested map=" +
            utf8(qtext(std::wstring{wardogs::game_map_key(selected)})) + " confirmed=0");
        invalidate_corrections();
        ocr_hold_ = false;
        base_capture_pending_ = false;
        if (different_map || incomplete_base) {
            base_set_ = false;
            target_.reset();
            base_input_->clear();
            target_input_->clear();
            history_.clear();
            history_selector_->clear();
            history_selector_->setEnabled(false);
            update_coordinates();
        } else if (incomplete_target) {
            target_.reset();
            target_input_->clear();
            update_coordinates();
        }
        clear_result(wardogs::i18n::text(QStringLiteral("Выберите и подтвердите текущую карту")));
        if (selected == wardogs::GameMap::unselected) {
            update_terrain_summary();
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Перед расчётом выберите текущую карту.")));
            return;
        }
        if (wardogs::game_map_has_terrain(selected)) {
            terrain_loading_ = true;
            const wardogs::TerrainTaskRequest request{terrain_generation_, wardogs::TerrainTaskKind::load_map,
                utf8(qtext(std::wstring{wardogs::game_map_key(selected)})), std::nullopt};
            if (!terrain_tasks_ || !terrain_tasks_->submit(request)) {
                terrain_loading_ = false;
                set_status(wardogs::i18n::text(QStringLiteral("Проверка карты недоступна. Повторите подтверждение.")), true);
            }
            update_terrain_summary();
            update_readiness();
            return;
        }
        finish_terrain_confirmation(had_data, different_map);
    }

    void finish_terrain_confirmation(bool had_data, bool different_map) {
        const auto selected = current_game_map_;
        map_confirmed_ = true;
        settings_.last_game_map = selected;
        try { if (!diagnostic_) wardogs::save_settings(settings_); }
        catch (const std::exception& error) {
            wardogs::log_warning("settings.game_map_save_failed error=" + std::string(error.what()));
        }
        std::ostringstream diagnostic;
        diagnostic << "terrain.selected map=" << utf8(qtext(std::wstring{wardogs::game_map_key(selected)}))
                   << " heights=" << static_cast<bool>(terrain_) << " coordinates_cleared=" << different_map;
        wardogs::log_info(diagnostic.str());
        if (had_data)
            calibration_summary_->setText(
                wardogs::i18n::text(QStringLiteral("Рельеф изменён. Поправки по прежним попаданиям сброшены.")));
        // Replace the selection prompt as soon as the map is confirmed, even
        // when no coordinates have been entered yet.
        if (!target_) {
            clear_result(base_set_ ? wardogs::i18n::text(QStringLiteral("Орудие задано · укажите цель"))
                                   : wardogs::i18n::text(QStringLiteral("Укажите положение орудия и цель")));
        } else {
            update_terrain_summary();
        }
        update_readiness();
        if (target_ && show_result(*target_)) return;
        if (terrain_map_)
            set_status(wardogs::i18n::text(QStringLiteral("Загружен рельеф ")) +
                       game_map_name(selected) +
                       (different_map ? wardogs::i18n::text(QStringLiteral(" · заново задайте орудие и цель"))
                                      : wardogs::i18n::text(QStringLiteral(" · SPH-2 учитывает перепад высоты"))));
        else
            set_status(game_map_card_name(selected) + wardogs::i18n::text(QStringLiteral(" · рельеф не учтён")) +
                       (had_data ? wardogs::i18n::text(QStringLiteral(" · прежние поправки сброшены"))
                                 : QString{}));
    }

    std::unique_ptr<QFileDialog> make_terrain_folder_dialog() {
        auto dialog = std::make_unique<QFileDialog>(this,
            wardogs::i18n::text(QStringLiteral("Папка ранее полученных карт высот")));
        dialog->setOption(QFileDialog::DontUseNativeDialog);
        dialog->setOption(QFileDialog::ShowDirsOnly);
        dialog->setFileMode(QFileDialog::Directory);
        dialog->resize(780, 520);
        // Translated metadata headings must fit at every DPI; file names stay
        // resizable and retain their ordinary file-dialog elision behavior.
        for (auto* tree : dialog->findChildren<QTreeView*>()) {
            tree->header()->setStretchLastSection(false);
            for (int column = 1; column < tree->header()->count(); ++column)
                tree->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
        }
        return dialog;
    }

    void import_local_terrain() {
        if (busy_ || selecting_ || terrain_importing_) { set_status(wardogs::i18n::text(QStringLiteral("Дождитесь окончания текущего действия"))); return; }
        const auto dialog = make_terrain_folder_dialog();
        if (dialog->exec() != QDialog::Accepted || dialog->selectedFiles().isEmpty()) return;
        const auto folder = dialog->selectedFiles().front();
        terrain_importing_ = true;
        if (!terrain_tasks_ || !terrain_tasks_->submit({terrain_generation_, wardogs::TerrainTaskKind::import_maps,
            {}, std::filesystem::path{folder.toStdWString()}})) {
            terrain_importing_ = false;
            set_status(wardogs::i18n::text(QStringLiteral("Подключение карт уже выполняется. Дождитесь завершения.")), true);
        } else set_status(wardogs::i18n::text(QStringLiteral("Подключаю карты высот… Можно продолжать работу.")));
        update_terrain_summary();
    }

    void start_terrain_tasks() {
        const QPointer<MainWindow> self(this);
        terrain_tasks_ = std::make_unique<wardogs::TerrainTaskRunner>([self](auto result) {
            if (self) QMetaObject::invokeMethod(self, [self, result] {
                if (self && !self->closing_) self->finish_terrain_task(result);
            }, Qt::QueuedConnection);
        });
        if (diagnostic_) return;
        // A map selection can supersede an ordinary discovery request. Keep
        // startup sync independent so it always checks all four maps.
        terrain_sync_ = std::make_unique<wardogs::TerrainSyncController>(this, [this](auto result) {
            if (closing_) return;
            terrain_syncing_ = false;
            terrain_discovery_ = std::move(result.available);
            update_terrain_summary();
            if (map_confirmed_ || terrain_loading_ || current_game_map_ != selected_game_map() ||
                !wardogs::game_map_has_terrain(current_game_map_)) return;
            const auto key = utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}));
            if (std::any_of(terrain_discovery_.installed.begin(), terrain_discovery_.installed.end(),
                    [&](const auto& map) { return map.spec.map_id == key; }))
                on_terrain_changed();
            else set_status(wardogs::i18n::text(QStringLiteral("Проверенные высоты выбранной карты недоступны")), true);
        });
        terrain_syncing_ = true;
        terrain_sync_->start();
    }

    void finish_terrain_task(const wardogs::TerrainTaskRunner::Result& result) {
        if (closing_ || !result) return;
        if (result->request.kind == wardogs::TerrainTaskKind::discovery) {
            if (!result->error.empty()) {
                set_status(wardogs::i18n::text(QStringLiteral("Не удалось проверить карты: ")) +
                    error_text(std::runtime_error(result->error)), true);
                return;
            }
            terrain_discovery_ = result->discovery;
            update_terrain_summary();
            return;
        }
        if (result->request.kind == wardogs::TerrainTaskKind::import_maps) {
            terrain_importing_ = false;
            if (!result->error.empty()) {
                update_terrain_summary();
                set_status(wardogs::i18n::text(QStringLiteral("Не удалось подключить высоты: ")) +
                    error_text(std::runtime_error(result->error)), true);
                return;
            }
            terrain_discovery_ = result->discovery;
            // Unrelated imports and failed folders must not erase a useful
            // local correction. Reload only an unavailable selected map.
            if (!map_confirmed_ && !terrain_loading_ && wardogs::game_map_has_terrain(selected_game_map()) &&
                std::any_of(terrain_discovery_.installed.begin(), terrain_discovery_.installed.end(), [&](const auto& entry) {
                    return QString::fromStdString(entry.spec.map_id).toStdWString() == wardogs::game_map_key(selected_game_map());
                })) on_terrain_changed();
            else update_terrain_summary();
            if (!result->imported.problems.empty()) {
                QStringList errors;
                for (const auto& problem : result->imported.problems) errors.push_back(wardogs::i18n::text(qtext(problem)));
                set_status(wardogs::i18n::text(QStringLiteral("Подключены карты: %1. %2")).arg(result->imported.installed.size()).arg(errors.join(QStringLiteral("; "))), true);
            } else set_status(wardogs::i18n::text(QStringLiteral("Локальные высоты подключены · карт: %1.")).arg(result->imported.installed.size()));
            return;
        }
        // A changed selection, including switching to a map without heights,
        // invalidates a completed read. It must never confirm a stale map.
        if (result->request.generation != terrain_generation_ || result->request.map_id !=
            utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))) {
            wardogs::log_info("terrain.stale_result_discarded generation=" + std::to_string(result->request.generation));
            return;
        }
        terrain_loading_ = false;
        if (!result->error.empty() || !result->package || !result->map) {
            if (terrain_syncing_) {
                update_terrain_summary();
                set_status(wardogs::i18n::text(QStringLiteral("Идёт обновление карт. Выбранная карта подключится автоматически.")));
                return;
            }
            enter_game_after_terrain_ = false;
            update_terrain_summary();
            terrain_summary_->setText(wardogs::i18n::text(QStringLiteral("Высоты выбранной карты недоступны. Подключите проверенные локальные данные; расчёт заблокирован.")));
            terrain_summary_->show();
            import_terrain_->show();
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Карта не подтверждена: ")) +
                (result->error.empty() ? wardogs::i18n::text(QStringLiteral("Проверенные высоты выбранной карты недоступны"))
                                      : error_text(std::runtime_error(result->error))), true);
            return;
        }
        terrain_ = std::move(result->package);
        terrain_map_ = result->map;
        std::erase_if(terrain_discovery_.installed, [&](const auto& entry) { return entry.spec.map_id == result->request.map_id; });
        terrain_discovery_.installed.push_back(*result->map);
        finish_terrain_confirmation(terrain_had_data_, terrain_different_map_);
        if (std::exchange(enter_game_after_terrain_, false) && !QApplication::activeModalWidget()) enter_game_mode(false);
    }

    bool has_calibration_data() const {
        return continuous_calibration_ && continuous_calibration_->sample_count() > 0;
    }

    void update_continuous_controls() {
        continuous_aim_->setEnabled(true);
        continuous_impact_->setEnabled(true);
        continuous_arc_->setEnabled(true);
        clear_continuous_->setEnabled(true);
    }

    void update_calibration_summary() {
        if (!calibration_summary_) return;
        calibration_summary_->setText(has_calibration_data()
            ? wardogs::i18n::text(QStringLiteral("Учтено попаданий: %1/%2. Согласованные поправки азимута и MIL могут заранее уточнять новые цели внутри изученной области этой стоянки и траектории."))
                .arg(continuous_calibration_->sample_count()).arg(wardogs::maximum_continuous_observations)
            : wardogs::i18n::text(QStringLiteral("Можно стрелять сразу. Поправка необязательна: после выстрела по показанным азимуту и MIL наведите курсор на фактическое попадание и нажмите %1 до смены цели или траектории."))
                .arg(qtext(settings_.impact_hotkey)));
    }

    std::optional<wardogs::Arc> effective_vehicle_arc() const {
        if (!vehicle_mode_) return std::nullopt;
        return wardogs::effective_ghost_arc(low_result_.has_value(), high_result_.has_value(),
                                            settings_.ghost_reticle.preferred_arc);
    }

    QString sph2_workflow_hint() const {
        if (!map_confirmed_) return wardogs::i18n::text(QStringLiteral("Сначала выберите и подтвердите текущую карту"));
        const auto arc = effective_vehicle_arc();
        if (!arc) return wardogs::i18n::text(QStringLiteral("Наводка недоступна · выберите цель в диапазоне SPH-2"));
        auto text = *arc == wardogs::Arc::low ? wardogs::i18n::text(QStringLiteral("Настильная")) : wardogs::i18n::text(QStringLiteral("Навесная"));
        text += QStringLiteral(" · ") + game_map_name(current_game_map_);
        text += terrain_map_ ? wardogs::i18n::text(QStringLiteral(" · рельеф учтён")) : wardogs::i18n::text(QStringLiteral(" · рельеф не учтён"));
        text += wardogs::i18n::text(QStringLiteral(" · смена %1")).arg(qtext(settings_.ghost_arc_hotkey));
        text += wardogs::i18n::text(QStringLiteral("\n%1 у попадания — необязательная поправка."))
            .arg(qtext(settings_.impact_hotkey));
        return text;
    }

    std::optional<wardogs::ShotEvidenceContext> current_shot_context() const {
        const auto arc = effective_vehicle_arc();
        if (!map_confirmed_ || !vehicle_mode_ || !base_set_ || !target_ || base_capture_pending_ || !arc)
            return std::nullopt;
        return wardogs::ShotEvidenceContext{
            utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)})), base_, *arc};
    }

    void clear_hud_reading() {
        if (hud_freshness_timer_) hud_freshness_timer_->stop();
        hud_reading_.reset();
        hud_reading_target_.reset();
        hud_reading_epoch_ = 0;
        if (fire_control_compact_) fire_control_compact_->setToolTip({});
        sync_pinned_status();
    }

    void arm_hud_freshness_timer() {
        if (!hud_freshness_timer_ || !hud_reading_ || closing_) return;
        const auto now = GetTickCount64();
        const auto age = now >= hud_reading_at_ms_ ? now - hud_reading_at_ms_ : 1001ULL;
        const auto remaining = age <= 1000 ? 1001 - age : 1ULL;
        // This guard reads no pixels and starts no OCR. Check focus at most
        // every 100 ms, and wake at the exact sight-expiry deadline.
        hud_freshness_timer_->start(static_cast<int>(std::min(100ULL, remaining)));
    }

    void refresh_hud_freshness() {
        if (!hud_reading_) return;
        const auto alignment = current_aim_alignment();
        if (alignment.reason == wardogs::AimAlignmentReason::invalid_context ||
            alignment.reason == wardogs::AimAlignmentReason::future_capture ||
            alignment.reason == wardogs::AimAlignmentReason::stale_capture) {
            // Expired display evidence must turn neutral immediately, while
            // the first frame may still form a pair within the session's
            // separate 2.5-second agreement window. Fire intent validates age.
            if (alignment.reason != wardogs::AimAlignmentReason::stale_capture)
                observed_shots_.invalidate_sight(GetTickCount64());
            clear_hud_reading();
            return;
        }
        arm_hud_freshness_timer();
    }

    void reset_hud_observation() {
        observed_shots_.cancel(GetTickCount64());
        ++hud_epoch_;
        hud_context_.reset();
        clear_hud_reading();
        hud_window_ = 0;
    }

    void ensure_hud_context(const wardogs::ShotEvidenceContext& context) {
        if (!hud_context_ || *hud_context_ != context) {
            reset_hud_observation();
            hud_context_ = context;
            observed_shots_.begin_context(context, ++hud_epoch_, GetTickCount64());
        }
    }

    void quarantine_fire_intent(wardogs::FireIntentEvent event, const char* reason) {
        if (hud_context_ && hud_window_ && (event.foreground_window == hud_window_ ||
                (event.multiple_presses && event.foreground_changed))) {
            const auto latest_press = event.multiple_presses && event.last_timestamp_ms
                ? event.last_timestamp_ms : event.timestamp_ms;
            observed_shots_.invalidate_correlation(GetTickCount64(),
                event.timestamp_verified ? std::optional<std::uint64_t>{latest_press} : std::nullopt);
            clear_hud_reading();
            wardogs::log_info(std::string("shot.fire_intent_refused reason=") + reason);
        }
    }

    void observe_fire_intent(wardogs::FireIntentEvent event) {
        if (!event.timestamp_verified) {
            quarantine_fire_intent(event, "unverified_physical_press_time");
            return;
        }
        if (event.multiple_presses) {
            quarantine_fire_intent(event, "coalesced_physical_presses");
            return;
        }
        if (closing_ || application_paused_ || !settings_.game_integration_enabled ||
            !vehicle_mode_ || selecting_ || QApplication::activeModalWidget() ||
            !wardogs_is_foreground() || event.foreground_window !=
                reinterpret_cast<std::uintptr_t>(GetForegroundWindow())) {
            // The physical press may precede Alt+Tab or a queued UI callback.
            // Ignoring a press from our last observed game window would leave
            // an earlier pending shot falsely unique. Quarantine that link,
            // preserving HUD history so it cannot fall back to assumed aim.
            quarantine_fire_intent(event, "foreground_or_mode_changed");
            return;
        }
        const auto context = current_shot_context();
        if (!context || !target_) return;
        ensure_hud_context(*context);
        if (event.foreground_window != hud_window_)
            observed_shots_.invalidate_sight(GetTickCount64());
        const wardogs::ShotImpactQuery query{*context, hud_epoch_, *target_, target_height_delta(*target_)};
        const auto update = observed_shots_.fire_intent(query, event.timestamp_ms, GetTickCount64());
        wardogs::log_info("shot.fire_intent reason=" + std::to_string(static_cast<int>(update.reason)) +
            " hud_epoch=" + std::to_string(hud_epoch_) + " pressed_at_ms=" +
            std::to_string(event.timestamp_ms) + " physical_shot_verified=0");
        if (update.intent) {
            const auto& frozen = *update.intent;
            std::ostringstream log; log.imbue(std::locale::classic()); log.precision(17);
            log << "shot.sight_frozen intent_id=" << frozen.intent_id << " hud_epoch=" << frozen.epoch
                << " command_id=" << frozen.command_id << " sight_captured_at_ms=" << frozen.last_sight_capture_ms
                << " pressed_at_ms=" << frozen.pressed_at_ms << " bearing=" << frozen.firing.bearing_deg
                << " mil=" << frozen.firing.mil;
            if (frozen.bearing_uncertainty_deg) log << " bearing_uncertainty_deg=" << *frozen.bearing_uncertainty_deg;
            if (frozen.mil_uncertainty) log << " mil_uncertainty=" << *frozen.mil_uncertainty;
            wardogs::log_info(log.str());
        }
    }

    wardogs::ShotEvidenceUpdate observe_hud_frame(const wardogs::AcceptedSightFrame& frame,
                                                 std::uint64_t now_ms) {
        auto update = observed_shots_.observe(frame, now_ms);
        if (update.reason == wardogs::ShotEvidenceReason::invalid_frame && frame.ammo &&
            frame.ammo_channel == "sph2_single_shell") {
            // A valid HUD can show aim outside the selected ballistic arc
            // after firing. Its independent counter still corroborates the
            // frozen pre-press sight; it must never create a fresh sight pose.
            wardogs::DischargeFrameEvidence partial;
            partial.id = frame.id; partial.timestamp_ms = frame.timestamp_ms; partial.epoch = frame.epoch;
            partial.source_started_at_ms = frame.source_started_at_ms;
            partial.context = frame.context; partial.foreground_verified = frame.foreground_verified;
            partial.ammo = frame.ammo; partial.ammo_channel = frame.ammo_channel;
            partial.stabilized = frame.stabilized; partial.shot_camera = frame.shot_camera;
            update = observed_shots_.observe_discharge(partial, now_ms);
        }
        return update;
    }

    void capture_impact_context(OcrMessage& context) {
        const auto arc = effective_vehicle_arc();
        if (!map_confirmed_ || !vehicle_mode_ || !base_set_ || !target_ || base_capture_pending_ || ocr_hold_ || !arc)
            throw std::invalid_argument("Сначала получите действующую наводку SPH-2 для цели");
        context.impact_target = target_;
        context.input_epoch = input_epoch_;
        context.calibration_epoch = calibration_epoch_;
        const auto& solution = *(*arc == wardogs::Arc::low ? low_result_ : high_result_);
        const auto displayed = wardogs::displayed_firing_command(solution);
        context.impact_firing = wardogs::FiringSnapshot{
            *target_, *arc, displayed.bearing_deg, displayed.mil, target_height_delta(*target_)};
        context.impact_computed = solution;
        context.impact_observation_id = std::to_string(++observation_sequence_);
        context.impact_command_id = command_ids_[*arc == wardogs::Arc::low ? 0U : 1U];
        if (const auto observed_context = current_shot_context(); hud_context_ && observed_context) {
            const wardogs::ShotImpactQuery query{*observed_context, hud_epoch_, *target_, target_height_delta(*target_)};
            const auto association = observed_shots_.reserve_impact(query, GetTickCount64());
            if (association.reservation) {
                context.impact_hud_reservation = association.reservation;
                context.impact_firing = association.reservation->shot.firing;
                context.impact_command_id = std::to_string(association.reservation->shot.command_id);
                // Freeze identity now; reserve again at commit. OCR retries,
                // copies and cancellations cannot leak a live reservation.
                (void)observed_shots_.release(association.reservation->reservation_id, GetTickCount64());
            } else if (association.reason != wardogs::ShotEvidenceReason::no_hud_evidence) {
                throw std::invalid_argument("Выстрел не связан однозначно с показаниями прицела. Поправка не применена.");
            }
        }
    }

    bool restore_failed_impact_guidance(const OcrMessage& context) {
        // A failed landing read does not invalidate the unchanged target's
        // firing solution. Never restore a different target/model or dismiss
        // a review that still requires an explicit decision.
        if (context.action != OcrAction::calibration_impact || pending_ocr_ ||
            context.input_epoch != input_epoch_ || context.calibration_epoch != calibration_epoch_ ||
            !vehicle_mode_ || !base_set_ || !target_ || base_capture_pending_ ||
            !context.impact_target || *context.impact_target != *target_ ||
            !context.impact_firing) return false;
        const bool preserve_error = status_->property("error").toBool();
        const auto preserved_status = status_->text();
        ocr_hold_ = false;
        try {
            show_result(*target_);
            if (effective_vehicle_arc()) {
                map_retry_event_.reset();
                update_readiness();
                // Restoring a single available arc can publish its warning;
                // keep the rejection that explains why the impact was refused.
                if (preserve_error && (!status_->property("error").toBool() || status_->text() != preserved_status))
                    set_status(preserved_status, true);
                return true;
            }
        } catch (const std::exception& error) {
            wardogs::log_warning("impact.guidance_restore_failed error=" + std::string(error.what()));
        }
        ocr_hold_ = true;
        clear_result(wardogs::i18n::text(QStringLiteral("Наводка недоступна · заново задайте цель SPH-2")));
        update_readiness();
        return false;
    }

    void accuracy_collection_failed(const std::string& reason) {
        wardogs::log_warning("accuracy.collection_failed reason=" + reason);
        if (closing_ || accuracy_storage_warning_) return;
        accuracy_storage_warning_ = true;
        set_status(wardogs::i18n::text(QStringLiteral("Автосохранение наблюдений недоступно. Расчёт и Alt+I продолжают работать; подробности в журнале.")), true);
    }

    void start_accuracy_collection() {
        // Diagnostics never construct a writer at the user's profile path.
        // No pixels/HUD polling or physical-input subscriptions are involved.
        if (diagnostic_) return;
        const QPointer<MainWindow> self(this);
        try {
            accuracy_writer_ = std::make_unique<wardogs::AccuracyObservationWriter>(
                wardogs::accuracy_observations_path(), [self](std::string error) {
                    if (error.empty()) return;
                    wardogs::log_warning("accuracy.storage_failed reason=" + error);
                    if (self) QMetaObject::invokeMethod(self, [self, error = std::move(error)] {
                        if (self && !self->closing_) self->accuracy_collection_failed(error);
                    }, Qt::QueuedConnection);
                });
        } catch (const std::exception& error) {
            accuracy_collection_failed(error.what());
        }
    }

    void advance_accuracy_station() {
        accuracy_station_id_ = session_id_ + ":" + std::to_string(++accuracy_station_generation_);
    }

    void invalidate_accuracy_predictions() {
        advance_accuracy_station();
        if (continuous_calibration_) continuous_calibration_->invalidate_bearing_prediction();
    }

    void collect_accuracy_observation(const wardogs::FiringSnapshot& firing,
                                     wardogs::Point impact, double impact_height,
                                     const std::string& observation_id,
                                     const std::string& command_id, bool hud_verified) {
        if (!accuracy_writer_) return;
        try {
            wardogs::AccuracyObservation observation;
            observation.session_id = session_id_;
            observation.observation_id = observation_id;
            observation.command_id = command_id.empty() ? "unavailable" : command_id;
            observation.station_id = accuracy_station_id_;
            observation.map_id = utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}));
            observation.base = base_;
            observation.firing = firing;
            observation.table_profile = std::string(wardogs::sph2_table_profile(firing.arc, sph2_height_policy()));
            observation.impact = impact;
            observation.impact_height_delta_m = impact_height;
            observation.height_source = terrain_ ? "terrain" : "assumed_level";
            observation.terrain_profile = terrain_map_ ? terrain_map_->spec.sha256
                : (terrain_ ? "unknown" : "none");
            observation.app_version = WARDOGS_VERSION;
            observation.command_source = hud_verified ? wardogs::AccuracyCommandSource::hud_observed
                : wardogs::AccuracyCommandSource::displayed_unverified;
            observation.sight_verified = observation.discharge_observed = hud_verified;
            if (!accuracy_writer_->submit(std::move(observation)))
                accuracy_collection_failed("writer unavailable or queue full");
        } catch (const std::exception& error) {
            // Archiving is independent of the already accepted correction.
            // A disk/metadata error must not falsely reject or roll back it.
            accuracy_collection_failed(error.what());
        }
    }

    void reset_continuous_calibration() {
        advance_accuracy_station();
        reset_hud_observation();
        ++calibration_epoch_;
        wardogs::log_info("continuous.reset previous_count=" +
            std::to_string(continuous_calibration_ ? continuous_calibration_->sample_count() : 0U) +
            " calibration_epoch=" + std::to_string(calibration_epoch_));
        continuous_calibration_.reset();
        continuous_source_hud_.reset();
        last_impact_feedback_.reset();
        continuous_impact_->clear();
        update_continuous_controls();
        update_calibration_summary();
    }

    void record_manual_continuous_impact() {
        if (!vehicle_mode_ || !base_set_ || !target_) {
            set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте орудие и цель SPH-2")), true);
            return;
        }
        try {
            OcrMessage context;
            capture_impact_context(context);
            const auto firing = *context.impact_firing;
            record_continuous_impact(
                wardogs::parse_manual_coordinate(
                    continuous_impact_->text().toStdWString()),
                wardogs::i18n::text(QStringLiteral("вручную")), firing, &context);
        } catch (const std::exception& error) {
            set_status(wardogs::i18n::text(QStringLiteral("Некорректное попадание: ")) + error_text(error), true);
        }
    }

    bool record_continuous_impact(wardogs::Point impact, const QString& source,
                                  wardogs::FiringSnapshot firing, const OcrMessage* evidence = nullptr) {
        const auto observation_id = evidence && !evidence->impact_observation_id.empty()
            ? evidence->impact_observation_id : std::to_string(++observation_sequence_);
        const auto command_id = evidence ? evidence->impact_command_id : std::string{};
        const bool hud_verified = evidence && evidence->impact_hud_reservation;
        auto provenance = " session_id=" + session_id_ + " observation_id=" + observation_id +
            " command_id=" + (command_id.empty() ? "unavailable" : command_id) +
            (hud_verified ? " command_source=hud_observed physical_shot_verified=0 sight_verified=1 discharge_observed=1"
                          : " command_source=displayed_unverified physical_shot_verified=0 sight_verified=0 discharge_observed=0") +
            " diagnostic=" + std::to_string(diagnostic_ ? 1 : 0) +
            " input_epoch=" + std::to_string(evidence ? evidence->input_epoch : input_epoch_) +
            " calibration_epoch=" + std::to_string(calibration_epoch_);
        if (hud_verified) {
            const auto& shot = evidence->impact_hud_reservation->shot;
            std::ostringstream details; details.imbue(std::locale::classic()); details.precision(17);
            details << " shot_id=" << shot.shot_id << " intent_id=" << shot.intent_id
                    << " hud_epoch=" << shot.epoch << " first_sight_frame=" << shot.first_sight_frame_id
                    << " last_sight_frame=" << shot.last_sight_frame_id << " discharge_frame=" << shot.discharge_frame_id
                    << " sight_captured_at_ms=" << shot.last_sight_capture_ms << " pressed_at_ms=" << shot.pressed_at_ms
                    << " discharge_observed_at_ms=" << shot.discharged_at_ms;
            if (shot.bearing_uncertainty_deg) details << " bearing_uncertainty_deg=" << *shot.bearing_uncertainty_deg;
            if (shot.mil_uncertainty) details << " mil_uncertainty=" << *shot.mil_uncertainty;
            provenance += details.str();
        }
        std::optional<double> observed_impact_height;
        std::optional<wardogs::ShotImpactReservation> live_hud_reservation;
        try {
            if (hud_verified) {
                const auto shot_context = current_shot_context();
                if (!shot_context) throw std::invalid_argument("Контекст выстрела изменился");
                const wardogs::ShotImpactQuery query{*shot_context, hud_epoch_, firing.target, firing.target_height_delta_m};
                const auto association = observed_shots_.reserve_impact(query, GetTickCount64());
                if (!association.reservation) throw std::invalid_argument("Выстрел больше не связан однозначно с попаданием");
                live_hud_reservation = association.reservation;
                if (live_hud_reservation->shot.shot_id != evidence->impact_hud_reservation->shot.shot_id ||
                    observed_shots_.validate_reservation(live_hud_reservation->reservation_id, query, GetTickCount64()) !=
                        wardogs::ShotEvidenceReason::unique_association)
                    throw std::invalid_argument("Показания прицела не относятся к сохранённому выстрелу");
            }
            std::ostringstream request;
            request.imbue(std::locale::classic());
            request.precision(17);
            request << "continuous.impact_requested" << provenance << " source=" << utf8(source)
                    << " map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                    << " base=" << base_.x << ',' << base_.y
                    << " target=" << firing.target.x << ',' << firing.target.y
                    << " impact=" << impact.x << ',' << impact.y
                    << " arc=" << (firing.arc == wardogs::Arc::low ? "low" : "high")
                    << " bearing=" << firing.bearing_deg << " mil=" << firing.mil
                    << " target_height_delta_m=" << firing.target_height_delta_m
                    << " table_profile=" << wardogs::sph2_table_profile(firing.arc, sph2_height_policy());
            if (evidence && evidence->impact_computed)
                request << " computed_bearing=" << evidence->impact_computed->bearing_deg
                        << " computed_mil=" << evidence->impact_computed->mil;
            wardogs::log_info(request.str());
            if (!vehicle_mode_ || !base_set_ || !target_ || base_capture_pending_ || ocr_hold_)
                throw std::invalid_argument("Сначала получите действующую наводку SPH-2 для цели");
            if (firing.target != *target_)
                throw std::invalid_argument("Цель изменилась. Попадание не относится к текущему расчёту.");
            const bool accepted_frozen_capture = evidence && evidence->success &&
                (evidence->confirmed || !evidence->requires_review()) && impact_snapshot_matches(*evidence) &&
                evidence->impact_firing->arc == firing.arc &&
                evidence->impact_firing->bearing_deg == firing.bearing_deg &&
                evidence->impact_firing->mil == firing.mil &&
                evidence->impact_firing->target_height_delta_m == firing.target_height_delta_m;
            const auto active_arc = effective_vehicle_arc();
            if (active_arc ? *active_arc != firing.arc : !accepted_frozen_capture)
                throw std::invalid_argument("Траектория изменилась. Попадание не относится к текущей наводке.");
            if (!hud_verified && continuous_source_hud_ == true)
                throw std::invalid_argument("Для этой пристрелки нужны подтверждённые показания прицела. Поправка не применена.");
            auto candidate = continuous_calibration_;
            // Actual readings and assumed displayed commands have different
            // error sources. Never fit a shared prior across that boundary.
            const bool replace_assumed_history = hud_verified && continuous_source_hud_ == false;
            if (replace_assumed_history) candidate.reset();
            if (!candidate)
                candidate.emplace(base_, wardogs::PlatformCalibration{wardogs::identity_rotation(), 0.0},
                                  wardogs::ContinuousCorrectionMode::local_only, true, true, sph2_height_policy());
            const auto impact_height_delta = target_height_delta(impact);
            observed_impact_height = impact_height_delta;
            const auto assessment = candidate->add_landing(firing, impact, impact_height_delta);
            const auto corrected = candidate->solution(firing.target, firing.arc,
                                                       firing.target_height_delta_m);
            const auto displayed_next = wardogs::displayed_firing_command(corrected);
            const wardogs::CorrectedSolution next_command{corrected.arc, displayed_next.bearing_deg,
                                                         displayed_next.table_distance_m, displayed_next.mil};
            const auto feedback = wardogs::impact_feedback(base_, firing, impact, next_command);
            const double observed_miss_m = wardogs::calculate_shot(firing.target, impact).distance * 100.0;
            const double bearing_change = feedback.bearing_change_deg;
            const double mil_change = feedback.mil_change;
            if (live_hud_reservation && observed_shots_.commit(live_hud_reservation->reservation_id, GetTickCount64()) !=
                    wardogs::ShotEvidenceReason::committed)
                throw std::invalid_argument("Сохранённый выстрел устарел. Поправка не применена.");
            live_hud_reservation.reset();
            continuous_calibration_ = std::move(candidate);
            continuous_source_hud_ = hud_verified;
            if (replace_assumed_history)
                wardogs::log_info("continuous.evidence_source_changed previous=displayed_unverified current=hud_observed");
            last_impact_feedback_ = feedback;
            last_impact_consistency_ = assessment.confidence;
            ++calibration_epoch_;
            continuous_aim_->setText(qtext(wardogs::format_point(firing.target)));
            continuous_impact_->clear();
            update_continuous_controls();
            update_calibration_summary();
            std::ostringstream diagnostic;
            diagnostic.imbue(std::locale::classic());
            diagnostic.precision(17);
            diagnostic << "continuous.impact_recorded" << provenance << " source=" << utf8(source)
                       << " mode=local_only count=" << assessment.observation_count
                       << " arc=" << (firing.arc == wardogs::Arc::low ? "low" : "high")
                       << " target=" << firing.target.x << ',' << firing.target.y
                       << " impact=" << impact.x << ',' << impact.y
                       << " bearing=" << firing.bearing_deg
                       << " mil=" << firing.mil
                       << " observed_miss_m=" << observed_miss_m
                       << " consistency=" << assessment.confidence
                       << " correction_bearing_deg=" << bearing_change
                       << " correction_mil=" << mil_change
                       << " next_bearing=" << displayed_next.bearing_deg << " next_mil=" << displayed_next.mil
                       << " next_computed_bearing=" << corrected.bearing_deg << " next_computed_mil=" << corrected.mil
                       << " local_count=" << assessment.local_observation_count
                       << " accepted_count=" << assessment.accepted_observation_count
                       << " provisional=" << assessment.provisional
                       << " scatter_available=" << assessment.scatter_available
                       << " sight_residual_scatter_m=" << assessment.empirical_scatter_m
                       << " range_prediction_applied=" << assessment.range_prediction_applied
                       << " range_prediction_targets=" << assessment.range_prediction_target_count
                       << " range_prediction_offset_mil=" << assessment.range_prediction_offset_mil
                       << " range_prediction_validation_rms_m=" << assessment.range_prediction_residual_m
                       << " hit_radius_m=10 within_radius=" << (observed_miss_m <= 10.0)
                       << " map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                       << " base=" << base_.x << ',' << base_.y
                       << " target_height_delta_m=" << firing.target_height_delta_m
                       << " impact_height_delta_m=" << impact_height_delta;
            wardogs::log_info(diagnostic.str());
            show_result(*target_);
            const auto signed_value = [](double value) {
                if (std::abs(value) < 0.05) value = 0.0;
                const auto text = QString::number(value, 'f', 1);
                return value > 0.0 ? QStringLiteral("+") + text : text;
            };
            const auto terrain_status = terrain_map_ ? wardogs::i18n::text(QStringLiteral("учтён рельеф карты"))
                                                      : wardogs::i18n::text(QStringLiteral("рельеф не учтён"));
            set_status(assessment.confidence < 0.35
                ? wardogs::i18n::text(QStringLiteral("Попадания расходятся; точность поправки ограничена.\nПромах %1 м · азимут %2° · MIL %3."))
                      .arg(QString::number(observed_miss_m, 'f', 0), signed_value(bearing_change), signed_value(mil_change))
                : wardogs::i18n::text(QStringLiteral("Поправка учтена · промах %1 м.\nАзимут %2° · MIL %3; %4."))
                      .arg(QString::number(observed_miss_m, 'f', 0), signed_value(bearing_change), signed_value(mil_change), terrain_status));
            collect_accuracy_observation(firing, impact, impact_height_delta,
                                         observation_id, command_id, hud_verified);
            return true;
        } catch (const std::exception& error) {
            if (live_hud_reservation)
                (void)observed_shots_.release(live_hud_reservation->reservation_id, GetTickCount64());
            std::ostringstream rejected;
            rejected.imbue(std::locale::classic());
            rejected.precision(17);
            rejected << "continuous.impact_rejected" << provenance;
            if (observed_impact_height) rejected << " impact_height_delta_m=" << *observed_impact_height;
            rejected << " reason=" << error.what();
            wardogs::log_warning(rejected.str());
            log_coordinate_event("continuous.impact_rejected_point", "impact", "observation", impact);
            set_status(wardogs::i18n::text(QStringLiteral("Поправка не применена: ")) + error_text(error), true);
            return false;
        }
    }

    void clear_continuous_calibration() {
        if (busy_) {
            set_status(wardogs::i18n::text(QStringLiteral("Дождитесь окончания чтения координат перед сбросом поправок.")));
            return;
        }
        if (pending_ocr_ && pending_ocr_->action == OcrAction::calibration_impact) {
            advance_input_epoch();
            ocr_hold_ = false;
        }
        reset_continuous_calibration();
        wardogs::log_info("continuous.cleared");
        if (target_) show_result(*target_);
        set_status(pending_ocr_ ? wardogs::i18n::text(QStringLiteral("Поправки сброшены. Новый захват ещё требует проверки."))
                               : wardogs::i18n::text(QStringLiteral("Поправки сброшены. Можно стрелять по табличному расчёту.")));
    }

    void invalidate_corrections() {
        reset_continuous_calibration();
    }

    void set_status(const QString& text, bool error = false) {
        if (error) wardogs::log_error("ui.error message=" + utf8(text));
        set_failure_state(error);
        if (status_->property("error").toBool() != error) {
            status_->setProperty("error", error);
            status_->style()->unpolish(status_);
            status_->style()->polish(status_);
        }
        const auto displayed = wardogs::i18n::text(text);
        status_->setText(displayed);
        sync_pinned_status();
    }

    void set_failure_state(bool failed) {
        failure_state_ = failed;
        if (app_frame_ && app_frame_->property("error").toBool() != failed) {
            app_frame_->setProperty("error", failed);
            app_frame_->style()->unpolish(app_frame_);
            app_frame_->style()->polish(app_frame_);
            app_frame_->update();
        }
        if (pinned_window_) pinned_window_->set_error(failed);
    }

    void enter_pinned_mode() {
        if (!require_game_integration(true)) return;
        wardogs::log_info("window.enter_pinned_mode");
        if (!pinned_window_) {
            pinned_window_ = std::make_unique<PinnedResultWindow>(
                [this] { if (game_mode_) exit_game_mode(); else exit_pinned_mode(); }, settings_.pinned_card,
                [this](PinnedResultWindow::Preferences& preferences) {
                    const auto previous = settings_;
                    auto candidate = settings_;
                    candidate.pinned_card = preferences;
                    const bool hotkey_changed =
                        candidate.pinned_card.unlock_hotkey !=
                        previous.pinned_card.unlock_hotkey;
                    QString hotkey_changes;
                    if (hotkey_changed) {
                        try {
                            hotkey_changes = register_hotkeys(candidate);
                        } catch (const std::exception& error) {
                            try { auto restored = previous; register_hotkeys(restored, false); }
                            catch (const std::exception& rollback_error) {
                                wardogs::log_error("pinned.hotkey_rollback_failed error=" + std::string(rollback_error.what()));
                            }
                            wardogs::log_error(
                                "pinned.unlock_hotkey_rejected error=" +
                                std::string(error.what()));
                            return false;
                        }
                        wardogs::log_info(
                            "pinned.unlock_hotkey_changed value=" +
                            one_line_utf8(qtext(
                                candidate.pinned_card.unlock_hotkey)));
                    }
                    if (candidate.pinned_card.locked !=
                        previous.pinned_card.locked)
                        wardogs::log_info(
                            std::string("pinned.lock_changed locked=") +
                            (candidate.pinned_card.locked ? "1" : "0"));
                    settings_ = candidate;
                    preferences = settings_.pinned_card;
                    update_action_labels();
                    try {
                        if (!diagnostic_) wardogs::save_settings(settings_);
                        if (!hotkey_changes.isEmpty())
                            set_status(wardogs::i18n::text(QStringLiteral("Занятые сочетания заменены: ")) + hotkey_changes);
                    } catch (const std::exception& error) {
                        wardogs::log_warning("pinned.preferences_save_failed error=" + std::string(error.what()));
                        set_status(wardogs::i18n::text(QStringLiteral("Параметры карточки действуют в этом сеансе. Сохранить не удалось: ")) + error_text(error), true);
                    }
                    return true;
                });
        }
        sync_pinned_result();
        sync_pinned_status();
        pinned_window_->set_error(failure_state_);
        pinned_window_->prepare_for_show(frameGeometry());
        pinned_mode_ = true;
        hide();
        pinned_window_->show();
        pinned_window_->raise();
    }

    void exit_pinned_mode() {
        if (!pinned_mode_) return;
        wardogs::log_info("window.exit_pinned_mode");
        pinned_mode_ = false;
        if (pinned_window_) { pinned_window_->flush_preferences(); pinned_window_->hide(); }
        showNormal();
        raise();
        activateWindow();
    }

    void hide_for_selection() {
        if (ghost_window_) ghost_window_->hide();
        selecting_ = true;
        if (mouse_timer_) mouse_timer_->stop();
        if (pinned_mode_ && pinned_window_) pinned_window_->hide();
        else hide();
    }

    void restore_after_selection() {
        selecting_ = false;
        sync_ghost_solution();
        if (pinned_mode_ && pinned_window_) {
            pinned_window_->show();
            pinned_window_->raise();
        } else if (!game_mode_) {
            showNormal();
            raise();
            activateWindow();
        }
    }

    void update_coordinates() {
        base_summary_->setText(wardogs::i18n::text(QStringLiteral("Орудие: ")) + (base_set_ ? qtext(wardogs::format_point(base_)) : wardogs::i18n::text(QStringLiteral("не задано"))));
        update_readiness();
        target_summary_->setText(wardogs::i18n::text(QStringLiteral("Цель: ")) +
            (target_ ? qtext(wardogs::format_point(*target_)) : QStringLiteral("—")));
        if (continuous_aim_) {
            const QString current = target_
                ? qtext(wardogs::format_point(*target_)) : QString{};
            if (continuous_aim_->text() != current) {
                continuous_aim_->setText(current);
                continuous_impact_->clear();
            }
        }
    }

    void update_action_labels() {
        if (quick_guide_)
            quick_guide_->setText(settings_.game_integration_enabled
                ? wardogs::i18n::text(QStringLiteral("1. Выберите или подтвердите текущую карту выше.\n"
                                 "2. В игре: M → ПКМ по позиции орудия → Отметить координаты.\n"
                                 "3. Нажмите %1 — орудие считается из чата, область выбирать не нужно.\n"
                                 "4. Средняя кнопка по цели на карте — автоматический расчёт. Возврат: %2."))
                    .arg(qtext(settings_.base_hotkey), qtext(settings_.exit_game_mode_hotkey))
                : wardogs::i18n::text(QStringLiteral("Выберите карту и задайте координаты. Захват включается в настройках → Основные → отключите «Только ручной ввод».")));
        if (quick_guide_ && vehicle_mode_ && settings_.game_integration_enabled)
            quick_guide_->setText(quick_guide_->text() + wardogs::i18n::text(QStringLiteral("\n5. %1 меняет траекторию. Поправка необязательна: наведите курсор на фактическое попадание и нажмите %2 до смены цели или траектории."))
                .arg(qtext(settings_.ghost_arc_hotkey), qtext(settings_.impact_hotkey)));
        if (manual_toggle_ && !settings_.game_integration_enabled) manual_toggle_->setChecked(true);
        if (auto* capture_controls = findChild<QGroupBox*>(QStringLiteral("ocrGroup")))
            capture_controls->setVisible(manual_toggle_->isChecked() && settings_.game_integration_enabled);
        if (!settings_.game_integration_enabled) {
            if (auto* tip = findChild<QLabel*>(QStringLiteral("gameTip")))
                tip->setText(wardogs::i18n::text(QStringLiteral("ОТДЕЛЬНЫЙ КАЛЬКУЛЯТОР\nКоординаты вводятся вручную.\nВзаимодействие с игрой включается в настройках.")));
        }
        else if (auto* tip = findChild<QLabel*>(QStringLiteral("gameTip")))
            tip->setText((settings_.middle_mouse_enabled
                ? wardogs::i18n::text(QStringLiteral("БЫСТРАЯ ИГРА\nОрудие — ")) + qtext(settings_.base_hotkey) +
                  wardogs::i18n::text(QStringLiteral(".\nЦель — средняя кнопка на карте.\nВозврат — "))
                : wardogs::i18n::text(QStringLiteral("ЗАХВАТ КЛАВИШЕЙ\nЦель — ")) + qtext(settings_.target_hotkey) + wardogs::i18n::text(QStringLiteral(".\nВозврат — ")))
                + qtext(settings_.exit_game_mode_hotkey));
        if (game_mode_) game_button_->setText(wardogs::i18n::text(QStringLiteral("Вернуться · ")) + qtext(settings_.exit_game_mode_hotkey));
        else update_game_button();
        region_button_->setText(qtext(settings_.region_hotkey) +
                                wardogs::i18n::text(QStringLiteral(" · Область")));
        region_button_->setToolTip(wardogs::i18n::text(QStringLiteral("Выделить одну строку и перейти с автопоиска на свою область")));
        base_input_->setToolTip(wardogs::i18n::text(QStringLiteral("Введите X/Y или вставьте скопированную пару из игрового чата: Ctrl+V, Enter")));
        target_input_->setToolTip(base_input_->toolTip());
        base_button_->setText(qtext(settings_.base_hotkey) + wardogs::i18n::text(QStringLiteral(" · Орудие")));
        target_button_->setText(qtext(settings_.target_hotkey) + wardogs::i18n::text(QStringLiteral(" · Цель")));
        quick_target_button_->setText(qtext(settings_.quick_target_hotkey) +
                                      wardogs::i18n::text(QStringLiteral(" · Разовая область")));
        calibration_ocr_->setToolTip(
            wardogs::i18n::text(QStringLiteral("%1 в игре · Прочитать попадание возле курсора карты. Из главного окна кнопка читает чат или свою область. Запишите попадание до смены цели/траектории."))
                .arg(qtext(settings_.impact_hotkey)));
    }

    void update_engine_summary() {
        engine_summary_->setText(settings_.backend == wardogs::OcrBackend::rapid
            ? wardogs::i18n::text(QStringLiteral("Быстрый захват: RapidOCR · работает офлайн"))
            : wardogs::i18n::text(QStringLiteral("Быстрый захват: RapidOCR · своя область: Windows OCR")));
        if (!settings_.game_integration_enabled)
            engine_summary_->setText(wardogs::i18n::text(QStringLiteral("Захват экрана отключён · включается в настройках")));
    }

    void update_region_summary() {
        const auto quick = wardogs::i18n::text(QStringLiteral("Орудие: черновик чата. Цель: X/Y возле курсора. Область выбирается автоматически."));
        if (settings_.automatic_chat_region) {
            region_summary_->setText(quick);
            return;
        }
        if (!region_) {
            region_summary_->setText(quick + wardogs::i18n::text(QStringLiteral("\nДополнительная область не выбрана.")));
            return;
        }
        const RECT& rect = region_->relative;
        region_summary_->setText(
            quick + wardogs::i18n::text(QStringLiteral("\nДополнительная область: %1 · %2×%3 px · (%4, %5)"))
                .arg(qtext(region_->monitor_device))
                .arg(rect.right - rect.left).arg(rect.bottom - rect.top)
                .arg(rect.left).arg(rect.top));
    }

    void clear_result(const QString& text) {
        if (direction_plot_) direction_plot_->set_shot(std::nullopt);
        if (copy_button_) copy_button_->setEnabled(false);
        distance_->setText(QStringLiteral("—"));
        bearing_->setText(QStringLiteral("—"));
        mortar_mil_->setText(QStringLiteral("—"));
        mortar_mil_result_.reset();
        mortar_mil_->setProperty("rangeError", false);
        mortar_mil_->style()->unpolish(mortar_mil_);
        mortar_mil_->style()->polish(mortar_mil_);
        raw_result_->setText(text);
        low_solution_->set_waiting();
        high_solution_->set_waiting();
        low_result_.reset();
        high_result_.reset();
        set_vehicle_result_error(false);
        vehicle_note_->setText(text);
        update_terrain_summary();
        sync_pinned_result();
        sync_ghost_solution();
    }

    bool show_result(wardogs::Point target) {
        if (!map_confirmed_) {
            clear_result(wardogs::i18n::text(QStringLiteral("Сначала выберите и подтвердите текущую карту")));
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Расчёт заблокирован до выбора текущей карты.")));
            return true;
        }
        if (ocr_hold_) { clear_result(wardogs::i18n::text(QStringLiteral("Новый захват не подтверждён · проверьте OCR или введите координаты вручную"))); return true; }
        if (!base_set_) { clear_result(wardogs::i18n::text(QStringLiteral("Сначала задайте орудие"))); return true; }
        const auto result = wardogs::calculate_shot(base_, target);
        direction_plot_->set_shot(result);
        copy_button_->setEnabled(true);
        if (vehicle_mode_) return show_vehicle_result(result);
        distance_->setText(wardogs::i18n::text(qtext(wardogs::format_distance_meters(result.distance))));
        bearing_->setText(qtext(wardogs::format_bearing(result.angle)));
        raw_result_->setText(wardogs::i18n::text(qtext(wardogs::format_raw_distance(result.distance))));
        bool outside_mortar_table = false;
        try {
            mortar_mil_result_ =
                wardogs::mortar_mil_for_distance(result.distance * 100.0);
            mortar_mil_->setText(
                QStringLiteral("%1 MIL").arg(qRound(*mortar_mil_result_)));
        } catch (const std::invalid_argument&) {
            mortar_mil_result_.reset();
            mortar_mil_->setText(wardogs::i18n::text(QStringLiteral("Вне диапазона")));
            outside_mortar_table = true;
        }
        mortar_mil_->setProperty("rangeError", outside_mortar_table);
        mortar_mil_->style()->unpolish(mortar_mil_);
        mortar_mil_->style()->polish(mortar_mil_);
        sync_pinned_result();
        sync_ghost_solution();
        if (outside_mortar_table)
            set_status(wardogs::i18n::text(QStringLiteral("L81: наводка доступна для 132–684 м. Дальность и азимут рассчитаны.")));
        std::ostringstream diagnostic;
        diagnostic.imbue(std::locale::classic());
        diagnostic.precision(17);
        diagnostic << "solution.l81 map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                   << " base=" << base_.x << ',' << base_.y << " target=" << target.x << ',' << target.y
                   << " range_m=" << result.distance * 100.0 << " bearing=" << result.angle
                   << " available=" << static_cast<bool>(mortar_mil_result_) << " heights=0";
        if (mortar_mil_result_) diagnostic << " mil=" << *mortar_mil_result_;
        wardogs::log_info(diagnostic.str());
        return outside_mortar_table;
    }

    bool show_vehicle_result(const wardogs::Shot& result) {
        cache_automatic_analysis(result);
        active_aim_offsets_ = {};
        command_ids_ = {};
        double height_delta{};
        try {
            height_delta = target_height_delta(result.target);
        } catch (const std::exception& error) {
            low_result_.reset();
            high_result_.reset();
            log_coordinate_event("solution.sph2_height_unavailable", "target", "calculation", result.target);
            low_solution_->set_height_unavailable();
            high_solution_->set_height_unavailable();
            vehicle_note_->setText(wardogs::i18n::text(QStringLiteral("Высота орудия или цели недоступна")));
            set_vehicle_result_error(true);
            update_terrain_summary();
            sync_pinned_result();
            sync_ghost_solution();
            set_status(wardogs::i18n::text(QStringLiteral("Ошибка рельефа: ")) + error_text(error), true);
            return true;
        }
        update_terrain_summary(height_delta);
        const wardogs::PlatformCalibration calibration{wardogs::identity_rotation(), 0.0};
        int available = 0;
        low_result_.reset();
        high_result_.reset();
        QStringList warnings;
        QStringList corrected_arcs;
        QStringList predicted_arcs;
        QStringList range_predicted_arcs;
        const auto raw_distance = wardogs::i18n::text(qtext(wardogs::format_distance_meters(result.distance)));
        const auto raw_bearing = qtext(wardogs::format_bearing(result.angle));
        for (const auto [arc, name, card] : std::array{
                 std::tuple{wardogs::Arc::low, wardogs::i18n::text(QStringLiteral("Настильная")), low_solution_},
                 std::tuple{wardogs::Arc::high, wardogs::i18n::text(QStringLiteral("Навесная")), high_solution_}}) {
            try {
                const auto solution = continuous_calibration_
                    ? continuous_calibration_->solution(
                          result.target, arc, height_delta)
                    : wardogs::corrected_solution(
                          result.base, result.target, calibration, arc,
                          height_delta, sph2_height_policy());
                card->set_solution(solution, result.distance * 100.0);
                const auto displayed = wardogs::displayed_firing_command(solution);
                const auto command_index = arc == wardogs::Arc::low ? 0U : 1U;
                command_ids_[command_index] = std::to_string(++command_sequence_);
                std::ostringstream issued;
                issued.imbue(std::locale::classic());
                issued.precision(17);
                issued << "solution.displayed session_id=" << session_id_
                       << " command_id=" << command_ids_[command_index]
                       << " command_source=displayed_unverified physical_shot_verified=0 sight_verified=0"
                       << " diagnostic=" << diagnostic_ << " input_epoch=" << input_epoch_
                       << " calibration_epoch=" << calibration_epoch_
                       << " map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                       << " base=" << result.base.x << ',' << result.base.y
                       << " target=" << result.target.x << ',' << result.target.y
                       << " arc=" << (arc == wardogs::Arc::low ? "low" : "high")
                       << " bearing=" << displayed.bearing_deg << " mil=" << displayed.mil
                       << " table_range_m=" << displayed.table_distance_m
                       << " computed_bearing=" << solution.bearing_deg << " computed_mil=" << solution.mil
                       << " target_height_delta_m=" << height_delta
                       << " height_correction_applied=" << (height_delta != 0.0 && (arc == wardogs::Arc::high ||
                            sph2_height_policy() == wardogs::Sph2HeightPolicy::retained_approximation))
                       << " table_profile=" << wardogs::sph2_table_profile(arc, sph2_height_policy());
                const auto [first_mil, last_mil] = wardogs::sph2_mil_bounds(arc);
                const auto first_range = wardogs::sph2_distance_for_mil(first_mil, arc);
                const auto last_range = wardogs::sph2_distance_for_mil(last_mil, arc);
                const double horizontal_range = result.distance * 100.0;
                if (horizontal_range >= std::min(first_range, last_range) &&
                    horizontal_range <= std::max(first_range, last_range))
                    issued << " flat_table_mil=" << wardogs::sph2_mil_for_distance(horizontal_range, arc);
                else issued << " flat_table_mil=unavailable";
                if (continuous_calibration_) {
                    const auto assessment = continuous_calibration_->assess(result.target, arc, height_delta);
                    if (assessment.bearing_prediction_applied) predicted_arcs.push_back(name.toLower());
                    if (assessment.range_prediction_applied) range_predicted_arcs.push_back(name.toLower());
                    issued << " bearing_prediction_applied=" << assessment.bearing_prediction_applied
                           << " bearing_prediction_targets=" << assessment.bearing_prediction_target_count
                           << " bearing_prediction_offset_deg=" << assessment.bearing_prediction_offset_deg
                           << " bearing_prediction_validation_rms_m=" << assessment.bearing_prediction_residual_m
                           << " range_prediction_applied=" << assessment.range_prediction_applied
                           << " range_prediction_targets=" << assessment.range_prediction_target_count
                           << " range_prediction_offset_mil=" << assessment.range_prediction_offset_mil
                           << " range_prediction_validation_rms_m=" << assessment.range_prediction_residual_m
                           << " correction_provisional=" << assessment.provisional;
                }
                wardogs::log_info(issued.str());
                if (continuous_calibration_) {
                    const auto baseline = wardogs::corrected_solution(
                        result.base, result.target, calibration, arc, height_delta, sph2_height_policy());
                    const auto displayed_baseline = wardogs::displayed_firing_command(baseline);
                    active_aim_offsets_[arc == wardogs::Arc::low ? 0U : 1U] = {
                        std::remainder(displayed.bearing_deg - displayed_baseline.bearing_deg, 360.0),
                        displayed.mil - displayed_baseline.mil};
                    if (std::abs(std::remainder(solution.bearing_deg - baseline.bearing_deg, 360.0)) > 1e-9 ||
                        std::abs(solution.mil - baseline.mil) > 1e-9)
                        corrected_arcs.push_back(name.toLower());
                }
                if (arc == wardogs::Arc::low)
                    low_result_ = solution;
                else
                    high_result_ = solution;
                ++available;
            } catch (const std::exception& error) {
                card->set_unavailable(raw_distance, raw_bearing);
                wardogs::log_warning(std::string("solution.sph2_arc_unavailable arc=") +
                    (arc == wardogs::Arc::low ? "low" : "high") + " error=" + error.what());
                warnings.push_back(name + QStringLiteral("：") + error_text(error));
            }
        }
        const bool none_available = available == 0;
        set_vehicle_result_error(none_available);
        sync_ghost_solution();
        sync_pinned_result();
        std::ostringstream diagnostic;
        diagnostic.imbue(std::locale::classic());
        diagnostic.precision(17);
        diagnostic << "terrain.solution map=" << utf8(qtext(std::wstring{wardogs::game_map_key(current_game_map_)}))
                   << " heights=" << static_cast<bool>(terrain_) << " base=" << result.base.x << ',' << result.base.y
                   << " target=" << result.target.x << ',' << result.target.y
                   << " target_range_m=" << result.distance * 100.0 << " height_delta_m=" << height_delta;
        const auto selected_arc = effective_vehicle_arc();
        diagnostic << " selected_arc=" << (!selected_arc ? "unavailable" :
            *selected_arc == wardogs::Arc::high ? "high" : "low")
                   << " low_available=" << static_cast<bool>(low_result_)
                   << " high_available=" << static_cast<bool>(high_result_)
                   << " correction_count=" << (continuous_calibration_ ? continuous_calibration_->sample_count() : 0U)
                   << " calibration_epoch=" << calibration_epoch_;
        if (low_result_) diagnostic << " low_bearing=" << low_result_->bearing_deg << " low_mil=" << low_result_->mil;
        if (high_result_) diagnostic << " high_bearing=" << high_result_->bearing_deg << " high_mil=" << high_result_->mil;
        wardogs::log_info(diagnostic.str());
        if (!warnings.isEmpty()) {
            if (available > 0) {
                vehicle_note_->setText(wardogs::i18n::text(QStringLiteral("Одна траектория недоступна · используйте доступную")));
                set_status(warnings.join(QStringLiteral("；")) +
                           wardogs::i18n::text(QStringLiteral(" · другая траектория доступна")));
            } else {
                vehicle_note_->setText(
                    wardogs::i18n::text(QStringLiteral("Вне дальности SPH-2 · доступны только расстояние и азимут")));
                set_status(wardogs::i18n::text(QStringLiteral("Вне дальности: ")) +
                           warnings.join(QStringLiteral("；")), true);
            }
            return true;
        }
        vehicle_note_->setText((!predicted_arcs.isEmpty()
            ? wardogs::i18n::text(QStringLiteral("Прогноз азимута: ")) + predicted_arcs.join(QStringLiteral(", "))
            : corrected_arcs.isEmpty() ? wardogs::i18n::text(QStringLiteral("Табличный расчёт"))
            : wardogs::i18n::text(QStringLiteral("Локальная поправка: ")) + corrected_arcs.join(QStringLiteral(", "))) +
            (terrain_map_ ? wardogs::i18n::text(QStringLiteral(" · %1 · перепад %2 м"))
                .arg(wardogs::i18n::text(qtext(terrain_map_->spec.display_name))).arg(height_delta, 0, 'f', 1)
                          : wardogs::i18n::text(QStringLiteral(" · рельеф не учтён"))));
        if (!range_predicted_arcs.isEmpty())
            vehicle_note_->setText(wardogs::i18n::text(QStringLiteral("Прогноз MIL: %1 · предварительно\n"))
                .arg(range_predicted_arcs.join(QStringLiteral(", "))) + vehicle_note_->text());
        vehicle_note_->setText(vehicle_note_->text() + wardogs::i18n::text(
            sph2_height_policy() == wardogs::Sph2HeightPolicy::empirical_flat_low
                ? QStringLiteral(" · настильная: таблица")
                : QStringLiteral(" · настильная: высотная модель")));
        vehicle_note_->setToolTip(wardogs::i18n::text(
            sph2_height_policy() == wardogs::Sph2HeightPolicy::empirical_flat_low
                ? QStringLiteral("Настильная: табличная база без высотной модели · наклон орудия не измерен")
                : QStringLiteral("Настильная: приближённая высотная модель · наклон орудия не измерен")));
        return false;
    }

    void set_vehicle_result_error(bool error) {
        if (vehicle_result_group_->property("error").toBool() == error) return;
        vehicle_result_group_->setProperty("error", error);
        vehicle_result_group_->style()->unpolish(vehicle_result_group_);
        vehicle_result_group_->style()->polish(vehicle_result_group_);
        vehicle_result_group_->update();
    }

    void sync_pinned_result() {
        update_readiness();
        if (!pinned_window_) return;
        sync_pinned_helpers();
        pinned_window_->set_mode(vehicle_mode_);
        if (vehicle_mode_)
            pinned_window_->set_vehicle_values(*low_solution_, *high_solution_);
        else
            pinned_window_->set_values(distance_->text(), bearing_->text(),
                                       mortar_mil_result_
                                           ? mortar_mil_->text()
                                           : QStringLiteral("—"));
        pinned_window_->set_selected_arc(effective_vehicle_arc());
        sync_pinned_status();
    }

    wardogs::AimAlignment current_aim_alignment() const {
        wardogs::AimAlignmentInput input;
        input.now_ms = GetTickCount64();
        const auto arc = effective_vehicle_arc();
        const auto context = current_shot_context();
        input.current_context_valid = vehicle_mode_ && settings_.game_integration_enabled &&
            !application_paused_ && !busy_ && !selecting_ && !failure_state_ && !ocr_hold_ &&
            !QApplication::activeModalWidget() && context && hud_context_ && *context == *hud_context_ &&
            hud_reading_epoch_ == hud_epoch_ && hud_reading_target_ == target_ &&
            (diagnostic_ || (wardogs_is_foreground() && GetForegroundWindow() ==
                reinterpret_cast<HWND>(hud_window_)));
        if (!arc || !hud_reading_ || !hud_reading_->accepted()) return wardogs::evaluate_aim_alignment(input);
        const auto& desired = *arc == wardogs::Arc::high ? high_result_ : low_result_;
        if (!desired) return wardogs::evaluate_aim_alignment(input);
        const auto command = wardogs::displayed_firing_command(*desired);
        input.desired_bearing_deg = command.bearing_deg;
        input.desired_mil = command.mil;
        input.actual_sight_verified = true;
        input.actual_bearing_deg = hud_reading_->pose->bearing_deg;
        input.actual_mil = hud_reading_->pose->sight_mil;
        input.bearing_uncertainty_deg = hud_reading_->pose->bearing_uncertainty_deg;
        input.mil_uncertainty = hud_reading_->pose->mil_uncertainty;
        input.captured_at_ms = hud_reading_at_ms_;
        input.stable_pair = observed_shots_.has_stable_sight();
        input.stabilized = hud_reading_->stabilized;
        return wardogs::evaluate_aim_alignment(input);
    }

    void sync_pinned_status() {
        if (!pinned_window_) return;
        const auto arc = effective_vehicle_arc();
        const bool ready = map_confirmed_ && base_set_ && target_ &&
            !base_capture_pending_ && !ocr_hold_ &&
            (vehicle_mode_ ? arc.has_value() : mortar_mil_result_.has_value());
        const bool can_switch = ready && vehicle_mode_ && low_result_ && high_result_ &&
            !application_paused_ && !busy_ && !selecting_;
        pinned_window_->configure_arc_control(settings_.ghost_arc_hotkey, can_switch
            ? std::function<void()>{[this] { toggle_ghost_arc(); }} : std::function<void()>{});
        QString caption = map_confirmed_ ? game_map_card_name(current_game_map_)
            : wardogs::i18n::text(QStringLiteral("Карта не подтверждена"));
        QStringList details;
        if (quick_state_) details.append(quick_state_->text());
        if (map_confirmed_ && vehicle_mode_) {
            const bool empirical_low = arc && *arc == wardogs::Arc::low &&
                sph2_height_policy() == wardogs::Sph2HeightPolicy::empirical_flat_low;
            caption += terrain_map_ ? wardogs::i18n::text(ready && !empirical_low ? QStringLiteral(" · высоты учтены")
                                                                               : QStringLiteral(" · высоты подключены"))
                                    : wardogs::i18n::text(QStringLiteral(" · без высот"));
            if (empirical_low) caption += wardogs::i18n::text(QStringLiteral(" · табличная настильная база"));
            if (ready && terrain_ && automatic_analysis_ && automatic_analysis_->arcs[*arc == wardogs::Arc::low ? 0U : 1U]) {
                const auto& clearance = automatic_analysis_->arcs[*arc == wardogs::Arc::low ? 0U : 1U]->clearance;
                if (clearance.status == wardogs::TerrainClearanceStatus::blocked)
                    caption += wardogs::i18n::text(QStringLiteral("\nМодель: пересечение земли на ≈%1 м"))
                        .arg(clearance.first_blocked_distance_m.value_or(0.0), 0, 'f', 0);
                else if (clearance.status == wardogs::TerrainClearanceStatus::incomplete)
                    caption += wardogs::i18n::text(QStringLiteral(" · профиль земли неполный"));
                else if (clearance.status != wardogs::TerrainClearanceStatus::clear_at_samples)
                    caption += wardogs::i18n::text(QStringLiteral(" · профиль земли не проверен"));
            } else if (ready && terrain_) {
                caption += wardogs::i18n::text(QStringLiteral(" · профиль земли не проверен"));
            }
            if (ready) {
                const auto [azimuth, mil] = active_aim_offsets_[*arc == wardogs::Arc::low ? 0U : 1U];
                if (azimuth != 0.0 || mil != 0.0)
                    caption += wardogs::i18n::text(QStringLiteral(" · поправка учтена"));
                if (continuous_calibration_ && continuous_calibration_->assess(
                        *target_, *arc, target_height_delta(*target_)).bearing_prediction_applied)
                    caption += wardogs::i18n::text(QStringLiteral(" · прогноз азимута"));
                if (continuous_calibration_ && continuous_calibration_->assess(
                        *target_, *arc, target_height_delta(*target_)).range_prediction_applied)
                    caption += wardogs::i18n::text(QStringLiteral(" · прогноз MIL · предварительно"));
            }
            if (vehicle_note_) details.append(vehicle_note_->text());
            if (terrain_assistance_) details.append(terrain_assistance_->text());
            if (fire_control_summary_) details.append(fire_control_summary_->text());
        } else if (map_confirmed_) {
            caption += wardogs::i18n::text(QStringLiteral(" · табличная наводка"));
        }
        details.removeAll(QString{});
        pinned_window_->set_context_caption(caption, details.join(QStringLiteral("\n")));
        QString workflow = status_->text();
        if (application_paused_) {
            workflow = wardogs::i18n::text(QStringLiteral("Захват на паузе · возобновить: %1"))
                .arg(qtext(pause_hotkey_.display));
        } else if (ready && !failure_state_ && !busy_) {
            workflow = wardogs::i18n::text(QStringLiteral("Цель: ")) + qtext(wardogs::format_point(*target_));
            if (vehicle_mode_ && last_impact_feedback_ && last_impact_feedback_->target == *target_ &&
                last_impact_feedback_->arc == *arc && fire_control_compact_)
                workflow += QStringLiteral("\n") + fire_control_compact_->text();
        }
        pinned_window_->set_workflow_status(workflow, status_->text());
    }

    void set_ghost_enabled(bool enabled) {
        if (enabled && !require_game_integration()) {
            const QSignalBlocker blocker(ghost_button_);
            ghost_button_->setChecked(false);
            return;
        }
        ghost_enabled_ = enabled;
        if (ghost_button_) {
            const QSignalBlocker blocker(ghost_button_);
            ghost_button_->setChecked(enabled);
            ghost_button_->setProperty("highlighted", enabled);
            ghost_button_->setToolTip(enabled
                ? wardogs::i18n::text(QStringLiteral("Скрыть прицел"))
                : wardogs::i18n::text(QStringLiteral("Прицел поверх игры")));
            ghost_button_->setAccessibleName(ghost_button_->toolTip());
            ghost_button_->style()->unpolish(ghost_button_);
            ghost_button_->style()->polish(ghost_button_);
        }
        if (ghost_window_) ghost_window_->set_overlay_enabled(enabled && !application_paused_);
        sync_ghost_solution();
    }

    void toggle_ghost_arc() {
        if (!vehicle_mode_) {
            set_status(wardogs::i18n::text(QStringLiteral("Для L81 используется одна табличная траектория")));
            return;
        }
        // An arc click used to discard the pending review and leave OCR
        // held with no candidate to confirm. Keep the entire request intact.
        if (busy_ || selecting_ || pending_ocr_ || (mouse_timer_ && mouse_timer_->isActive())) {
            set_status(wardogs::i18n::text(pending_ocr_
                ? QStringLiteral("Проверьте распознанные координаты или повторите захват.")
                : QStringLiteral("Дождитесь завершения предыдущего захвата")));
            return;
        }
        settings_.ghost_reticle.preferred_arc =
            settings_.ghost_reticle.preferred_arc == wardogs::Arc::low
                ? wardogs::Arc::high : wardogs::Arc::low;
        reset_hud_observation();
        advance_input_epoch();
        ++calibration_epoch_;
        continuous_impact_->clear();
        invalidate_accuracy_predictions();
        if (base_set_ && target_ && !ocr_hold_) show_result(*target_);
        try { if (!diagnostic_) wardogs::save_settings(settings_); }
                catch (const std::exception& e) { wardogs::log_warning("settings.save_failed error=" + std::string(e.what())); }
        sync_ghost_solution();
        sync_pinned_result();
        const bool high =
            settings_.ghost_reticle.preferred_arc == wardogs::Arc::high;
        wardogs::log_info(std::string("guidance.arc_selected preferred=") + (high ? "high" : "low") +
            " effective=" + (!effective_vehicle_arc() ? "unavailable" :
                            *effective_vehicle_arc() == wardogs::Arc::high ? "high" : "low") +
            " calibration_epoch=" + std::to_string(calibration_epoch_));
        set_status(high ? wardogs::i18n::text(QStringLiteral("Предпочтительная траектория: навесная; при недоступности используется настильная"))
                        : wardogs::i18n::text(QStringLiteral("Предпочтительная траектория: настильная; при недоступности используется навесная")));
        if (effective_vehicle_arc()) set_status(sph2_workflow_hint());
    }

    void sync_ghost_monitor() {
        if (!ghost_window_) return;
        ghost_window_->set_target_monitor(!last_capture_monitor_.empty()
            ? last_capture_monitor_ : region_ ? region_->monitor_device : std::wstring{});
    }

    void sync_ghost_solution() {
        if (application_paused_) {
            if (ghost_window_) ghost_window_->hide();
            update_readiness();
            return;
        }
        const auto arc = effective_vehicle_arc();
        update_readiness();
        low_solution_->set_selected(vehicle_mode_ && arc == wardogs::Arc::low);
        high_solution_->set_selected(vehicle_mode_ && arc == wardogs::Arc::high);
        if (vehicle_mode_) {
            const auto selected = arc.value_or(settings_.ghost_reticle.preferred_arc);
            set_arc_button(continuous_arc_, selected);
        }
        if (!ghost_window_) return;
        if (!vehicle_mode_) {
            std::optional<double> bearing;
            if (mortar_mil_result_ && target_)
                bearing = wardogs::calculate_shot(base_, *target_).angle;
            ghost_window_->set_mortar_solution(bearing, mortar_mil_result_);
            if (ghost_window_->adjusting()) ghost_window_->show();
            return;
        }
        std::optional<wardogs::CorrectedSolution> selected;
        if (vehicle_mode_) {
            if (arc == wardogs::Arc::low) selected = low_result_;
            if (arc == wardogs::Arc::high) selected = high_result_;
        }
        ghost_window_->set_solution(std::move(selected));
        if (ghost_window_->adjusting()) ghost_window_->show();
    }

    void paste_coordinates(bool base) {
        try {
            const auto text = QApplication::clipboard()->text();
            const auto point = wardogs::parse_manual_coordinate(text.toStdWString());
            if (!base) {
                if (!base_set_) throw std::invalid_argument("Сначала задайте координаты орудия.");
                (void)wardogs::calculate_shot(base_, point);
            }
            (base ? base_input_ : target_input_)->setText(text.trimmed());
            if (base) manual_base("clipboard"); else manual_target("clipboard");
        } catch (const std::exception& error) {
            set_status(wardogs::i18n::text(QStringLiteral("Вставка не выполнена: ")) + error_text(error), true);
        }
    }

    void manual_base(const char* source = "manual") {
        try {
            const auto point = wardogs::parse_manual_coordinate(base_input_->text().toStdWString());
            accept_manual_base(point, source);
        } catch (const std::exception& error) { set_status(error_text(error), true); }
    }

    void accept_manual_base(wardogs::Point point, const char* source = "manual") {
        if (!std::isfinite(point.x) || !std::isfinite(point.y))
            throw std::invalid_argument("Координаты должны быть конечными числами.");
        advance_input_epoch();
        ocr_hold_ = false;
        base_capture_pending_ = false;
        base_ = point;
        base_set_ = true;
        remember_accepted_point(wardogs::FireMissionKind::firing_position, point);
        target_.reset();
        invalidate_corrections();
        log_coordinate_event("coordinates.accepted", "base", source, point);
        base_input_->clear();
        update_coordinates();
        clear_result(wardogs::i18n::text(QStringLiteral("Орудие задано · укажите цель")));
        set_status(wardogs::i18n::text(QStringLiteral("Орудие: ")) + qtext(wardogs::format_point(base_)));
    }

    PlanningContext planning_context() {
        PlanningContext context;
        context.sph2_height_policy = sph2_height_policy();
        context.map = current_game_map_;
        context.weapon = vehicle_mode_ ? wardogs::AnalysisWeapon::sph2 : wardogs::AnalysisWeapon::l81;
        context.preferred_arc = settings_.ghost_reticle.preferred_arc;
        context.active_arc = effective_vehicle_arc();
        if (context.active_arc && !ocr_hold_ && !base_capture_pending_ && map_confirmed_) {
            context.preferred_arc = *context.active_arc;
            context.active_solution = *context.active_arc == wardogs::Arc::low ? low_result_ : high_result_;
        }
        context.map_confirmed = map_confirmed_;
        context.capture_pending = base_capture_pending_;
        context.solution_held = ocr_hold_;
        if (base_set_) context.base = base_;
        context.target = target_;
        if (terrain_) {
            const auto map = current_game_map_;
            context.terrain = [this, map](wardogs::Point point) -> std::optional<double> {
                if (!map_confirmed_ || current_game_map_ != map || !terrain_) return std::nullopt;
                return terrain_->height_at(point);
            };
        }
        return context;
    }

    void apply_planning_point(wardogs::FireMissionKind kind, wardogs::Point point,
                              wardogs::GameMap map, wardogs::AnalysisWeapon weapon) {
        const auto context = planning_context();
        if (!context.map_confirmed || context.map != map || context.weapon != weapon ||
            context.capture_pending)
            throw std::invalid_argument("Подтвердите карту и завершите чтение координат.");
        if (kind == wardogs::FireMissionKind::firing_position) accept_manual_base(point, "planning");
        else {
            if (!base_set_) throw std::invalid_argument("Сначала задайте координаты орудия.");
            if (ocr_hold_) throw std::invalid_argument("Подтвердите карту и завершите чтение координат.");
            accept_manual_target(point, "planning");
        }
    }

    void manual_target(const char* source = "manual") {
        if (!base_set_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте координаты орудия")), true); return; }
        if (base_capture_pending_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала завершите чтение нового орудия или отклоните его захват")), true); return; }
        try {
            const auto point = wardogs::parse_manual_coordinate(target_input_->text().toStdWString());
            accept_manual_target(point, source);
        } catch (const std::exception& error) { set_status(error_text(error), true); }
    }

    void accept_manual_target(wardogs::Point point, const char* source = "manual") {
        (void)wardogs::calculate_shot(base_, point);
        advance_input_epoch();
        ocr_hold_ = false;
        target_ = point;
        remember_target(point, source);
        target_input_->clear();
        update_coordinates();
        if (!show_result(point)) set_status(vehicle_mode_ ? sph2_workflow_hint() : wardogs::i18n::text(QStringLiteral("Расчёт готов")));
    }

    void recall_target(int index) {
        if (index < 0 || index >= static_cast<int>(history_.size())) return;
        if (!base_set_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте координаты орудия")), true); return; }
        if (base_capture_pending_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала завершите чтение нового орудия или отклоните его захват")), true); return; }
        // Display text is rounded; restore the retained point before MRU reordering.
        const auto point = history_[static_cast<std::size_t>(index)];
        try { accept_manual_target(point, "history"); }
        catch (const std::exception& error) { set_status(error_text(error), true); }
    }

    void begin_region_setup(std::optional<OcrAction> resume_action = std::nullopt,
                            OcrMessage resume_context = {}) {
        if (!require_game_integration()) return;
        if (closing_ || selecting_) return;
        wardogs::log_info("selection.region_requested " + foreground_summary());
        if (busy_) { set_status(wardogs::i18n::text(QStringLiteral("Распознавание выполняется…"))); return; }
        hide_for_selection();
        const bool started = selector_.begin(
            [this, resume_action, resume_context = std::move(resume_context)]
            (std::optional<wardogs::CaptureRegion> region, QString error) mutable {
                restore_after_selection();
                if (application_paused_) return;
                if (!error.isEmpty()) { set_status(error, true); return; }
                if (!region) { set_status(wardogs::i18n::text(QStringLiteral("Выбор области отменён"))); return; }
                if (resume_context.impact_firing && !impact_snapshot_matches(resume_context)) {
                    set_status(wardogs::i18n::text(QStringLiteral("Исходные данные изменились. Захватите координаты заново.")), true);
                    return;
                }
                advance_input_epoch();
                resume_context.input_epoch = input_epoch_;
                resume_context.calibration_epoch = calibration_epoch_;
                region_ = std::move(region);
                update_readiness();
                settings_.capture_region = region_;
                // The expert area selects only supplemental target/impact
                // capture. Alt+X and middle-click keep their dedicated sources.
                settings_.automatic_chat_region = false;
                last_capture_monitor_ = region_->monitor_device;
                sync_ghost_monitor();
                update_region_summary();
                try {
                    if (!diagnostic_) wardogs::save_settings(settings_);
                    set_status(wardogs::i18n::text(QStringLiteral("Область координат сохранена")));
                } catch (const std::exception& error) {
                    set_status(wardogs::i18n::text(QStringLiteral("Область действует в этом сеансе. Сохранить не удалось: ")) +
                                   error_text(error), true);
                }
                update_readiness();
                if (resume_action) start_ocr(*region_, *resume_action, false, false, nullptr, std::move(resume_context));
            });
        if (!started) {
            restore_after_selection();
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось начать выбор области")), true);
        }
    }

    void begin_quick_target() {
        if (!require_game_integration()) return;
        if (closing_ || selecting_) return;
        if (!base_set_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте координаты орудия")), true); return; }
        wardogs::log_info("selection.quick_target_requested " + foreground_summary());
        if (busy_) { set_status(wardogs::i18n::text(QStringLiteral("Распознавание выполняется…"))); return; }
        hide_for_selection();
        const bool started = selector_.begin(
            [this](std::optional<wardogs::CaptureRegion> region, QString error) {
                if (application_paused_) { restore_after_selection(); return; }
                if (!error.isEmpty()) {
                    restore_after_selection();
                    set_status(error, true);
                    return;
                }
                if (!region) {
                    restore_after_selection();
                    set_status(wardogs::i18n::text(QStringLiteral("Разовый захват отменён")));
                    return;
                }
                start_ocr(*region, OcrAction::target);
                restore_after_selection();
            });
        if (!started) {
            restore_after_selection();
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось начать разовый захват")), true);
        }
    }

    void start_ocr(OcrAction action, bool middle_trigger = false) {
        if (!require_game_integration()) return;
        if (closing_ || selecting_) return;
        if (action != OcrAction::base && !base_set_) { set_status(wardogs::i18n::text(QStringLiteral("Сначала задайте координаты орудия")), true); return; }
        wardogs::log_info(std::string("ocr.request action=") + action_name(action) +
                          " saved_region=" + (region_ ? "1" : "0") + " " +
                          foreground_summary());
        if (busy_) {
            set_status(wardogs::i18n::text(QStringLiteral("Дождитесь окончания предыдущего захвата")));
            return;
        }
        OcrMessage context;
        context.action = action;
        if (!replace_review_for_capture(action, context)) return;
        if (action == OcrAction::calibration_impact) {
            if (!vehicle_mode_) {
                set_status(wardogs::i18n::text(QStringLiteral("Сначала переключите орудие на SPH-2")), true);
                return;
            }
            if (!target_) {
                set_status(wardogs::i18n::text(QStringLiteral("Задайте цель перед записью попадания")), true);
                return;
            }
            if (base_capture_pending_ || (!context.impact_firing && (ocr_hold_ || !effective_vehicle_arc()))) {
                set_status(wardogs::i18n::text(QStringLiteral("Сначала получите действующую наводку SPH-2 для цели. Попадание не записано.")), true);
                return;
            }
            try { if (!context.impact_firing) capture_impact_context(context); }
            catch (const std::exception& error) { set_status(error_text(error), true); return; }
            if (settings_.automatic_chat_region && wardogs_is_foreground()) {
                POINT pointer{};
                if (!GetCursorPos(&pointer)) {
                    set_status(wardogs::i18n::text(QStringLiteral("Не удалось определить точку попадания на карте")), true);
                    return;
                }
                start_map_ocr({pointer.x, pointer.y,
                    reinterpret_cast<std::uintptr_t>(GetForegroundWindow())}, false, action, false, std::move(context));
                return;
            }
        }
        if (action != OcrAction::base && base_capture_pending_) {
            set_status(wardogs::i18n::text(QStringLiteral("Сначала завершите чтение нового орудия или отклоните его захват")), true);
            return;
        }
        // Gun capture is a dedicated quick workflow. A saved expert area or
        // manual backend must never reroute Alt+X through whole-strip OCR.
        if (action == OcrAction::base || settings_.automatic_chat_region) {
            try {
                const auto capture = automatic_chat_capture_region();
                if (action == OcrAction::base) {
                    advance_input_epoch();
                    base_capture_pending_ = true;
                    enter_pinned_mode();
                }
                start_ocr(capture.region, action, true, middle_trigger, capture.window, std::move(context));
            }
            catch (const std::exception& error) {
                ocr_hold_ = true;
                clear_result(wardogs::i18n::text(QStringLiteral("Захват не выполнен · прежняя наводка скрыта")));
                update_readiness();
                set_status(error_text(error), true);
            }
            return;
        }
        if (!region_) { begin_region_setup(action, std::move(context)); return; }
        start_ocr(*region_, action, false, middle_trigger, nullptr, std::move(context));
    }

    void start_ocr(const wardogs::CaptureRegion& capture_region, OcrAction action,
                   bool automatic_chat = false, bool middle_trigger = false, HWND expected_window = nullptr,
                   OcrMessage context = {}) {
        if (!require_game_integration()) return;
        if (action != OcrAction::base && base_capture_pending_) {
            set_status(wardogs::i18n::text(QStringLiteral("Сначала завершите чтение нового орудия или отклоните его захват")), true);
            return;
        }
        if (busy_.exchange(true)) {
            wardogs::log_warning(std::string("ocr.busy action=") + action_name(action));
            set_status(wardogs::i18n::text(QStringLiteral("Распознавание выполняется…")));
            return;
        }
        if (!replace_review_for_capture(action, context)) { busy_ = false; return; }
        if (context.impact_firing && !impact_snapshot_matches(context)) {
            busy_ = false;
            ocr_hold_ = true;
            clear_result(wardogs::i18n::text(QStringLiteral("Наводка недоступна · заново задайте цель SPH-2")));
            set_status(wardogs::i18n::text(QStringLiteral("Исходные данные изменились. Захватите координаты заново.")), true);
            return;
        }
        if (action == OcrAction::base) base_capture_pending_ = true;
        context.action = action;
        context.calibration_epoch = calibration_epoch_;
        context.input_epoch = input_epoch_;
        context.automatic_chat = automatic_chat;
        // A marker click is not proof that a fresh coordinate appeared in chat.
        context.force_review = automatic_chat || middle_trigger ||
            capture_region.monitor_size.cx == 0 || capture_region.monitor_size.cy == 0;
        if (action == OcrAction::calibration_impact) {
            try {
                if (!context.impact_firing) capture_impact_context(context);
                else if (!impact_snapshot_matches(context))
                    throw std::invalid_argument("Исходные данные изменились. Захватите координаты заново.");
            } catch (const std::exception& error) {
                busy_ = false;
                set_status(wardogs::i18n::text(QStringLiteral("Расчёт недоступен: ")) + error_text(error), true);
                return;
            }
        }
        {
            const auto& rect = capture_region.relative;
            std::ostringstream diagnostic;
            diagnostic << "capture.begin action=" << action_name(action)
                       << " monitor=" << one_line_utf8(qtext(capture_region.monitor_device))
                       << " rect=" << rect.left << ',' << rect.top << ','
                       << rect.right << ',' << rect.bottom;
            wardogs::log_info(diagnostic.str());
        }
        wardogs::Image image;
        const bool main_was_visible = isVisible() && !isMinimized();
        const bool pinned_was_visible = pinned_window_ && pinned_window_->isVisible();
        const bool ghost_was_visible = ghost_window_ && ghost_window_->isVisible();
        if (main_was_visible) hide();
        if (pinned_was_visible) pinned_window_->hide();
        if (ghost_was_visible) ghost_window_->hide();
        const auto restore_overlays = [this, main_was_visible, pinned_was_visible, ghost_was_visible] {
            if (main_was_visible) show();
            if (pinned_was_visible && pinned_window_) pinned_window_->show();
            if (ghost_was_visible) sync_ghost_solution();
        };
        try {
            DwmFlush();
            const auto check_chat_source = [&] {
                if (!expected_window || GetForegroundWindow() != expected_window || !is_wardogs_window(expected_window))
                    throw std::runtime_error("Перед автозахватом перейдите в WARDOGS и нажмите клавишу захвата. Другое окно закрывает игру.");
                const auto current = automatic_chat_capture_region();
                if (current.window != expected_window || current.region.monitor_device != capture_region.monitor_device ||
                    !EqualRect(&current.region.relative, &capture_region.relative))
                    throw std::runtime_error("Размер или положение окна игры изменились. Повторите захват орудия.");
            };
            if (automatic_chat) check_chat_source();
            image = wardogs::capture_screen(capture_region);
            if (automatic_chat) check_chat_source();
            last_capture_monitor_ = capture_region.monitor_device;
            sync_ghost_monitor();
            restore_overlays();
            wardogs::log_info("capture.success width=" +
                              std::to_string(image.width) + " height=" +
                              std::to_string(image.height));
        }
        catch (const std::exception& error) {
            busy_ = false;
            restore_overlays();
            wardogs::log_error("capture.failed error=" + std::string(error.what()));
            ocr_hold_ = true;
            clear_result(wardogs::i18n::text(QStringLiteral("Новый захват не выполнен · прежняя наводка скрыта")));
            restore_failed_impact_guidance(context);
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Захват экрана не выполнен: ")) + error_text(error), true);
            return;
        }
        launch_ocr_worker(std::move(image), std::move(context));
    }

    void start_map_ocr(wardogs::MiddleMouseEvent event, bool retry = false,
                       OcrAction action = OcrAction::target, bool defer_initial = false,
                       OcrMessage impact_context = {}) {
        if (!require_game_integration() || closing_ || selecting_ || !base_set_) return;
        if (base_capture_pending_) {
            wardogs::log_info("map.request_ignored reason=base_capture_pending");
            set_status(wardogs::i18n::text(QStringLiteral("Новое орудие ещё не задано · повторите %1 или подтвердите его координаты"))
                .arg(qtext(settings_.base_hotkey)), true);
            return;
        }
        if (!retry && pending_ocr_) {
            if (busy_ || !replace_review_for_capture(action, impact_context)) return;
        }
        if (retry && map_request_context_) impact_context = *map_request_context_;
        if (retry && action == OcrAction::calibration_impact &&
            (!map_request_context_ || impact_context.input_epoch != input_epoch_ ||
             impact_context.calibration_epoch != calibration_epoch_)) {
            wardogs::log_info("impact.stale_map_retry_discarded");
            cancel_map_capture(wardogs::i18n::text(QStringLiteral("Исходные данные изменились. Захватите координаты заново.")));
            return;
        }
        if (action == OcrAction::calibration_impact && !retry) {
            if (busy_) {
                set_status(wardogs::i18n::text(QStringLiteral("Дождитесь завершения предыдущего захвата")));
                return;
            }
            try {
                if (!impact_context.impact_firing) capture_impact_context(impact_context);
                else if (!impact_snapshot_matches(impact_context))
                    throw std::invalid_argument("Исходные данные изменились. Захватите координаты заново.");
            }
            catch (const std::exception& error) { set_status(error_text(error), true); return; }
        }
        if (!retry) {
            advance_input_epoch();
            map_retry_count_ = 0;
            map_requested_at_ = std::chrono::steady_clock::now();
        }
        impact_context.action = action;
        impact_context.input_epoch = input_epoch_;
        if (!retry) impact_context.calibration_epoch = calibration_epoch_;
        map_request_context_ = impact_context;
        map_retry_action_ = action;
        map_retry_event_ = event;
        ocr_hold_ = true;
        clear_result(wardogs::i18n::text(QStringLiteral("Считываю координаты новой отметки на карте…")));
        update_readiness();
        try {
            const auto initial_change = map_source_change(event, map_request_client_);
            if (initial_change != MapSourceChange::none) {
                log_map_source_change(defer_initial ? "initial_settle" : "before_snapshot", initial_change, input_epoch_);
                throw std::runtime_error("Курсор или окно изменились. Повторите захват этой точки.");
            }
            RECT client{};
            if (!GetClientRect(reinterpret_cast<HWND>(event.foreground_window), &client)) {
                log_map_source_change("client_geometry", MapSourceChange::client, input_epoch_);
                throw std::runtime_error("Не удалось определить границы карты WARDOGS.");
            }
            const double scale = std::clamp(static_cast<double>(client.bottom - client.top) / 1080.0, 0.5, 4.0);
            const auto capture = map_capture_regions(event, scale);
            if (map_request_client_ && !EqualRect(&*map_request_client_, &capture.client)) {
                log_map_source_change("client_geometry", MapSourceChange::client, input_epoch_);
                throw std::runtime_error("Размер или положение окна игры изменились. Повторите захват этой точки.");
            }
            map_request_client_ = capture.client;
            if (defer_initial) {
                const auto change = map_source_change(event, map_request_client_);
                if (change != MapSourceChange::none) {
                    log_map_source_change("initial_settle", change, input_epoch_);
                    throw std::runtime_error("Курсор или окно изменились. Повторите захват этой точки.");
                }
                pending_mouse_epoch_ = input_epoch_;
                // Pin the viewport at the click, then wait for the game to
                // render its marker without blocking the UI or taking focus.
                mouse_timer_->start(std::clamp(settings_.mouse_capture_delay_ms, 80, 2000));
                wardogs::log_info("capture.map_settle_scheduled epoch=" + std::to_string(input_epoch_));
                return;
            }
            // Returning to the main window does not disarm capture. Hide our
            // own UI before reading the game again, without taking its focus.
            if (!pinned_mode_) enter_pinned_mode();
            const bool pinned_visible = pinned_window_ && pinned_window_->isVisible();
            const bool ghost_visible = ghost_window_ && ghost_window_->isVisible();
            if (pinned_visible) pinned_window_->hide();
            if (ghost_visible) ghost_window_->hide();
            CapturedOcrJob job;
            std::optional<wardogs::Image> confirmation;
            try {
                DwmFlush();
                const auto before_change = map_source_change(event, capture.client);
                if (before_change != MapSourceChange::none) {
                    log_map_source_change("before_snapshot", before_change, input_epoch_);
                    throw std::runtime_error("Курсор или окно изменились. Повторите захват этой точки.");
                }
                auto frame = wardogs::capture_screen(capture.search);
                const auto after_change = map_source_change(event, capture.client);
                if (after_change != MapSourceChange::none) {
                    log_map_source_change("after_snapshot", after_change, input_epoch_);
                    throw std::runtime_error("Курсор или границы игры изменились. Повторите захват этой точки.");
                }
                const auto after = map_capture_regions(event, scale);
                if (!EqualRect(&after.client, &capture.client)) {
                    log_map_source_change("after_snapshot", MapSourceChange::client, input_epoch_);
                    throw std::runtime_error("Курсор или границы игры изменились. Повторите захват этой точки.");
                }
                job.image = std::move(frame);
                job.map_layout = capture.layout;
                // Wait for another composition, not for inference plus a
                // second marker delay. Both BitBlt calls have their own
                // foreground, viewport and cursor guards. If the pointer
                // moves here, keep just the first frame for manual review.
                if (map_consensus_.frames() == 0 &&
                    (settings_.middle_mouse_enabled || action == OcrAction::calibration_impact) &&
                    SUCCEEDED(DwmFlush())) {
                    auto change = map_source_change(event, capture.client);
                    if (change == MapSourceChange::none) {
                        auto next = wardogs::capture_screen(capture.search);
                        change = map_source_change(event, capture.client);
                        if (change == MapSourceChange::none) confirmation = std::move(next);
                    }
                    if (change != MapSourceChange::none) {
                        log_map_source_change("confirmation_snapshot", change, input_epoch_);
                        if (change != MapSourceChange::cursor)
                            throw std::runtime_error("Курсор или границы игры изменились. Повторите захват этой точки.");
                    }
                }
            } catch (...) {
                if (pinned_visible) pinned_window_->show();
                if (ghost_visible) sync_ghost_solution();
                throw;
            }
            if (pinned_visible) pinned_window_->show();
            if (ghost_visible) sync_ghost_solution();
            last_capture_monitor_ = capture.search.monitor_device;
            sync_ghost_monitor();
            job.context = std::move(impact_context);
            job.context.action = action;
            job.context.map_coordinates = true;
            job.context.map_event = event;
            // This receipt is set only after both strict screenshot guards,
            // and follows the immutable image through a queued worker.
            job.context.map_snapshot_verified = true;
            job.context.map_snapshot_scale = scale;
            if (confirmation)
                frozen_map_job_ = CapturedOcrJob{std::move(*confirmation), job.map_layout, job.context};
            wardogs::log_info(std::string("capture.map source=cursor_neighborhood chat=0 action=") +
                action_name(action) + " retry=" + std::to_string(map_retry_count_) +
                " captured_frames=" + (frozen_map_job_ ? "2" : "1") +
                " width=" + std::to_string(job.image.width) + " height=" + std::to_string(job.image.height) +
                " scale=" + std::to_string(scale));
            if (busy_) {
                queued_map_job_ = std::move(job);
                set_status(wardogs::i18n::text(QStringLiteral("Новая отметка принята · считываю последние координаты")));
            } else {
                busy_ = true;
                launch_ocr_worker(std::move(job.image), std::move(job.context), std::move(job.map_layout));
            }
        } catch (const std::exception& error) {
            if (retry && review_map_candidate_after_cursor_move(event, "retry_snapshot")) return;
            restore_failed_impact_guidance(impact_context);
            set_status((action == OcrAction::calibration_impact ? wardogs::i18n::text(QStringLiteral("Попадание не прочитано: ")) : wardogs::i18n::text(QStringLiteral("Отметка не прочитана: "))) + error_text(error) +
                (action == OcrAction::calibration_impact
                    ? wardogs::i18n::text(QStringLiteral(" · повторите %1 на точке попадания")).arg(qtext(settings_.impact_hotkey))
                    : wardogs::i18n::text(QStringLiteral("\nУдерживайте курсор до захвата или отметьте координаты в чате и нажмите %1.")).arg(qtext(settings_.target_hotkey))), true);
        }
    }

    wardogs::RapidOcr& rapid_engine() {
        // Initialization is shared with warmup; recognition still has only
        // the existing OCR worker, guarded by the input epoch.
        std::scoped_lock lock(rapid_initialization_);
        if (!rapid_) rapid_ = std::make_unique<wardogs::RapidOcr>(
            executable_directory() / L"models" / L"PP-OCRv6_rec_small.onnx");
        return *rapid_;
    }

    void start_ocr_warmup() {
        if (diagnostic_ || !settings_.game_integration_enabled || rapid_warmup_.joinable()) return;
        rapid_warmup_ = std::jthread([this](std::stop_token stop) {
            if (stop.stop_requested()) return;
            const auto started = std::chrono::steady_clock::now();
            try {
                (void)rapid_engine();
                wardogs::log_info("ocr.model_prepared elapsed_ms=" + std::to_string(
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count()));
            } catch (const std::exception& error) {
                // Actual capture retries initialization and shows the normal
                // OCR error. Warmup never supplies a fallback result.
                wardogs::log_warning(std::string("ocr.model_prepare_failed error=") + error.what());
            }
        });
    }

    void launch_ocr_worker(wardogs::Image image, OcrMessage context,
                           std::optional<wardogs::MapOcrSearchLayout> map_layout = std::nullopt) {
        if (application_paused_) { busy_ = false; return; }
        const auto action = context.action;
        if (worker_.joinable()) worker_.join();
        ocr_hold_ = true;
        clear_result(wardogs::i18n::text(QStringLiteral("Распознавание нового захвата · предыдущая наводка скрыта")));
        update_readiness();
        const auto backend = context.map_coordinates || context.automatic_chat
            ? wardogs::OcrBackend::rapid : settings_.backend;
        const auto pattern = settings_.coordinate_pattern;
        set_status(backend == wardogs::OcrBackend::rapid
                       ? wardogs::i18n::text(QStringLiteral("Распознавание координат…"))
                       : wardogs::i18n::text(QStringLiteral("Распознавание средствами Windows…")));
        QPointer<MainWindow> self(this);
        worker_ = std::jthread([this, self, image = std::move(image), map_layout = std::move(map_layout), backend,
                                pattern, action,
                                context = std::move(context)](std::stop_token stop) mutable {
            const auto started_at = std::chrono::steady_clock::now();
            wardogs::log_info(std::string("ocr.worker_started action=") +
                              action_name(action) + " backend=" +
                              (backend == wardogs::OcrBackend::rapid ? "rapid"
                                                                      : "windows"));
            OcrMessage message = std::move(context);
            try {
                wardogs::OcrResult result;
                if (backend == wardogs::OcrBackend::rapid) {
                    auto& engine = rapid_engine();
                    result = map_layout ? engine.recognize_map_neighborhood(image, *map_layout, stop)
                                   : message.automatic_chat ? engine.recognize_chat(image, stop)
                                                            : engine.recognize(image, stop);
                } else {
                    if (!windows_) windows_ = std::make_unique<wardogs::WindowsOcr>();
                    result = windows_->recognize(image, stop);
                    try { (void)wardogs::parse_ocr_coordinate(result.text, pattern); }
                    catch (const std::invalid_argument&) {
                        const auto original_text = result.text;
                        const auto original_line_count = result.line_count;
                        result = windows_->recognize_high_contrast(image, stop);
                        result.alternate_text = original_text;
                        result.line_count = std::max(result.line_count, original_line_count);
                    }
                }
                message.text = result.text;
                message.confidence = result.confidence;
                if (message.map_coordinates && result.map_x_bounds && result.map_y_bounds) {
                    const auto& x = *result.map_x_bounds;
                    const auto& y = *result.map_y_bounds;
                    message.map_anchor = wardogs::MapCaptureAnchor{
                        {x.left, x.top, x.right, x.bottom, y.left, y.top, y.right, y.bottom},
                        message.map_snapshot_scale};
                }
                message.assessment = wardogs::assess_ocr_result(result,
                    message.map_coordinates ? wardogs::default_ocr_coordinate_pattern : std::wstring_view{pattern});
                if (message.automatic_chat || message.map_coordinates) {
                    message.force_review = !(result.isolated_coordinate_pair &&
                        !result.coordinate_boundary_clipped && result.coordinate_passes_agree &&
                        result.coordinate_glyph_count_matches && message.assessment.selected &&
                        message.assessment.candidates.size() == 1 &&
                        (!message.automatic_chat || result.coordinate_is_chat_draft) &&
                        (!message.map_coordinates || result.map_axes_labeled));
                    if (!message.force_review && message.map_coordinates)
                        message.assessment.multiple_lines = false; // Two semantic axis fields, one pair.
                    QStringList evidence_reasons;
                    // Worker messages stay canonical. The app language can
                    // change before this queued result reaches the GUI thread.
                    if (!result.isolated_coordinate_pair)
                        evidence_reasons << QStringLiteral("не найдена единственная полная пара X/Y");
                    if (result.coordinate_boundary_clipped)
                        evidence_reasons << QStringLiteral("текст координат обрезан у края");
                    if (!result.coordinate_passes_agree)
                        evidence_reasons << QStringLiteral("повторное чтение не подтвердило координаты");
                    if (!result.coordinate_glyph_count_matches)
                        evidence_reasons << QStringLiteral("не все видимые знаки удалось прочитать");
                    if (message.automatic_chat && !result.coordinate_is_chat_draft)
                        evidence_reasons << QStringLiteral("не подтверждено активное поле чата");
                    if (message.map_coordinates && !result.map_axes_labeled)
                        evidence_reasons << QStringLiteral("не прочитаны подписи X и Y");
                    message.evidence_review_reason = evidence_reasons.join(QStringLiteral("; "));
                }
                std::ostringstream evidence;
                evidence << "ocr.evidence source=" << (message.map_coordinates ? "map"
                    : message.automatic_chat ? "chat_draft" : "manual")
                    << " epoch=" << message.input_epoch
                    << " minimum_confidence=" << result.minimum_confidence
                    << " isolated=" << result.isolated_coordinate_pair
                    << " clipped=" << result.coordinate_boundary_clipped
                    << " passes_agree=" << result.coordinate_passes_agree
                    << " glyph_count_matches=" << result.coordinate_glyph_count_matches
                    << " axes_labeled=" << result.map_axes_labeled
                    << " chat_draft=" << result.coordinate_is_chat_draft
                    << " candidates=" << message.assessment.candidates.size()
                    << " low_confidence=" << message.assessment.low_confidence
                    << " ambiguous=" << message.assessment.ambiguous
                    << " pass_disagreement=" << message.assessment.pass_disagreement
                    << " multiple_lines=" << message.assessment.multiple_lines
                    << " force_review=" << message.force_review;
                wardogs::log_info(evidence.str());
                if (!message.assessment.selected)
                    throw std::invalid_argument(message.map_coordinates
                        ? message.action == OcrAction::calibration_impact
                            ? "Подведите курсор к точке попадания на карте и повторите клавишу чтения попадания."
                            : "Удерживайте курсор на цели и повторите среднюю кнопку. Если подписи закрыты: M → ПКМ → Отметить координаты → клавиша захвата цели."
                        : "Откройте M → ПКМ → Отметить координаты и повторите захват орудия.");
                message.point = *message.assessment.selected;
                message.success = true;
            } catch (const std::exception& error) {
                message.error = QString::fromUtf8(error.what());
                wardogs::log_error(std::string("ocr.worker_failed action=") +
                                   action_name(action) + " error=" + error.what());
            }
            message.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started_at).count();
            if (stop.stop_requested()) return;
            if (self) QMetaObject::invokeMethod(self,
                [self, message = std::move(message)]() mutable {
                    if (self) self->finish_ocr(std::move(message));
                }, Qt::QueuedConnection);
        });
    }

    void finish_ocr(OcrMessage message) {
        // A completed callback may already be queued when pause requests a
        // stop. It must not clear a newer worker's busy flag after resuming.
        if (application_paused_ || message.input_epoch < paused_capture_floor_) {
            wardogs::log_info("ocr.paused_result_discarded");
            return;
        }
        busy_ = false;
        if (closing_) return;
        if (queued_map_job_ && queued_map_job_->context.input_epoch == input_epoch_) {
            auto job = std::move(*queued_map_job_);
            queued_map_job_.reset();
            busy_ = true;
            launch_ocr_worker(std::move(job.image), std::move(job.context), std::move(job.map_layout));
            return;
        }
        if (message.input_epoch != input_epoch_) {
            wardogs::log_info("ocr.stale_result_discarded");
            return;
        }
        if (message.action == OcrAction::calibration_impact &&
            message.calibration_epoch != calibration_epoch_) {
            wardogs::log_info("impact.stale_correction_result_discarded");
            return;
        }
        if (message.map_coordinates && message.map_event && !message.confirmed) {
            const bool trustworthy = message.success && !message.requires_review() && message.map_snapshot_verified;
            map_frame_evidence_.observe(message.map_anchor, trustworthy);
            const auto decision = map_consensus_.observe(
                message.success ? std::optional{message.point} : std::nullopt,
                trustworthy);
            if (message.success && message.map_snapshot_verified && (!map_best_result_ ||
                (map_best_result_->requires_review() && !message.requires_review())))
                map_best_result_ = message;
            wardogs::log_info("ocr.temporal epoch=" + std::to_string(input_epoch_) +
                " frames=" + std::to_string(map_consensus_.frames()) +
                " agreeing=" + std::to_string(map_consensus_.agreeing_frames()) +
                " conflict=" + std::to_string(map_consensus_.conflict()));
            const auto event = *message.map_event;
            const auto change = map_source_change(event, map_request_client_);
            const bool window_client_unchanged = change == MapSourceChange::none || change == MapSourceChange::cursor;
            if (decision == wardogs::MapCaptureDecision::retry && window_client_unchanged &&
                frozen_map_job_ && frozen_map_job_->context.input_epoch == input_epoch_) {
                auto job = std::move(*frozen_map_job_);
                frozen_map_job_.reset();
                busy_ = true;
                launch_ocr_worker(std::move(job.image), std::move(job.context), std::move(job.map_layout));
                return;
            }
            const bool frozen_pair_verified = map_request_client_ && map_frame_evidence_.frozen_pair_verified();
            const auto completion = wardogs::complete_map_capture(decision,
                window_client_unchanged, change == MapSourceChange::none,
                map_best_result_.has_value(), frozen_pair_verified);
            log_map_source_change("completion", change, input_epoch_);
            if (completion == wardogs::MapCaptureDecision::retry &&
                settings_.game_integration_enabled &&
                (settings_.middle_mouse_enabled || message.action == OcrAction::calibration_impact) && base_set_) {
                ++map_retry_count_;
                map_retry_event_ = event;
                map_retry_action_ = message.action;
                pending_mouse_epoch_ = input_epoch_;
                mouse_timer_->start(std::clamp(settings_.mouse_capture_delay_ms, 120, 350));
                set_status(wardogs::i18n::text(QStringLiteral("Уточняю координаты отметки…")));
                return;
            }
            if (completion == wardogs::MapCaptureDecision::failed) {
                message.success = false;
                if (change != MapSourceChange::none)
                    message.error = wardogs::i18n::text(QStringLiteral("Курсор или окно изменились. Повторите захват этой точки."));
            } else if (completion != wardogs::MapCaptureDecision::accept && (map_best_result_ || message.success)) {
                if (map_best_result_) message = *map_best_result_;
                message.force_review = true;
                const auto temporal_reason = decision == wardogs::MapCaptureDecision::accept &&
                    !map_frame_evidence_.anchors_agree()
                    ? QStringLiteral("подписи координат изменили положение между кадрами")
                    : map_consensus_.conflict()
                    ? QStringLiteral("координаты в отдельных кадрах расходятся")
                    : change == MapSourceChange::cursor && map_consensus_.agreeing_frames() < 2
                    ? QStringLiteral("курсор перемещён до подтверждения координат двумя кадрами")
                    : QStringLiteral("координаты не подтверждены двумя отдельными кадрами");
                if (message.evidence_review_reason.isEmpty()) message.evidence_review_reason = temporal_reason;
                else message.evidence_review_reason += QStringLiteral("; ") + temporal_reason;
                for (const auto& candidate : map_consensus_.candidates())
                    if (std::find(message.assessment.candidates.begin(), message.assessment.candidates.end(), candidate) ==
                        message.assessment.candidates.end()) message.assessment.candidates.push_back(candidate);
                message.assessment.ambiguous = message.assessment.candidates.size() > 1;
            }
            if (change == MapSourceChange::cursor)
                wardogs::log_info("ocr.frozen_map_completed epoch=" + std::to_string(input_epoch_) +
                    " accepted=" + std::to_string(completion == wardogs::MapCaptureDecision::accept) +
                    " verified_frames=" + std::to_string(map_frame_evidence_.verified_frames()) +
                    " anchors_agree=" + std::to_string(map_frame_evidence_.anchors_agree()));
            finish_map_capture_request(message);
        }
        if (message.success && message.action == OcrAction::target &&
            (message.confirmed || !message.requires_review())) {
            try { (void)wardogs::calculate_shot(base_, message.point); }
            catch (const std::exception& error) { message.success = false; message.error = QString::fromUtf8(error.what()); }
        }
        if (!message.success) {
            wardogs::log_error(std::string("ocr.finished success=0 action=") +
                               action_name(message.action) +
                               " input_epoch=" + std::to_string(message.input_epoch) +
                               " elapsed_ms=" + std::to_string(message.elapsed_ms) + " error=" +
                               utf8(message.error));
            ocr_text_->setText(wardogs::i18n::text(QStringLiteral("Текст: ")) +
                (message.text.empty() ? wardogs::i18n::text(QStringLiteral("пусто")) : qtext(message.text)));
            ocr_hold_ = true;
            clear_result(wardogs::i18n::text(QStringLiteral("OCR не распознало новый захват · введите координаты вручную или повторите захват")));
            restore_failed_impact_guidance(message);
            update_readiness();
            set_status(wardogs::i18n::text(QStringLiteral("Координаты не распознаны: ")) + message.error, true);
            return;
        }
        {
            std::ostringstream diagnostic;
            diagnostic.imbue(std::locale::classic());
            diagnostic.precision(17);
            diagnostic << "ocr.finished success=1 action="
                       << action_name(message.action) << " point="
                       << message.point.x << ',' << message.point.y
                       << " confidence=" << message.confidence
                       << " elapsed_ms=" << message.elapsed_ms
                       << " review=" << message.requires_review()
                       << " confirmed=" << message.confirmed
                       << " input_epoch=" << message.input_epoch;
            wardogs::log_info(diagnostic.str());
        }
        QString confidence;
        if (message.confidence > 0.0F)
            confidence = wardogs::i18n::text(QStringLiteral(" · уверенность символов %1%")).arg(qRound(message.confidence * 100.0F));
        ocr_text_->setText(wardogs::i18n::text(QStringLiteral("Текст: ")) + qtext(message.text) + confidence + wardogs::i18n::text(QStringLiteral(" · %1 мс")).arg(qRound(message.elapsed_ms)));
        if (!message.confirmed && message.requires_review()) {
            log_coordinate_event("ocr.review_required", action_name(message.action),
                                 "ocr", message.point);
            QStringList reasons;
            if (message.force_review) reasons << (!message.evidence_review_reason.isEmpty()
                ? wardogs::i18n::text(message.evidence_review_reason) : message.map_coordinates
                ? wardogs::i18n::text(QStringLiteral("не удалось подтвердить полное чтение двух координат возле курсора"))
                : wardogs::i18n::text(QStringLiteral("не удалось подтвердить полную пару в активном поле чата")));
            if (message.assessment.ambiguous) reasons << wardogs::i18n::text(QStringLiteral("несколько разных пар X/Y"));
            if (message.assessment.pass_disagreement) reasons << wardogs::i18n::text(QStringLiteral("проходы распознавания расходятся"));
            if (message.assessment.low_confidence) reasons << wardogs::i18n::text(QStringLiteral("слабая уверенность символов"));
            if (message.assessment.multiple_lines) reasons << wardogs::i18n::text(QStringLiteral("выделено несколько строк"));
            wardogs::log_info("ocr.review_reason action=" + std::string(action_name(message.action)) +
                " ambiguous=" + std::to_string(message.assessment.ambiguous) +
                " pass_disagreement=" + std::to_string(message.assessment.pass_disagreement) +
                " low_confidence=" + std::to_string(message.assessment.low_confidence) +
                " evidence=" + utf8(message.evidence_review_reason));
            ocr_review_reason_->setText(wardogs::i18n::text(QStringLiteral("%1. Орудие, цель и поправки пока не изменены.")).arg(reasons.join(QStringLiteral("; "))));
            ocr_candidates_->clear();
            for (const auto& candidate : message.assessment.candidates)
                ocr_candidates_->addItem(qtext(wardogs::format_point(candidate)));
            ocr_candidates_->setCurrentText(qtext(wardogs::format_point(message.point)));
            pending_ocr_ = std::move(message);
            ocr_hold_ = true;
            clear_result(wardogs::i18n::text(QStringLiteral("Проверьте новый захват · наводка скрыта до подтверждения")));
            ocr_review_->show();
            if (mouse_timer_) mouse_timer_->stop();
            update_readiness();
            set_status(game_mode_ ? wardogs::i18n::text(QStringLiteral("OCR требует проверки · вернитесь через ")) + qtext(settings_.exit_game_mode_hotkey)
                                  : wardogs::i18n::text(QStringLiteral("Проверьте координаты в карточке OCR и подтвердите их")), true);
            return;
        }
        ocr_hold_ = false;
        if (message.action == OcrAction::calibration_impact) {
            if (message.impact_firing) {
                if (!record_continuous_impact(message.point, QStringLiteral("OCR"),
                                              *message.impact_firing, &message))
                    restore_failed_impact_guidance(message);
            } else {
                ocr_hold_ = true;
                clear_result(wardogs::i18n::text(QStringLiteral("Наводка выстрела не сохранена. Попадание не применено.")));
                set_status(wardogs::i18n::text(QStringLiteral("Наводка выстрела не сохранена. Попадание не применено.")), true);
            }
            update_readiness();
            return;
        }
        if (message.action == OcrAction::base) {
            advance_input_epoch();
            base_capture_pending_ = false;
            base_ = message.point;
            base_set_ = true;
            remember_accepted_point(wardogs::FireMissionKind::firing_position, message.point);
            target_.reset();
            invalidate_corrections();
            log_coordinate_event("coordinates.accepted", "base",
                message.confirmed ? "ocr_confirmed" : "ocr_auto", message.point);
            clear_result(wardogs::i18n::text(QStringLiteral("Орудие задано · укажите цель")));
            set_status(wardogs::i18n::text(QStringLiteral("Орудие распознано: ")) + qtext(wardogs::format_point(message.point)));
            base_input_->setText(qtext(wardogs::format_point(message.point)));
        } else {
            advance_input_epoch();
            target_ = message.point;
            remember_target(message.point, message.confirmed ? "ocr_confirmed" : "ocr_auto");
            if (!show_result(message.point))
                set_status(vehicle_mode_ ? sph2_workflow_hint()
                    : wardogs::i18n::text(QStringLiteral("Цель распознана: ")) +
                      qtext(wardogs::format_point(message.point)) + wardogs::i18n::text(QStringLiteral(" · расчёт готов")));
        }
        update_coordinates();
        if (message.action == OcrAction::base &&
            settings_.game_integration_enabled) enter_game_mode();
    }

    void sync_pinned_helpers() {
        if (pinned_window_) pinned_window_->set_helpers_status(settings_.game_helpers,
            reload_trigger_.armed() || reload_helper_.running()
                ? wardogs::GameHelperMode::reload : game_helper_.mode(),
            reload_trigger_.armed() && !reload_helper_.running());
    }

    std::filesystem::path reload_diagnostics_directory() const {
        return wardogs::settings_path().parent_path() / L"diagnostics" / L"reload";
    }

    void finish_reload_capture() {
        if (!reload_capture_context_ || reload_helper_.running()) return;
        // Join the stopped input worker before reading its retained frames.
        reload_helper_.stop();
        auto context = std::move(reload_capture_context_);
        if (context->recognition_failed) reload_region_tracker_.clear();
        else if (context->tracked && context->window) {
            if (!reload_region_tracker_.remember(context->region_key(), *context->tracked))
                wardogs::log_warning("reload.region_cache_rejected invalid_geometry=1");
        }
        auto session = std::move(context->recorder);
        if (!session) return;
        std::string outcome = reload_helper_.state() == wardogs::ReloadHelperState::completed
            ? "completed" : "stopped";
        if (const auto error = reload_helper_.last_error(); !error.empty()) outcome = error;
        if (context->recording_failed) outcome += "; diagnostic capture failed (see log)";
        if (reload_diagnostics_writer_.joinable()) reload_diagnostics_writer_.join();
        reload_diagnostics_saving_.store(true, std::memory_order_release);
        try {
            reload_diagnostics_writer_ = std::jthread([this, session, outcome] {
                if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL))
                    wardogs::log_warning("reload.diagnostics_priority_failed");
                QString failure;
                try {
                    session->save(outcome);
                    wardogs::log_info("reload.diagnostics_saved directory=" +
                        utf8(QString::fromStdWString(session->directory().native())));
                } catch (const std::exception& error) {
                    failure = QString::fromUtf8(error.what());
                    wardogs::log_error("reload.diagnostics_save_failed error=" + std::string(error.what()));
                }
                reload_diagnostics_saving_.store(false, std::memory_order_release);
                QMetaObject::invokeMethod(this, [this, failure] {
                    if (closing_) return;
                    if (!failure.isEmpty()) set_status(wardogs::i18n::text(
                        QStringLiteral("Не удалось сохранить диагностику перезарядки: %1")).arg(failure), true);
                    else if (!reload_helper_.running()) set_status(wardogs::i18n::text(
                        QStringLiteral("Диагностика перезарядки сохранена. Папка — в настройках помощников.")));
                }, Qt::QueuedConnection);
            });
        } catch (const std::exception& error) {
            reload_diagnostics_saving_.store(false, std::memory_order_release);
            wardogs::log_error("reload.diagnostics_writer_failed error=" + std::string(error.what()));
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось сохранить диагностику перезарядки: %1"))
                .arg(error_text(error)), true);
        }
    }

    void update_game_helper_status() {
        finish_reload_capture();
        sync_pinned_helpers();
        const auto mode = reload_trigger_.armed() || reload_helper_.running()
            ? wardogs::GameHelperMode::reload : game_helper_.mode();
        const bool waiting = reload_trigger_.armed() && !reload_helper_.running();
        const auto reason = game_helper_.stop_reason();
        const auto reload_state = last_started_helper_ == wardogs::GameHelperMode::reload && reload_cycle_started_
            ? reload_helper_.state() : wardogs::ReloadHelperState::stopped;
        const auto reload_count = last_started_helper_ == wardogs::GameHelperMode::reload && reload_cycle_started_
            ? reload_helper_.sent_count() : 0;
        const auto error = last_started_helper_ == wardogs::GameHelperMode::reload
                ? (reload_cycle_started_ ? reload_helper_.last_error() : std::string{}) : game_helper_.last_error();
        if (mode == displayed_helper_mode_ && reason == displayed_helper_reason_ &&
            error == displayed_helper_error_ && reload_state == displayed_reload_state_ &&
            reload_count == displayed_reload_count_ && waiting == displayed_reload_waiting_) return;
        displayed_helper_mode_ = mode;
        displayed_helper_reason_ = reason;
        displayed_helper_error_ = error;
        displayed_reload_state_ = reload_state;
        displayed_reload_count_ = reload_count;
        displayed_reload_waiting_ = waiting;
        if (helpers_button_) helpers_button_->setText(wardogs::i18n::text(
            mode == wardogs::GameHelperMode::build ? QStringLiteral("Build helper · работает") :
            mode == wardogs::GameHelperMode::team ? QStringLiteral("Team Piker · работает") :
            mode == wardogs::GameHelperMode::reload ? QStringLiteral("SPH-2 · перезарядка работает") :
            QStringLiteral("Помощники")));
        if (stop_helpers_button_) stop_helpers_button_->setVisible(mode != wardogs::GameHelperMode::none);
        if (tray_) tray_->setToolTip(mode == wardogs::GameHelperMode::none
            ? QStringLiteral("WARDOGS Fire Control") : QStringLiteral("WARDOGS Fire Control · ") +
                (mode == wardogs::GameHelperMode::build ? QStringLiteral("Build helper") :
                 mode == wardogs::GameHelperMode::team ? QStringLiteral("Team Piker") : QStringLiteral("SPH-2 reload")));
        if (mode == wardogs::GameHelperMode::reload) {
            if (waiting) {
                if (!error.empty()) set_status(wardogs::i18n::text(
                    QStringLiteral("Цикл SPH-2 остановлен: %1 · ожидание R"))
                    .arg(wardogs::i18n::text(QString::fromUtf8(error.c_str()))), true);
                else set_status(wardogs::i18n::text(QStringLiteral("Перезарядка SPH-2 включена · ожидание R")));
            } else set_status(wardogs::i18n::text(reload_state == wardogs::ReloadHelperState::verifying
                    ? QStringLiteral("Перезарядка SPH-2: нажатия · отправлено %1 из 16")
                    : QStringLiteral("Перезарядка SPH-2: следующий кадр · отправлено %1 из 16")).arg(reload_count));
        }
        if (mode == wardogs::GameHelperMode::none) {
            if (!error.empty()) set_status(wardogs::i18n::text(QStringLiteral("Помощник остановлен: ")) +
                wardogs::i18n::text(QString::fromUtf8(error.c_str())), true);
            else set_status(wardogs::i18n::text(reload_state == wardogs::ReloadHelperState::completed
                ? QStringLiteral("SPH-2: отправлены 4 комбинации · 16 нажатий")
                : QStringLiteral("Помощник остановлен")));
            wardogs::log_info("helper.stopped");
        }
    }

    void stop_game_helper() {
        const bool was_armed = reload_trigger_.armed();
        reload_trigger_.disarm();
        reload_trigger_window_ = nullptr;
        game_helper_.stop();
        reload_helper_.stop();
        if (!reload_helper_.release_pending()) reload_cycle_started_ = false;
        if (was_armed) wardogs::log_info("helper.disarmed mode=sph2_reload");
        update_game_helper_status();
    }

    void toggle_game_helper(wardogs::GameHelperMode mode, HWND activation_window) {
        if (game_helper_.running() && game_helper_.mode() == mode) {
            stop_game_helper();
            return;
        }
        if (diagnostic_ || closing_ || QApplication::activeModalWidget() ||
            !activation_window || GetForegroundWindow() != activation_window ||
            !is_wardogs_window(activation_window)) return;
        const auto& preferences = settings_.game_helpers;
        if ((mode == wardogs::GameHelperMode::build && !preferences.build.enabled) ||
            (mode == wardogs::GameHelperMode::team && !preferences.team.enabled)) return;
        // A shortcut in another application must not turn off a different
        // helper. Switch modes only after accepting a valid game activation.
        stop_game_helper();
        if (game_helper_.release_pending() || reload_helper_.release_pending()) {
            const auto error = reload_helper_.release_pending()
                ? reload_helper_.last_error() : game_helper_.last_error();
            set_status(wardogs::i18n::text(QString::fromUtf8(error.c_str())), true);
            return;
        }
        const auto hotkey = wardogs::parse_hotkey(mode == wardogs::GameHelperMode::build
            ? preferences.build.hotkey : preferences.team.hotkey);
        try {
            game_helper_.start(mode, preferences, {
                [activation_window] { return wardogs::helper_window_allows_input(
                    reinterpret_cast<std::uintptr_t>(activation_window)) &&
                    is_wardogs_window(activation_window); },
                [activation_window](bool pressed) {
                    return wardogs::send_helper_left_button(
                        reinterpret_cast<std::uintptr_t>(activation_window), pressed);
                },
                [hotkey] {
                    return !(GetAsyncKeyState(static_cast<int>(hotkey.virtual_key)) & 0x8000) &&
                        !(GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                        !(GetAsyncKeyState(VK_MENU) & 0x8000) &&
                        !(GetAsyncKeyState(VK_SHIFT) & 0x8000) &&
                        !(GetAsyncKeyState(VK_LBUTTON) & 0x8000);
                }});
            last_started_helper_ = mode;
            wardogs::log_info(mode == wardogs::GameHelperMode::build
                ? "helper.started mode=build" : "helper.started mode=team");
            update_game_helper_status();
        } catch (const std::exception& error) {
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось запустить помощник: ")) + error_text(error), true);
        }
    }

    void toggle_reload_helper(HWND activation_window) {
        if (reload_trigger_.armed() || reload_helper_.running()) { stop_game_helper(); return; }
        if (diagnostic_ || closing_ || application_paused_ || selecting_ ||
            !settings_.game_integration_enabled || !settings_.game_helpers.reload.enabled ||
            QApplication::activeModalWidget() || !activation_window ||
            GetForegroundWindow() != activation_window || !is_wardogs_window(activation_window)) return;
        stop_game_helper();
        if (game_helper_.release_pending() || reload_helper_.release_pending()) {
            const auto error = reload_helper_.release_pending()
                ? reload_helper_.last_error() : game_helper_.last_error();
            set_status(wardogs::i18n::text(QString::fromUtf8(error.c_str())), true);
            return;
        }
        reload_trigger_window_ = activation_window;
        reload_cycle_started_ = false;
        reload_trigger_.arm((GetAsyncKeyState('R') & 0x8000) != 0);
        last_started_helper_ = wardogs::GameHelperMode::reload;
        wardogs::log_info("helper.armed mode=sph2_reload trigger=R");
        update_game_helper_status();
    }

    void poll_reload_trigger() {
        if (!reload_trigger_.armed()) return;
        if (closing_ || !settings_.game_integration_enabled || !settings_.game_helpers.reload.enabled ||
            !reload_trigger_window_ || !IsWindow(reload_trigger_window_) ||
            (!reload_helper_.running() && reload_helper_.release_pending())) {
            stop_game_helper();
            return;
        }
        const bool down = (GetAsyncKeyState('R') & 0x8000) != 0;
        bool modifiers_clear = true;
        for (const int key : {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN})
            if (GetAsyncKeyState(key) & 0x8000) modifiers_clear = false;
        const bool eligible = !application_paused_ && !selecting_ && !QApplication::activeModalWidget() &&
            modifiers_clear && GetForegroundWindow() == reload_trigger_window_ &&
            is_wardogs_window(reload_trigger_window_) && wardogs::helper_window_allows_input(
                reinterpret_cast<std::uintptr_t>(reload_trigger_window_));
        if (reload_trigger_.update(eligible, down, reload_helper_.running(),
                                  std::chrono::steady_clock::now()))
            begin_reload_cycle(reload_trigger_window_);
    }

    void begin_reload_cycle(HWND activation_window) {
        if (!reload_trigger_.armed() || reload_helper_.running() ||
            activation_window != GetForegroundWindow()) return;
        finish_reload_capture();
        try {
            const auto hotkey = wardogs::parse_hotkey(settings_.game_helpers.reload.hotkey);
            auto context = std::make_shared<ReloadCaptureContext>();
            context->window = activation_window;
            context->client = reload_client_bounds(activation_window);
            context->search = wardogs::reload_search_rect(
                context->client.right - context->client.left, context->client.bottom - context->client.top,
                settings_.game_helpers.reload);
            context->tracked = reload_region_tracker_.lookup(context->region_key());
            if (reload_diagnostics_armed_ && !reload_diagnostics_saving_.load(std::memory_order_acquire)) {
                try {
                    const auto name = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) +
                        QLatin1Char('-') + QUuid::createUuid().toString(QUuid::WithoutBraces);
                    context->recorder = std::make_shared<wardogs_ui::ReloadDiagnosticSession>(
                        reload_diagnostics_directory() / name.toStdWString());
                } catch (const std::exception& error) {
                    reload_diagnostics_armed_ = false;
                    wardogs::log_error("reload.diagnostics_start_failed error=" + std::string(error.what()));
                    set_status(wardogs::i18n::text(QStringLiteral("Не удалось сохранить диагностику перезарядки: %1"))
                        .arg(error_text(error)), true);
                }
            }
            reload_helper_.start({
                [context] { return context->unchanged(); },
                [hotkey] {
                    for (const auto key : {static_cast<int>(hotkey.virtual_key), VK_CONTROL,
                             VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, 0x52})
                        if (GetAsyncKeyState(key) & 0x8000) return false;
                    return true;
                },
                [context] { return context->observe(); },
                [context](wardogs::ReloadDirection direction, bool pressed) {
                    if (pressed) {
                        if (!context->unchanged()) return false;
                        // Do not combine a synthetic direction with a physical
                        // modifier or another direction held by the player.
                        for (const int key : {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN,
                                             VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT})
                            if (GetAsyncKeyState(key) & 0x8000) return false;
                    }
                    return wardogs::send_reload_key(reinterpret_cast<std::uintptr_t>(context->window),
                                                     direction, pressed);
                }}, wardogs::reload_helper_timing(settings_.game_helpers.reload));
            reload_capture_context_ = context;
            if (context->recorder) {
                reload_diagnostics_armed_ = false;
                wardogs::log_info("reload.diagnostics_started one_cycle=1");
            }
            reload_cycle_started_ = true;
            last_started_helper_ = wardogs::GameHelperMode::reload;
            wardogs::log_info("helper.started mode=sph2_reload");
            update_game_helper_status();
        } catch (const std::exception& error) {
            // A failed cycle does not turn off the user's persistent mode.
            // The next fresh R can start another independently captured cycle.
            set_status(wardogs::i18n::text(QStringLiteral("Не удалось запустить помощник: ")) + error_text(error), true);
        }
    }

    std::optional<wardogs::ReloadHelperPreferences> select_reload_helper_region(
        const wardogs::ReloadHelperPreferences& preferences) {
        if (diagnostic_ || closing_ || selecting_ || busy_) return std::nullopt;
        // Only identify a visible window; never activate or open the process.
        struct Search { HWND window{}; unsigned count{}; bool failed{}; } search;
        EnumWindows([](HWND candidate, LPARAM context_data) noexcept -> BOOL {
            auto& result = *reinterpret_cast<Search*>(context_data);
            try {
                if (IsWindowVisible(candidate) && !IsIconic(candidate) && is_wardogs_window(candidate)) {
                    result.window = candidate; ++result.count;
                }
            } catch (...) { result.failed = true; return FALSE; }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        if (search.failed || search.count != 1)
            throw std::runtime_error("Для выбора области откройте одно окно WARDOGS");
        const auto original = reload_client_bounds(search.window);
        std::optional<wardogs::ReloadHelperPreferences> result;
        QString failure;
        bool finished{};
        QEventLoop loop;
        hide_for_selection();
        const bool started = selector_.begin([&](std::optional<wardogs::CaptureRegion> region, QString error) {
            failure = error;
            if (region) {
                try {
                    const auto client = reload_client_bounds(search.window);
                    if (!EqualRect(&original, &client))
                        throw std::runtime_error("Окно игры изменилось. Выберите область заново.");
                    const auto physical = wardogs::resolve_capture_region(*region);
                    result = wardogs::select_reload_region(preferences,
                        client.right - client.left, client.bottom - client.top,
                        {physical.left - client.left, physical.top - client.top,
                         physical.right - client.left, physical.bottom - client.top});
                } catch (const std::exception& exception) { failure = error_text(exception); }
            }
            finished = true; loop.quit();
        }, QStringLiteral("Выделите полосу стрелок перезарядки с небольшим отступом\nEsc или правая кнопка — отмена"));
        if (started && !finished) loop.exec();
        if (!finished) selector_.cancel();
        if (!closing_) restore_after_selection();
        if (!started) throw std::runtime_error("Не удалось начать выбор области");
        if (!failure.isEmpty()) throw std::runtime_error(utf8(failure));
        return result;
    }

    void edit_game_helpers() {
        stop_game_helper();
        if (closing_) return;
        GameHelpersDialog dialog(settings_, this, [this](const auto& preferences) {
            return select_reload_helper_region(preferences);
        });
        if (auto* checkbox = dialog.findChild<QCheckBox*>(QStringLiteral("reloadDiagnosticsOnce"))) {
            checkbox->setChecked(reload_diagnostics_armed_);
            checkbox->setEnabled(!reload_diagnostics_saving_.load(std::memory_order_acquire));
        }
        if (auto* folder = dialog.findChild<QPushButton*>(QStringLiteral("reloadDiagnosticsFolder"))) {
            connect(folder, &QPushButton::clicked, &dialog, [this, &dialog] {
                const auto directory = QString::fromStdWString(reload_diagnostics_directory().native());
                if (!QDir().mkpath(directory) || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
                    dialog.show_error(wardogs::i18n::text(QStringLiteral("Не удалось открыть папку диагностики перезарядки.")));
            });
        }
        unregister_hotkeys();
        for (;;) {
            if (dialog.exec() != QDialog::Accepted) {
                try { restore_current_hotkeys(); }
                catch (const std::exception& error) {
                    set_status(wardogs::i18n::text(QStringLiteral("Не удалось восстановить горячие клавиши: ")) + error_text(error), true);
                }
                return;
            }
            auto candidate = settings_;
            candidate.game_helpers = dialog.preferences();
            try {
                // Explicit helper assignments must be available exactly as
                // selected. The dialog remains open when Windows rejects one.
                register_hotkeys(candidate, false);
                if (!diagnostic_) wardogs::save_settings(candidate);
                settings_ = candidate;
                reload_diagnostics_armed_ = dialog.reload_diagnostics_requested();
                set_status(wardogs::i18n::text(QStringLiteral("Настройки помощников сохранены. Запуск — назначенной клавишей в игре.")));
                return;
            } catch (const std::exception& error) {
                unregister_hotkeys();
                dialog.show_error(error_text(error));
            }
        }
    }

    wardogs::AppSettings settings_from_dialog(const SettingsDialog& dialog) const {
        auto candidate = dialog.settings();
        // The map and mini card own these fields. Their queued callbacks can
        // finish during dialog.exec(), after the editor took its snapshot.
        candidate.last_game_map = settings_.last_game_map;
        candidate.pinned_card = settings_.pinned_card;
        return candidate;
    }

    void edit_settings() {
        enter_game_after_terrain_ = false;
        wardogs::log_info("settings.dialog_opened");
        if (busy_) {
            set_status(wardogs::i18n::text(QStringLiteral("Дождитесь окончания распознавания перед изменением настроек")));
            return;
        }
        if (pinned_window_) pinned_window_->flush_preferences();
        SettingsDialog dialog(settings_, this);
        if (mouse_timer_) mouse_timer_->stop();
        unregister_hotkeys();
        if (dialog.exec() != QDialog::Accepted) {
            try {
                restore_current_hotkeys();
            } catch (const std::exception& error) {
                set_status(wardogs::i18n::text(QStringLiteral("Не удалось восстановить горячие клавиши: ")) + error_text(error), true);
            }
            return;
        }
        auto candidate = settings_from_dialog(dialog);
        const bool adjust_ghost = dialog.adjust_ghost_requested();
        const auto previous = settings_;
        try {
            const auto hotkey_changes = register_hotkeys(candidate);
            register_mouse_trigger(candidate);
            if (!diagnostic_) wardogs::save_settings(candidate);
            settings_ = candidate;
            if (settings_.sph2_low_height_model != previous.sph2_low_height_model) {
                refresh_sph2_height_policy();
            }
            if (settings_.automatic_chat_region != previous.automatic_chat_region)
                last_capture_monitor_.clear();
            advance_input_epoch();
            discard_ocr_review();
            if (!settings_.game_integration_enabled) {
                exit_game_mode();
                set_ghost_enabled(false);
                if (ghost_window_) { ghost_window_->cancel_adjustment(); ghost_window_->hide(); }
            }
            if (ghost_window_) {
                ghost_window_->set_opacity_percent(
                    settings_.ghost_reticle.opacity_percent);
                ghost_window_->set_bearing_compensation(
                    settings_.ghost_reticle.bearing_compensation_deg);
                ghost_window_->set_width(settings_.ghost_reticle.width);
                sync_ghost_monitor();
                if (adjust_ghost && settings_.game_integration_enabled && !application_paused_) ghost_window_->begin_adjustment();
            }
            if (pinned_window_) {
                pinned_window_->configure_unlock_hotkey(settings_.pinned_card.unlock_hotkey);
            }
            if (worker_.joinable()) worker_.join();
            // None of these preferences changes the OCR models. Keep their
            // sessions instead of reloading them after every settings save.
            start_ocr_warmup();
            update_engine_summary(); update_action_labels(); update_region_summary(); update_readiness();
            wardogs::log_info("settings.saved");
            const auto saved_notice = ocr_hold_
                ? wardogs::i18n::text(QStringLiteral("Настройки сохранены. Последний OCR не применён · введите или захватите координаты заново."))
                : wardogs::i18n::text(QStringLiteral("Настройки сохранены и применены"));
            set_status(saved_notice + (hotkey_changes.isEmpty() ? QString{} :
                wardogs::i18n::text(QStringLiteral(". Занятые сочетания заменены: ")) + hotkey_changes));
        } catch (const std::exception& error) {
            try { auto restored = previous; register_hotkeys(restored, false); register_mouse_trigger(previous); }
            catch (const std::exception& rollback_error) {
                wardogs::log_error("settings.rollback_listener_failed error=" + std::string(rollback_error.what()));
            }
            set_status(wardogs::i18n::text(QStringLiteral("Настройки не сохранены: ")) + error_text(error), true);
        }
    }

    void unregister_hotkeys(bool preserve_helpers = false) {
        if (!preserve_helpers) stop_game_helper();
        ++hotkey_listener_epoch_;
        hotkey_listener_.stop();
    }

    void update_pause_controls() {
        if (pause_button_) {
            pause_button_->setText(wardogs::i18n::text(application_paused_
                ? QStringLiteral("Возобновить") : QStringLiteral("Пауза")));
            pause_button_->setToolTip(wardogs::i18n::text(application_paused_
                ? QStringLiteral("Возобновить захват · %1")
                : QStringLiteral("Пауза захвата · %1")) .arg(qtext(pause_hotkey_.display)));
            pause_button_->setAccessibleName(pause_button_->toolTip());
            if (pause_button_->property("highlighted").toBool() != application_paused_) {
                pause_button_->setProperty("highlighted", application_paused_);
                pause_button_->style()->unpolish(pause_button_);
                pause_button_->style()->polish(pause_button_);
            }
        }
        if (pinned_window_)
            pinned_window_->configure_pause_control(application_paused_, pause_hotkey_.display,
                [this] { toggle_application_pause(); });
        for (auto* button : {region_button_, base_button_, target_button_, quick_target_button_, calibration_ocr_})
            if (button) button->setEnabled(!application_paused_ && (diagnostic_ || settings_.game_integration_enabled));
    }

    void toggle_application_pause() {
        if (closing_) return;
        const bool requested_pause = !application_paused_;
        if (requested_pause) {
            application_paused_ = true;
            // Unlike the mouse helpers, reload requires screen capture.
            reload_helper_.stop();
            update_game_helper_status();
            reset_hud_observation();
            invalidate_accuracy_predictions();
            enter_game_after_terrain_ = false;
            // Release capture chords before attempting any new registration:
            // even a validation/OS failure must leave them free for the game.
            unregister_hotkeys(/*preserve_helpers=*/true);
            ++mouse_listener_epoch_;
            mouse_listener_.stop();
            advance_input_epoch();
            paused_capture_floor_ = input_epoch_;
            if (worker_.joinable()) worker_.request_stop();
            busy_ = false;
            if (selecting_) selector_.cancel();
            base_capture_pending_ = false;
            ocr_hold_ = false;
            if (ghost_window_) {
                ghost_window_->cancel_adjustment();
                ghost_window_->set_overlay_enabled(false);
            }
            // The previous accepted target/model survives cancellation of an
            // incomplete capture. Rebuild its visible command if OCR hid it.
            if (base_set_ && target_) show_result(*target_);
        } else {
            application_paused_ = false;
        }
        try {
            const auto changes = register_hotkeys(settings_, true, /*preserve_helpers=*/true);
            update_action_labels();
            if (pinned_window_)
                pinned_window_->configure_unlock_hotkey(settings_.pinned_card.unlock_hotkey);
            register_mouse_trigger();
            if (!changes.isEmpty()) wardogs::log_info("pause.hotkeys_changed changes=" + utf8(changes));
        } catch (const std::exception& error) {
            // Failure to register the active set cannot leave captures half
            // enabled. Pause stays safe; controls remain usable to retry.
            application_paused_ = true;
            wardogs::log_error("pause.hotkeys_failed error=" + std::string(error.what()));
            ++mouse_listener_epoch_;
            mouse_listener_.stop();
            try { register_hotkeys(settings_, false, /*preserve_helpers=*/true); }
            catch (const std::exception& recovery) {
                wardogs::log_error("pause.resume_shortcuts_unavailable error=" + std::string(recovery.what()));
                try { register_resume_only_hotkey(); }
                catch (const std::exception& resume_error) {
                    wardogs::log_error("pause.resume_only_failed error=" + std::string(resume_error.what()));
                }
            }
            update_readiness();
            sync_pinned_status();
            set_status(hotkey_listener_.active()
                ? wardogs::i18n::text(QStringLiteral("Захват на паузе · возобновить: %1"))
                    .arg(qtext(pause_hotkey_.display)) + QStringLiteral("\n") + error_text(error)
                : wardogs::i18n::text(QStringLiteral("Захват на паузе. Горячие клавиши недоступны: ")) + error_text(error), true);
            return;
        }
        if (!application_paused_ && ghost_window_) {
            ghost_window_->set_overlay_enabled(ghost_enabled_);
            sync_ghost_solution();
        }
        wardogs::log_info(std::string("application.capture_pause paused=") + (application_paused_ ? "1" : "0"));
        update_readiness();
        sync_pinned_result();
        set_status(wardogs::i18n::text(application_paused_
            ? QStringLiteral("Захват на паузе · возобновить: %1")
            : QStringLiteral("Захват возобновлён · пауза: %1")) .arg(qtext(pause_hotkey_.display)));
    }

    void unlock_pinned_window(const char* source) {
        if (!pinned_mode_ || !pinned_window_ || !pinned_window_->is_locked()) {
            wardogs::log_info(std::string("pinned.unlock_ignored source=") +
                              source);
            return;
        }
        wardogs::log_info(std::string("pinned.unlocked source=") + source);
        pinned_window_->set_locked(false);
    }

    void restore_current_hotkeys() {
        const auto changes = register_hotkeys(settings_);
        update_action_labels();
        if (pinned_window_)
            pinned_window_->configure_unlock_hotkey(settings_.pinned_card.unlock_hotkey);
        QString notice;
        bool notice_error = false;
        if (!changes.isEmpty()) {
            try {
                if (!diagnostic_) wardogs::save_settings(settings_);
                notice = wardogs::i18n::text(QStringLiteral("Занятые сочетания заменены и сохранены: ")) + changes;
            } catch (const std::exception& error) {
                notice_error = true;
                notice = wardogs::i18n::text(QStringLiteral("Свободные сочетания действуют в этом сеансе: ")) + changes +
                         wardogs::i18n::text(QStringLiteral(". Сохранить не удалось: ")) + error_text(error);
            }
        }
        try { register_mouse_trigger(); }
        catch (const std::exception& error) {
            exit_game_mode();
            set_status(wardogs::i18n::text(QStringLiteral("Клавиши восстановлены")) +
                (changes.isEmpty() ? QString{} : QStringLiteral(": ") + changes) +
                wardogs::i18n::text(QStringLiteral(". Режим игры завершён: обработчик средней кнопки недоступен. ")) +
                error_text(error), true);
            return;
        }
        if (!notice.isEmpty()) set_status(notice, notice_error);
    }

    void register_resume_only_hotkey() {
        // This error recovery cannot retain the helper's stop shortcut. Never
        // leave a running input loop after losing that control.
        stop_game_helper();
        std::vector<wardogs::Hotkey> configured{
            wardogs::parse_hotkey(settings_.region_hotkey),
            wardogs::parse_hotkey(settings_.base_hotkey),
            wardogs::parse_hotkey(settings_.target_hotkey),
            wardogs::parse_hotkey(settings_.quick_target_hotkey),
            wardogs::parse_hotkey(settings_.impact_hotkey),
            wardogs::parse_hotkey(settings_.ghost_arc_hotkey),
            wardogs::parse_hotkey(settings_.pinned_card.unlock_hotkey),
            wardogs::parse_hotkey(settings_.exit_game_mode_hotkey)};
        if (settings_.game_helpers.build.enabled)
            configured.push_back(wardogs::parse_hotkey(settings_.game_helpers.build.hotkey));
        if (settings_.game_helpers.team.enabled)
            configured.push_back(wardogs::parse_hotkey(settings_.game_helpers.team.hotkey));
        if (settings_.game_helpers.reload.enabled)
            configured.push_back(wardogs::parse_hotkey(settings_.game_helpers.reload.hotkey));
        wardogs::validate_unique_hotkeys(configured);
        wardogs::validate_reload_input_hotkeys(configured, settings_.game_helpers.reload.enabled);
        std::vector<wardogs::Hotkey> attempted(configured.begin(), configured.end());
        const QPointer<MainWindow> self(this);
        // Each retry here follows a registered but incompatible modifier
        // fallback, never an unrelated OS/resource failure. Every chosen key
        // must remain distinct from the complete, currently released set.
        for (int attempt = 0; attempt < 5; ++attempt) {
            const auto candidate = available_pause_hotkey(attempted, pause_hotkey_);
            attempted.push_back(candidate);
            const auto listener_epoch = ++hotkey_listener_epoch_;
            const auto callback = [self, listener_epoch](std::size_t index) {
                if (!self || index != 0) return;
                QMetaObject::invokeMethod(self, [self, listener_epoch] {
                    if (self) self->dispatch_registered_hotkey(8, listener_epoch);
                }, Qt::QueuedConnection);
            };
            const std::array values{candidate};
            const auto actual = hotkey_listener_.start_with_conflict_fallback(values, callback);
            if (actual.size() != 1) {
                unregister_hotkeys();
                throw std::invalid_argument("Windows вернула неполный набор горячих клавиш");
            }
            try {
                auto complete = std::vector<wardogs::Hotkey>(configured.begin(), configured.end());
                complete.push_back(actual.front());
                try { wardogs::validate_unique_hotkeys(complete); }
                catch (const std::invalid_argument&) {
                    unregister_hotkeys();
                    wardogs::log_warning("pause.resume_only_candidate_conflicts key=" +
                        one_line_utf8(qtext(actual.front().display)));
                    continue;
                }
                pause_hotkey_ = actual.front();
                wardogs::log_info("pause.resume_only_registered key=" +
                    one_line_utf8(qtext(pause_hotkey_.display)));
                return;
            } catch (...) {
                unregister_hotkeys();
                throw;
            }
        }
        throw std::invalid_argument("Нет свободного сочетания для паузы захвата");
    }

    QString register_hotkeys(wardogs::AppSettings& settings, bool recover_conflicts = true,
                             bool preserve_helpers = false) {
        if (diagnostic_) return {};
        if (!preserve_helpers) stop_game_helper();
        auto configured = std::array{
            wardogs::parse_hotkey(settings.region_hotkey),
            wardogs::parse_hotkey(settings.base_hotkey),
            wardogs::parse_hotkey(settings.target_hotkey),
            wardogs::parse_hotkey(settings.quick_target_hotkey),
            wardogs::parse_hotkey(settings.impact_hotkey),
            wardogs::parse_hotkey(settings.ghost_arc_hotkey),
            wardogs::parse_hotkey(settings.pinned_card.unlock_hotkey),
            wardogs::parse_hotkey(settings.exit_game_mode_hotkey)};
        wardogs::validate_unique_hotkeys(configured);
        auto complete = std::vector<wardogs::Hotkey>(configured.begin(), configured.end());
        if (settings.game_helpers.build.enabled)
            complete.push_back(wardogs::parse_hotkey(settings.game_helpers.build.hotkey));
        if (settings.game_helpers.team.enabled)
            complete.push_back(wardogs::parse_hotkey(settings.game_helpers.team.hotkey));
        if (settings.game_helpers.reload.enabled)
            complete.push_back(wardogs::parse_hotkey(settings.game_helpers.reload.hotkey));
        wardogs::validate_unique_hotkeys(complete);
        wardogs::validate_reload_input_hotkeys(complete, settings.game_helpers.reload.enabled);
        const auto pause_key = available_pause_hotkey(complete, pause_hotkey_);
        std::vector<wardogs::Hotkey> values;
        std::vector<std::size_t> actions;
        for (std::size_t index = 0; index < configured.size(); ++index) {
            if (!settings.game_integration_enabled || (application_paused_ && index < 6)) continue;
            values.push_back(configured[index]);
            actions.push_back(index);
        }
        // Capture pause leaves helpers and their start/stop shortcuts active.
        // Their worker keeps enforcing the original foreground HWND/desktop.
        if (settings.game_helpers.build.enabled) {
            values.push_back(wardogs::parse_hotkey(settings.game_helpers.build.hotkey));
            actions.push_back(9);
        }
        if (settings.game_helpers.team.enabled) {
            values.push_back(wardogs::parse_hotkey(settings.game_helpers.team.hotkey));
            actions.push_back(10);
        }
        if (settings.game_helpers.reload.enabled) {
            values.push_back(wardogs::parse_hotkey(settings.game_helpers.reload.hotkey));
            actions.push_back(11);
        }
        values.push_back(pause_key);
        actions.push_back(8);
        wardogs::validate_unique_hotkeys(values);
        {
            std::ostringstream diagnostic;
            diagnostic << "hotkey.configure";
            for (std::size_t index = 0; index < values.size(); ++index) {
                diagnostic << " key" << actions[index] << '='
                           << one_line_utf8(qtext(values[index].display))
                           << "(vk=0x" << std::hex << std::uppercase
                           << values[index].virtual_key << ",mod=0x"
                           << values[index].modifiers << std::dec << ')';
            }
            wardogs::log_info(diagnostic.str());
        }
        const QPointer<MainWindow> self(this);
        const auto listener_epoch = ++hotkey_listener_epoch_;
        const auto callback = [self, actions, listener_epoch](std::size_t index) {
            if (!self) return;
            const HWND activation_window = GetForegroundWindow();
            QMetaObject::invokeMethod(self, [self, actions, index, listener_epoch, activation_window] {
                if (!self || listener_epoch != self->hotkey_listener_epoch_ || index >= actions.size()) return;
                auto* const window = self.data();
                if (actions[index] == 11) { window->toggle_reload_helper(activation_window); return; }
                if (actions[index] == 9 || actions[index] == 10) {
                    window->toggle_game_helper(actions[index] == 9
                        ? wardogs::GameHelperMode::build : wardogs::GameHelperMode::team, activation_window);
                    return;
                }
                window->dispatch_registered_hotkey(actions[index], listener_epoch);
            }, Qt::QueuedConnection);
        };
        if (!recover_conflicts) {
            hotkey_listener_.start(values, callback);
            pause_hotkey_ = pause_key;
            return {};
        }
        const auto actual = hotkey_listener_.start_with_conflict_fallback(values, callback);
        try {
            if (actual.size() != actions.size()) throw std::invalid_argument("Windows вернула неполный набор горячих клавиш");
            auto next_pause_key = pause_key;
            auto helper_preferences = settings.game_helpers;
            for (std::size_t index = 0; index < actions.size(); ++index) {
                if (actions[index] < configured.size()) configured[actions[index]] = actual[index];
                else if (actions[index] == 8) next_pause_key = actual[index];
                else {
                    auto& key = actions[index] == 9 ? helper_preferences.build.hotkey :
                        actions[index] == 10 ? helper_preferences.team.hotkey : helper_preferences.reload.hotkey;
                    if (wardogs::parse_hotkey(key) != actual[index]) {
                        throw std::invalid_argument("Клавиша помощника занята. Откройте «Помощники» и назначьте другую клавишу");
                    }
                    key = actual[index].display;
                }
            }
            // A paused registration must not choose a fallback that steals a
            // currently released capture key when the app later resumes.
            auto all_effective = std::vector<wardogs::Hotkey>(configured.begin(), configured.end());
            if (helper_preferences.build.enabled) all_effective.push_back(wardogs::parse_hotkey(helper_preferences.build.hotkey));
            if (helper_preferences.team.enabled) all_effective.push_back(wardogs::parse_hotkey(helper_preferences.team.hotkey));
            if (helper_preferences.reload.enabled) all_effective.push_back(wardogs::parse_hotkey(helper_preferences.reload.hotkey));
            all_effective.push_back(next_pause_key);
            wardogs::validate_unique_hotkeys(all_effective);
            wardogs::validate_reload_input_hotkeys(all_effective, helper_preferences.reload.enabled);
            auto changes = apply_registered_hotkeys(settings, configured);
            settings.game_helpers = helper_preferences;
            pause_hotkey_ = std::move(next_pause_key);
            if (!changes.isEmpty())
                wardogs::log_info("hotkey.conflicts_resolved changes=" + utf8(changes));
            return changes;
        }
        catch (...) { hotkey_listener_.stop(); throw; }
    }

    void handle_hotkey(std::size_t index) {
                if (closing_) return;
                if (index == 8) { toggle_application_pause(); return; }
                if (closing_ || !settings_.game_integration_enabled || QApplication::activeModalWidget()) return;
                if (application_paused_ && index < 6) return;
                if (index < 6 && !isActiveWindow() && !wardogs_is_foreground()) {
                    wardogs::log_info("hotkey.ignored foreground_not_game_or_own");
                    return;
                }
                wardogs::log_info("hotkey.handle index=" +
                                  std::to_string(index) + " active_window=" +
                                  (isActiveWindow() ? "1" : "0") +
                                  " visible=" + (isVisible() ? "1" : "0") +
                                  " pinned=" + (pinned_mode_ ? "1" : "0") +
                                  " " + foreground_summary());
                if (index == 0) begin_region_setup();
                else if (index == 1) start_ocr(OcrAction::base);
                else if (index == 2) start_ocr(OcrAction::target);
                else if (index == 3) begin_quick_target();
                else if (index == 4) start_ocr(OcrAction::calibration_impact);
                else if (index == 5) toggle_ghost_arc();
                else if (index == 6) unlock_pinned_window("hotkey");
                else if (index == 7) exit_game_mode();
    }

    void dispatch_registered_hotkey(std::size_t action, std::uint64_t listener_epoch) {
        if (listener_epoch == hotkey_listener_epoch_) handle_hotkey(action);
    }
};

constexpr auto style_sheet = R"(
QWidget { color:#dbe4ef; font-size:13px; }
QMainWindow,QDialog { background:#0b1018; }
QScrollArea#mainContentScroll { background:#0b1018; border:0; }
QWidget#mainContent,QWidget#mainContentViewport { background:#0b1018; }
QFrame#appFrame { background:#0b1018; border:3px solid transparent;
                  border-radius:9px; }
QFrame#appFrame[error="true"] { border-color:#ef4444; }
QWidget#windowTitleBar { background:#101821; border:0; }
QLabel#windowTitleText { color:#cbd5e1; font-size:12px; font-weight:500; }
QToolButton[windowControl="true"] { background:transparent; border:0;
    border-radius:7px; padding:0; }
QToolButton[windowControl="true"]:hover { background:#1d2a3b; }
QToolButton[windowControl="true"]:pressed { background:#263750; }
QToolButton[closeControl="true"]:hover { background:#c42b1c; }
QToolButton[closeControl="true"]:pressed { background:#a92317; }
QFrame#pinnedFrame { background:#0b141f; border:1px solid #35495b; border-radius:11px; }
QFrame#pinnedFrame[error="true"] { border-color:#ef4444; }
QFrame#pinnedFrame QFrame#resultCard,
QFrame#pinnedFrame QFrame#vehicleSolutionCard {
    background:#121f2e; border:1px solid #26394b; border-radius:7px;
}
QFrame#pinnedFrame QFrame#vehicleSolutionCard[selected="true"],
QFrame#vehicleSolutionCard[selected="true"] {
    background:#102e32; border:1px solid #317f79; border-left:3px solid #64e0c3;
}
QWidget#pinnedContextMenu { background:transparent; }
QLabel#pinnedUnlockLabel { color:#8190a3; font-size:11px; }
QKeySequenceEdit#pinnedUnlockHotkey { background:#0b1220; border:1px solid transparent;
    border-radius:7px; padding:5px 7px; font-size:12px; }
QKeySequenceEdit#pinnedUnlockHotkey:focus { border-color:#3569ae; }
QToolButton[pinnedMenuButton="true"] { background:transparent; border:0;
    border-radius:9px; padding:5px; }
QToolButton[pinnedMenuButton="true"]:hover { background:#1e293b; }
QToolButton[pinnedMenuButton="true"]:checked { background:#1e3e75; }
QToolButton[pinnedMenuButton="true"]:checked:hover { background:#254b8c; }
QSlider[opacitySlider="true"]::groove:horizontal { height:5px; background:#334155;
    border-radius:2px; }
QSlider[opacitySlider="true"]::sub-page:horizontal { background:#38bdf8;
    border-radius:2px; }
QSlider[opacitySlider="true"]::handle:horizontal { background:#e2e8f0;
    border:1px solid #64748b; width:15px; margin:-6px 0; border-radius:7px; }
QSlider[opacitySlider="true"]::handle:horizontal:hover { background:#f8fafc;
    border-color:#38bdf8; }
QLabel#title,QLabel#dialogTitle { color:#f4f7fb; font-size:25px; font-weight:700; }
QLabel#dialogTitle { font-size:22px; }
QLabel#muted { color:#8190a3; }
QLabel#status { color:#75c9e8; padding:6px 4px 2px 4px; }
QLabel#status[error="true"] { color:#fca5a5; }
QLabel#resultCaption { color:#8190a3; font-size:12px; font-weight:600; }
QLabel#rawResult { color:#97abc2; font-size:12px; padding:3px; }
QFrame#resultCard { background:#0d1521; border:0; border-radius:10px; }
QFrame#vehicleSolutionCard { background:#0d1521; border:0; border-radius:10px; }
QFrame#vehicleSolutionCard[unavailable="true"] { background:#171b25; }
QLabel#solutionArc { color:#8291a5; font-size:12px; font-weight:600; }
QLabel#solutionMetricCaption { color:#b5c5dc; font-size:11px; font-weight:600; }
QLabel#solutionDistance,QLabel#solutionBearing,QLabel#solutionMil {
    font-family:"Bahnschrift"; font-size:25px; font-weight:700; }
QLabel#solutionDistance { color:#f6c478; }
QLabel#solutionBearing { color:#75e5d0; }
QLabel#solutionMil { color:#c4b5fd; }
QLabel#solutionMil[unavailable="true"] { color:#fca5a5; font-size:19px; }
QGroupBox#vehicleResultGroup[error="true"] { border:2px solid #ef4444; }
QGroupBox { background:#111925; border:0; border-radius:12px;
            margin-top:0; padding-top:0; font-weight:500; }
QLineEdit,QPlainTextEdit,QKeySequenceEdit,QComboBox,QDoubleSpinBox,QSpinBox { background:#0c1420;
    border:1px solid #28394c; border-radius:8px; padding:8px 9px; color:#f3f6fa;
    selection-background-color:#2563eb; }
QLineEdit:focus,QPlainTextEdit:focus,QKeySequenceEdit:focus,QComboBox:focus,QDoubleSpinBox:focus,QSpinBox:focus {
    border-color:#63d8c5;
}
QComboBox::drop-down { border:0; width:28px; }
QComboBox QAbstractItemView { background:#131d2b; border:0;
    color:#f3f6fa; selection-background-color:#1e3e75; padding:5px; }
QPushButton { background:#192638; border:0; border-radius:8px;
              padding:8px 11px; min-height:18px; outline:0; }
QPushButton:hover { background:#23344a; }
QPushButton:pressed { background:#182f55; }
QPushButton[quiet="true"] { background:#151f2e; color:#c8d3df; }
QPushButton[quiet="true"]:hover { background:#202f43; color:#f2f6fb; }
QPushButton[primary="true"] { background:#1e3e75; color:#f7f9fc; }
QPushButton[primary="true"]:hover { background:#285297; }
QPushButton#arcToggle { min-width:58px; padding-left:8px; padding-right:8px;
    background:#0c1420; color:#9aa8b8; }
QPushButton#arcToggle:hover { background:#192638; color:#e6edf5; }
QPushButton#arcToggle[highlighted="true"] { background:#1e3e75; color:#f8fafc;
    font-weight:700; }
QPushButton#arcToggle[highlighted="true"]:hover { background:#285297; }
QPushButton#arcToggle[highlighted="true"]:pressed { background:#183563; }
QPushButton#iconButton { background:transparent; border:0;
                         border-radius:9px; padding:6px; min-height:0; }
QPushButton#iconButton:hover { background:#192638; }
QPushButton#iconButton:pressed { background:#1e3e75; }
QPushButton#iconButton[highlighted="true"] { background:#1e3e75; color:#f8fafc; }
QPushButton:disabled { color:#667487; background:#141c28; }
QToolTip { color:#eef3f8; background:#1a2636; border:0; padding:5px; }
QScrollBar:vertical { background:transparent; width:9px; margin:0; }
QScrollBar::handle:vertical { background:#334459; border-radius:4px; min-height:24px; }
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0; }

QLabel#brandTitle { color:#edf4ff; font-family:"Bahnschrift"; font-size:23px; font-weight:700; letter-spacing:2px; }
QLabel#brandSubtitle { color:#8fa1ba; font-size:10px; letter-spacing:1px; }
QLabel#versionBadge { color:#63d8c5; background:#14292b; border:1px solid #224247; border-radius:8px; padding:6px 10px; font-size:10px; }
QWidget { font-family:"Segoe UI"; }
QGroupBox { background:#111b28; border:1px solid #213047; border-radius:12px; margin-top:8px; padding-top:7px; }
QGroupBox::title { subcontrol-origin:margin; left:16px; padding:0 5px; color:#8fa1ba; font-size:10px; font-weight:700; }
QLabel[metric="true"] { font-family:"Bahnschrift"; font-size:29px; font-weight:700; }
QLabel#mainMil[rangeError="true"] { font-size:15px; }
QLabel#baseSummary,QLabel#targetSummary { font-size:12px; color:#b5c5dc; padding-top:3px; }
QLabel#regionSummary,QLabel#ocrText { color:#8fa1ba; font-size:11px; }
QLabel#readiness { color:#b5c5dc; padding:5px 0; }
QLabel#gameTip { color:#8fa1ba; background:#101b28; border:1px solid #25364b; border-radius:12px; padding:16px; font-size:12px; }
QLabel#status { color:#63d8c5; background:#111b28; border:1px solid #213047; border-radius:10px; padding:12px 14px; font-size:12px; }
QLabel#status[error="true"] { color:#ffa09e; border-color:#6b3841; background:#251b25; }
QPushButton[primary="true"] { background:#63d8c5; color:#071b1a; font-weight:700; }
QPushButton[primary="true"]:hover { background:#81e7d7; }
QPushButton[primary="true"]:pressed { background:#42b8a7; }
QPushButton[primary="true"]:disabled { background:#213b3e; color:#708b91; }
QPushButton { border:1px solid #2b3b50; min-height:22px; }
QPushButton:hover { background:#253b50; border-color:#3e5c70; }
QPushButton:checked { background:#214d4b; border-color:#63d8c5; }
QPushButton#weaponButton { background:#1c2a3d; border-color:#3a4e65; color:#f0b45d; }
QPushButton#helpButton,QPushButton#settingsButton { background:#152234; padding:0; }
QToolButton#calibrationToggle { color:#b5c5dc; background:#152234; border:1px solid #2b3b50; border-radius:8px; padding:10px; }
QToolButton#calibrationToggle:checked { color:#63d8c5; border-color:#326c65; }
QToolButton#manualControlsToggle { color:#b5c5dc; background:#152234; border:1px solid #2b3b50; border-radius:8px; padding:9px 12px; }
QToolButton#manualControlsToggle:hover, QToolButton#manualControlsToggle:checked { color:#63d8c5; border-color:#326c65; }
QLineEdit:focus,QPlainTextEdit:focus,QKeySequenceEdit:focus,QComboBox:focus,QDoubleSpinBox:focus { border-color:#63d8c5; }
QLineEdit { min-height:22px; border-color:#29374b; }
QTabWidget::pane { border:1px solid #2b3b50; border-radius:8px; background:#111b28; }
QTabBar::tab { background:#152234; color:#8fa1ba; padding:10px 17px; border:0; margin:2px; border-radius:6px; }
QTabBar::tab:selected { background:#244b4b; color:#63d8c5; }
QSpinBox { background:#0c1420; color:#e8eef7; border:1px solid #2b3b50; border-radius:8px; padding:7px; }
QMenu { background:#111b28; border:1px solid #34445a; padding:6px; }
QMenu::item { padding:8px 22px; border-radius:5px; }
QMenu::item:selected { background:#244b4b; }
QGroupBox#terrainControls,QGroupBox#quickWorkflow,QGroupBox#fireControlGroup { margin-top:0; padding-top:0; }
QLabel[workflowStep="true"] { background:#162536; color:#8fa1ba; border-radius:8px; padding:6px 10px; font-size:12px; }
QLabel[workflowStep="true"][complete="true"] { background:#15322f; color:#81e7d7; }
QLabel#nextStep { color:#edf4ff; font-size:15px; padding:6px 2px 2px; }
QLabel#fireControlCompact { color:#edf4ff; font-size:14px; }
QLabel#terrainAssistance { color:#a9b9ca; font-size:12px; }
QToolButton { color:#b5c5dc; background:#152234; border:1px solid #2b3b50; border-radius:8px; padding:8px 10px; }
QToolButton:hover,QToolButton:checked { color:#81e7d7; border-color:#326c65; }
QLabel[secondaryMetric="true"] { color:#8fa1ba; font-size:16px; }
QLabel[auxiliarySection="true"] { color:#b5c5dc; font-size:13px; font-weight:600; }
QWidget[auxiliaryDetails="true"] { background:#0f1926; border-radius:8px; }
QTextBrowser { background:#111b28; border:0; padding:12px; color:#dbe5ef; }
QGroupBox::title { font-size:12px; font-weight:600; }
)";

}  // namespace

int run_application(int argc, char* argv[]) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct ApartmentScope {
        ApartmentScope() { winrt::init_apartment(winrt::apartment_type::single_threaded); }
        ~ApartmentScope() { winrt::uninit_apartment(); }
    } apartment;
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("WardogsFireControl"));
    app.setApplicationDisplayName(QStringLiteral("WARDOGS Fire Control"));
    app.setApplicationVersion(QStringLiteral(WARDOGS_VERSION));
    app.setWindowIcon(wardogs_application_icon());
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(13);
    app.setFont(font);
    app.setStyleSheet(QString::fromUtf8(style_sheet));
    const auto arguments = app.arguments();
    auto argument_value = [&](const QString& flag) {
        for (const auto& argument : arguments)
            if (argument.startsWith(flag + QLatin1Char('='))) return argument.mid(flag.size() + 1);
        return QString{};
    };
    QString snapshot_path, snapshot_mode;
    for (const auto& mode : {QStringLiteral("ui"), QStringLiteral("manual-ui"), QStringLiteral("compact-ui"), QStringLiteral("pinned-ui"), QStringLiteral("review-ui"),
                            QStringLiteral("settings-ui"), QStringLiteral("helpers-ui"), QStringLiteral("helpers-team-ui"), QStringLiteral("helpers-reload-ui"),
                            QStringLiteral("helpers-humanizer-ui"),
                            QStringLiteral("tutorial-ui"), QStringLiteral("notice-ui"),
                            QStringLiteral("vehicle-ui"), QStringLiteral("vehicle-pinned-ui"),
                            QStringLiteral("vehicle-pinned-locked-ui"), QStringLiteral("vehicle-pinned-menu-ui"),
                            QStringLiteral("calibration-ui"), QStringLiteral("recognition"),
                            QStringLiteral("recognition-bottom"), QStringLiteral("tutorial-bottom"),
                            QStringLiteral("tutorial-keys"), QStringLiteral("tutorial-help"), QStringLiteral("workspace-ui"),
                            QStringLiteral("first-start-ui"), QStringLiteral("workspace-sidebar-ui"),
                            QStringLiteral("standalone-ui"),
                            QStringLiteral("pinned-menu-ui"), QStringLiteral("pinned-locked-ui"),
                            QStringLiteral("pinned-helpers-ui"), QStringLiteral("vehicle-pinned-helpers-ui"), QStringLiteral("vehicle-pinned-reload-ui"),
                            QStringLiteral("reticle-ui"), QStringLiteral("selection-ui"),
                            QStringLiteral("recognition-hotkeys"), QStringLiteral("recognition-reticle"),
                            QStringLiteral("review-bottom-ui"), QStringLiteral("manual-bottom-ui"),
                            QStringLiteral("folder-ui"), QStringLiteral("error-ui"), QStringLiteral("sabatulo-ui"),
                            QStringLiteral("bakurani-ui"), QStringLiteral("ozeti-ui"), QStringLiteral("zestafona-ui"),
                            QStringLiteral("terrain-sync-ui"), QStringLiteral("terrain-retry-ui"),
                            QStringLiteral("planning-ui"), QStringLiteral("planning-positions-ui"),
                            QStringLiteral("planning-times-ui"), QStringLiteral("planning-profiles-ui"), QStringLiteral("planning-details-ui"),
                            QStringLiteral("fire-control-ui")}) {
        const auto flag = QStringLiteral("--") + mode + QStringLiteral("-snapshot");
        QString path = argument_value(flag);
        if (path.isEmpty()) {
            QString variable = mode.toUpper();
            variable.replace(QLatin1Char('-'), QLatin1Char('_'));
            path = qEnvironmentVariable((QStringLiteral("WARDOGS_") + variable + QStringLiteral("_SNAPSHOT")).toLatin1().constData());
        }
        if (!path.isEmpty()) {
            snapshot_path = path; snapshot_mode = mode;
            snapshot_mode.remove(QStringLiteral("-ui"));
            if (snapshot_mode == QStringLiteral("manual")) snapshot_mode = QStringLiteral("manual");
            break;
        }
    }
    const QString test_path = argument_value(QStringLiteral("--self-test"));
    bool valid_snapshot_delay = false;
    const int requested_snapshot_delay = argument_value(QStringLiteral("--snapshot-delay-ms")).toInt(&valid_snapshot_delay);
    const int snapshot_delay = valid_snapshot_delay ? std::clamp(requested_snapshot_delay, 100, 10000) : 100;
    const bool diagnostic = !snapshot_path.isEmpty() || !test_path.isEmpty();
    wardogs::i18n::set_language(argument_value(QStringLiteral("--language")) == QStringLiteral("en")
        ? wardogs::UiLanguage::english : wardogs::UiLanguage::russian);
    if (arguments.contains(QStringLiteral("--help"))) {
        QMessageBox::information(nullptr, QStringLiteral("WARDOGS Fire Control"),
            wardogs::i18n::text(QStringLiteral("Двойной щелчок запускает приложение.\n--unlock-pinned: снять блокировку карточки.\n"
                           "--ui-snapshot=путь.png: снимок окна без изменения профиля.\n"
                           "--self-test=путь.json: диагностические проверки.\n"
                           "--test-image=путь.png: дополнительный OCR-тест.")));
        return 0;
    }
    if (!diagnostic && arguments.contains(QStringLiteral("--unlock-pinned"))) {
        const bool signaled = wardogs_ui::signal_pinned_unlock_event();
        return signaled ? 0 : 1;
    }
    struct HandleOwner {
        HANDLE value{};
        ~HandleOwner() { if (value) CloseHandle(value); }
    } instance;
    if (!diagnostic) {
        instance.value = CreateMutexW(nullptr, FALSE, L"Local\\SoNiX.WardogsFireControl.Instance");
        if (!instance.value) {
            QMessageBox::critical(nullptr, wardogs::i18n::text(QStringLiteral("Не удалось запустить")), wardogs::i18n::text(QStringLiteral("Windows не разрешила создать экземпляр приложения.")));
            return 1;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            HandleOwner show{OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SoNiX.WardogsFireControl.Show")};
            if (show.value) SetEvent(show.value);
            return 0;
        }
        wardogs_ui::configure_taskbar_identity();
    }
    try {
        const auto log_path = diagnostic
            ? std::filesystem::path{QFileInfo(test_path.isEmpty() ? snapshot_path : test_path).absolutePath().toStdWString()} / L"diagnostic.log"
            : wardogs::settings_path().parent_path() / L"logs" / L"latest.log";
        const bool logging_started = wardogs::initialize_session_log(log_path, WARDOGS_VERSION);
        if (!logging_started) {
            if (diagnostic) return 1;
            QMessageBox::warning(nullptr, wardogs::i18n::text(QStringLiteral("Диагностика")),
                wardogs::i18n::text(QStringLiteral("Журнал недоступен. Проверьте доступ к папке приложения в профиле Windows.")) +
                QStringLiteral("\n") + QString::fromStdWString(log_path.wstring()));
        }
        wardogs::log_info("application.initialized version=" WARDOGS_VERSION);
        wardogs::log_info("application.context mode=" + std::string(diagnostic ? "diagnostic" : "user") +
            " executable=" + QCoreApplication::applicationFilePath().toUtf8().toStdString() +
            " started_utc=" + QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString());
        MainWindow window(diagnostic);
        // Publish even an unfinished capture or a quiet session once per second.
        // Report a later disk/rotation failure once, without blocking input.
        QTimer log_timer(&window);
        bool log_failure_reported = !logging_started;
        QObject::connect(&log_timer, &QTimer::timeout, &window, [&] {
            if (log_failure_reported || wardogs::flush_session_log()) return;
            log_failure_reported = true;
            if (diagnostic) { app.exit(1); return; }
            auto* warning = new QMessageBox(QMessageBox::Warning,
                wardogs::i18n::text(QStringLiteral("Диагностика")),
                wardogs::i18n::text(QStringLiteral("Запись журнала остановлена. Новые действия не сохраняются. Проверьте свободное место и доступ к папке журналов, затем перезапустите программу.")) +
                QStringLiteral("\n") + QString::fromStdWString(log_path.wstring()),
                QMessageBox::Ok, &window);
            warning->setAttribute(Qt::WA_DeleteOnClose);
            warning->setWindowModality(Qt::NonModal);
            warning->show();
        });
        log_timer.start(1000);
        if (!diagnostic) wardogs::log_info(std::string("taskbar.action success=") +
            (wardogs_ui::install_unlock_jump_list_task() ? "1" : "0"));
        window.show();
        if (!snapshot_path.isEmpty()) {
            QTimer::singleShot(snapshot_delay, &window, [&] {
                const bool success = window.export_snapshot(snapshot_mode, snapshot_path);
                app.exit(success ? 0 : 1);
            });
        } else if (!test_path.isEmpty()) {
            QTimer::singleShot(50, &window, [&] {
                try {
                    const auto receipt = window.run_self_test(argument_value(QStringLiteral("--test-image")),
                        arguments.contains(QStringLiteral("--test-capture-window")),
                        argument_value(QStringLiteral("--capture-fixture-pid")).toUInt());
                    const QFileInfo file(test_path);
                    QDir().mkpath(file.absolutePath());
                    QSaveFile output(file.absoluteFilePath());
                    const auto bytes = QJsonDocument(receipt).toJson(QJsonDocument::Indented);
                    const bool written = output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
                    app.exit(written && receipt.value(QStringLiteral("passed")).toBool() ? 0 : 1);
                } catch (const std::exception& error) {
                    wardogs::log_error("diagnostic.failed error=" + std::string(error.what()));
                    app.exit(1);
                }
            });
        }
        const int result = app.exec();
        window.stop_background_tasks();
        wardogs::log_info("application.exit code=" + std::to_string(result));
        const bool logging_complete = wardogs::flush_session_log();
        wardogs::shutdown_session_log();
        return diagnostic && !logging_complete ? 1 : result;
    } catch (const std::exception& error) {
        QMessageBox::critical(nullptr, wardogs::i18n::text(QStringLiteral("Не удалось запустить")), error_text(error));
        wardogs::shutdown_session_log();
        return 1;
    }
}
