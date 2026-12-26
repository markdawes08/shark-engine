#include "shark/wayfarer/connected_runtime.hpp"

#include <charconv>
#include <iostream>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace {
using namespace shark;
using namespace shark::wayfarer;

std::optional<std::uint32_t> number(std::string_view text) {
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !value)
        return {};
    return value;
}
} // namespace

int main(int argc, char** argv) {
    std::unordered_map<std::string_view, std::string_view> values;
    bool hidden = false;
    bool validation = false;
    bool ui_focus = false;
    bool test_movement = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view key{argv[i]};
        if (key == "--hidden") {
            if (hidden)
                return 2;
            hidden = true;
        } else if (key == "--validation") {
            if (validation)
                return 2;
            validation = true;
        } else if (key == "--ui-focus") {
            if (ui_focus)
                return 2;
            ui_focus = true;
        } else if (key == "--test-movement") {
            if (test_movement)
                return 2;
            test_movement = true;
        } else {
            if ((key != "--package" && key != "--ca" && key != "--certificate" && key != "--key" &&
                 key != "--dns" && key != "--port" && key != "--account" && key != "--character" &&
                 key != "--duration-ms" && key != "--device") ||
                i + 1 >= argc || values.contains(key))
                return 2;
            values.emplace(key, argv[++i]);
        }
    }
    for (const auto key : {"--package", "--ca", "--certificate", "--key", "--dns", "--port",
                           "--account", "--character"})
        if (!values.contains(key) || values.at(key).empty()) {
            std::cerr << "Required --package --ca --certificate --key --dns --port --account "
                         "--character. Optional --device --duration-ms --validation --hidden "
                         "--ui-focus --test-movement.\n";
            return 2;
        }
    const auto port = number(values.at("--port"));
    const auto account = StableId::parse(values.at("--account"));
    const auto character = StableId::parse(values.at("--character"));
    if (!port || *port > 65535 || !account || !character)
        return 2;
    ConnectedRuntimeOptions options{std::filesystem::path{values.at("--package")},
                                    std::filesystem::path{values.at("--ca")},
                                    std::filesystem::path{values.at("--certificate")},
                                    std::filesystem::path{values.at("--key")},
                                    std::string{values.at("--dns")},
                                    static_cast<std::uint16_t>(*port),
                                    net::AccountId{account.value()},
                                    net::CharacterId{character.value()}};
    if (values.contains("--device"))
        options.adapter_uuid = values.at("--device");
    if (values.contains("--duration-ms")) {
        const auto duration = number(values.at("--duration-ms"));
        if (!duration || *duration > 600000)
            return 2;
        options.duration = std::chrono::milliseconds{*duration};
    }
    options.visible = !hidden;
    options.ui_capture = ui_focus;
    options.test_scripted_movement = test_movement;
    options.validation =
        validation ? client::GraphicsValidation::required : client::GraphicsValidation::off;
    auto result = run_connected_runtime(options);
    if (!result) {
        std::cerr << result.error().message << '\n';
        return 1;
    }
    const auto& report = result.value();
    if (report.movement_failure)
        std::cerr << "Movement input suspended: " << report.movement_failure->message << '\n';
    std::cout << "{\"entered\":" << (report.entered ? "true" : "false")
              << ",\"recovered\":" << (report.recovered ? "true" : "false")
              << ",\"frames\":" << report.frames << ",\"combat_updates\":" << report.combat_updates
              << ",\"initial_confirmed_tick\":" << report.initial_confirmed_tick
              << ",\"confirmed_tick\":" << report.confirmed_tick
              << ",\"movement_commands\":" << report.movement_commands
              << ",\"replication_updates\":" << report.replication_updates
              << ",\"replica_peak\":" << report.replica_peak
              << ",\"replica_draws\":" << report.replica_draws
              << ",\"replica_final\":" << report.replica_final
              << ",\"replica_position_changes\":" << report.replica_position_changes
              << ",\"focus_suppressed_frames\":" << report.focus_suppressed_frames
              << ",\"ui_captured_frames\":" << report.ui_captured_frames
              << ",\"validation_warnings\":" << report.validation_warnings
              << ",\"validation_errors\":" << report.validation_errors
              << ",\"validation_dropped\":" << report.validation_dropped
              << ",\"quest_observed\":" << (report.quest_observed ? "true" : "false")
              << ",\"movement_failed\":" << (report.movement_failure ? "true" : "false")
              << ",\"movement_error_code\":\""
              << (report.movement_failure ? error_code_name(report.movement_failure->code) : "none")
              << "\""
              << "}\n"
              << std::flush;
    if (!std::cout) {
        std::cerr << "Unable to write connected runtime report\n" << std::flush;
        return 1;
    }
    return 0;
}
