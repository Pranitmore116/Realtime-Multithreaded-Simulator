#include "workload/workload_config.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace opallock {
namespace {

bool set_error(std::string* error_out, std::string message) {
    if (error_out != nullptr) {
        *error_out = std::move(message);
    }
    return false;
}

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

std::string_view strip_yaml_comment(std::string_view line) noexcept {
    bool in_single_quote = false;
    bool in_double_quote = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (ch == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
        } else if (ch == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
        } else if (ch == '#' && !in_single_quote && !in_double_quote) {
            return line.substr(0, i);
        }
    }
    return line;
}

std::string_view unquote(std::string_view text) noexcept {
    text = trim(text);
    if (text.size() >= 2 &&
        ((text.front() == '"' && text.back() == '"') ||
         (text.front() == '\'' && text.back() == '\''))) {
        return text.substr(1, text.size() - 2);
    }
    return text;
}

template <typename UIntT>
std::optional<UIntT> parse_uint(std::string_view text) noexcept {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    UIntT value{};
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

std::optional<double> parse_double(std::string_view text) noexcept {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string buf(text);
    char* end_ptr = nullptr;
    const double val = std::strtod(buf.c_str(), &end_ptr);
    if (end_ptr != buf.c_str() + buf.size() || !std::isfinite(val)) {
        return std::nullopt;
    }
    return val;
}

std::optional<std::vector<std::uint32_t>> parse_inline_u32_list(std::string_view text) {
    text = trim(text);
    if (text.size() < 2 || text.front() != '[' || text.back() != ']') {
        return std::nullopt;
    }
    text = text.substr(1, text.size() - 2);
    std::vector<std::uint32_t> values;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string_view token =
            (comma == std::string_view::npos) ? text.substr(pos) : text.substr(pos, comma - pos);
        const auto parsed = parse_uint<std::uint32_t>(token);
        if (!parsed.has_value()) {
            return std::nullopt;
        }
        values.push_back(*parsed);
        if (comma == std::string_view::npos) {
            break;
        }
        pos = comma + 1;
    }
    return values;
}

bool split_key_value(std::string_view text, std::string_view& key_out, std::string_view& val_out) noexcept {
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) {
        return false;
    }
    key_out = trim(text.substr(0, colon));
    val_out = trim(text.substr(colon + 1));
    return !key_out.empty();
}

enum class TopSection {
    None,
    ThreadCounts,
    LockModes,
    Distributions,
    Workloads,
    WorkloadPhases
};

}  // namespace

bool DistributionConfig::is_valid() const noexcept {
    if (!std::isfinite(zipf_theta)) {
        return false;
    }
    switch (type) {
        case DistributionType::Uniform:
            return zipf_theta >= 0.0 && zipf_theta < 1.0;
        case DistributionType::Zipfian:
            return zipf_theta > 0.0 && zipf_theta < 1.0;
    }
    return false;
}

bool PhaseSegment::is_valid(std::string* error_out) const {
    if (name.empty()) {
        return set_error(error_out, "PhaseSegment name must not be empty");
    }
    if (duration_seconds == 0) {
        return set_error(error_out, "PhaseSegment '" + name + "' duration_seconds must be > 0");
    }
    if (!mix.is_valid()) {
        return set_error(error_out, "PhaseSegment '" + name + "' operation mix must sum to 100%");
    }
    if (!distribution.is_valid()) {
        return set_error(error_out, "PhaseSegment '" + name + "' distribution configuration is invalid");
    }
    return true;
}

bool WorkloadConfig::is_valid(std::string* error_out) const {
    if (name.empty()) {
        return set_error(error_out, "WorkloadConfig name must not be empty");
    }
    if (range_scan_min == 0 || range_scan_min > range_scan_max) {
        return set_error(error_out, "Workload '" + name + "' has invalid range_scan bounds");
    }
    if (!mix.is_valid()) {
        return set_error(
            error_out,
            "Workload '" + name + "' operation mix sums to " + std::to_string(mix.total_pct()) + "%, expected 100%"
        );
    }
    if (preset == WorkloadPreset::DynamicPhaseShift) {
        if (phases.empty()) {
            return set_error(error_out, "Dynamic phase-shift workload '" + name + "' must define at least one phase");
        }
        for (const auto& phase : phases) {
            if (!phase.is_valid(error_out)) {
                return false;
            }
        }
    }
    return true;
}

bool ExperimentConfig::is_valid(std::string* error_out) const {
    if (experiment_name.empty()) {
        return set_error(error_out, "experiment_name must not be empty");
    }
    if (initial_index_keys == 0) {
        return set_error(error_out, "initial_index_keys must be > 0");
    }
    if (key_space_size < initial_index_keys) {
        return set_error(error_out, "key_space_size must be >= initial_index_keys");
    }
    if (warmup_seconds == 0) {
        return set_error(error_out, "warmup_seconds must be > 0");
    }
    if (measurement_seconds == 0) {
        return set_error(error_out, "measurement_seconds must be > 0");
    }
    if (repetitions == 0) {
        return set_error(error_out, "repetitions must be > 0");
    }
    if (range_scan_min == 0 || range_scan_min > range_scan_max) {
        return set_error(error_out, "range_scan_min must be > 0 and <= range_scan_max");
    }
    if (thread_counts.empty()) {
        return set_error(error_out, "thread_counts must not be empty");
    }
    for (const auto t : thread_counts) {
        if (t == 0) {
            return set_error(error_out, "thread_counts entries must all be > 0");
        }
    }
    if (lock_modes.empty()) {
        return set_error(error_out, "lock_modes must not be empty");
    }
    if (distributions.empty()) {
        return set_error(error_out, "distributions must not be empty");
    }
    for (const auto& dist : distributions) {
        if (!dist.is_valid()) {
            return set_error(error_out, "Invalid distribution entry in ExperimentConfig");
        }
    }
    if (workloads.empty()) {
        return set_error(error_out, "workloads must not be empty");
    }
    for (const auto& workload : workloads) {
        if (!workload.is_valid(error_out)) {
            return false;
        }
    }
    return true;
}

WorkloadConfig make_ycsb_a_workload() {
    return WorkloadConfig{
        .name = "ycsb_a",
        .preset = WorkloadPreset::YcsbA,
        .description = "Update-heavy workload (50% GET, 50% UPDATE)",
        .mix = OperationMix{.get_pct = 50, .update_pct = 50, .insert_pct = 0, .range_scan_pct = 0},
        .range_scan_min = 10,
        .range_scan_max = 50,
        .phases = {},
    };
}

WorkloadConfig make_ycsb_b_workload() {
    return WorkloadConfig{
        .name = "ycsb_b",
        .preset = WorkloadPreset::YcsbB,
        .description = "Read-mostly workload (95% GET, 5% UPDATE)",
        .mix = OperationMix{.get_pct = 95, .update_pct = 5, .insert_pct = 0, .range_scan_pct = 0},
        .range_scan_min = 10,
        .range_scan_max = 50,
        .phases = {},
    };
}

WorkloadConfig make_ycsb_e_workload() {
    return WorkloadConfig{
        .name = "ycsb_e",
        .preset = WorkloadPreset::YcsbE,
        .description = "Short range-scan and insert workload (95% RANGE_SCAN [10-50], 5% INSERT)",
        .mix = OperationMix{.get_pct = 0, .update_pct = 0, .insert_pct = 5, .range_scan_pct = 95},
        .range_scan_min = 10,
        .range_scan_max = 50,
        .phases = {},
    };
}

WorkloadConfig make_dynamic_phase_shift_workload() {
    return WorkloadConfig{
        .name = "dynamic_phase_shift",
        .preset = WorkloadPreset::DynamicPhaseShift,
        .description = "Multi-phase workload shifting between read-mostly, update-heavy, and scan/SMO-heavy phases",
        .mix = OperationMix{.get_pct = 48, .update_pct = 18, .insert_pct = 2, .range_scan_pct = 32},
        .range_scan_min = 10,
        .range_scan_max = 50,
        .phases = {
            PhaseSegment{
                .name = "phase_1_read_mostly",
                .preset = WorkloadPreset::YcsbB,
                .distribution = DistributionConfig{.type = DistributionType::Zipfian, .zipf_theta = 0.99},
                .duration_seconds = 2,
                .mix = OperationMix{.get_pct = 95, .update_pct = 5, .insert_pct = 0, .range_scan_pct = 0},
            },
            PhaseSegment{
                .name = "phase_2_update_heavy",
                .preset = WorkloadPreset::YcsbA,
                .distribution = DistributionConfig{.type = DistributionType::Zipfian, .zipf_theta = 0.99},
                .duration_seconds = 2,
                .mix = OperationMix{.get_pct = 50, .update_pct = 50, .insert_pct = 0, .range_scan_pct = 0},
            },
            PhaseSegment{
                .name = "phase_3_scan_insert",
                .preset = WorkloadPreset::YcsbE,
                .distribution = DistributionConfig{.type = DistributionType::Uniform, .zipf_theta = 0.0},
                .duration_seconds = 2,
                .mix = OperationMix{.get_pct = 0, .update_pct = 0, .insert_pct = 5, .range_scan_pct = 95},
            },
        },
    };
}

ConfigLoadResult load_experiment_config_yaml(const std::filesystem::path& yaml_path) {
    ConfigLoadResult result;
    std::ifstream input(yaml_path);
    if (!input.is_open()) {
        result.error_message = "Unable to open configuration file: " + yaml_path.string();
        return result;
    }

    ExperimentConfig cfg;
    cfg.thread_counts.clear();
    cfg.lock_modes.clear();
    cfg.distributions.clear();
    cfg.workloads.clear();

    TopSection section = TopSection::None;
    std::string raw_line;
    std::size_t line_no = 0;

    auto fail = [&](const std::string& msg) -> ConfigLoadResult {
        result.ok = false;
        result.error_message = "YAML parse error at line " + std::to_string(line_no) + ": " + msg;
        return result;
    };

    auto apply_workload_field = [&](WorkloadConfig& wl, std::string_view k, std::string_view v) -> bool {
        if (k == "name") {
            wl.name = std::string(unquote(v));
            return true;
        }
        if (k == "preset") {
            const auto parsed = parse_workload_preset(unquote(v));
            if (!parsed.has_value()) {
                return false;
            }
            wl.preset = *parsed;
            return true;
        }
        if (k == "description") {
            wl.description = std::string(unquote(v));
            return true;
        }
        if (k == "get_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            wl.mix.get_pct = *p;
            return true;
        }
        if (k == "update_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            wl.mix.update_pct = *p;
            return true;
        }
        if (k == "insert_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            wl.mix.insert_pct = *p;
            return true;
        }
        if (k == "range_scan_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            wl.mix.range_scan_pct = *p;
            return true;
        }
        if (k == "range_scan_min") {
            const auto p = parse_uint<std::size_t>(v);
            if (!p.has_value()) return false;
            wl.range_scan_min = *p;
            return true;
        }
        if (k == "range_scan_max") {
            const auto p = parse_uint<std::size_t>(v);
            if (!p.has_value()) return false;
            wl.range_scan_max = *p;
            return true;
        }
        return false;
    };

    auto apply_phase_field = [&](PhaseSegment& ph, std::string_view k, std::string_view v) -> bool {
        if (k == "name") {
            ph.name = std::string(unquote(v));
            return true;
        }
        if (k == "preset") {
            const auto parsed = parse_workload_preset(unquote(v));
            if (!parsed.has_value()) return false;
            ph.preset = *parsed;
            return true;
        }
        if (k == "distribution") {
            const auto parsed = parse_distribution(unquote(v));
            if (!parsed.has_value()) return false;
            ph.distribution.type = *parsed;
            return true;
        }
        if (k == "zipf_theta") {
            const auto p = parse_double(v);
            if (!p.has_value()) return false;
            ph.distribution.zipf_theta = *p;
            return true;
        }
        if (k == "duration_seconds") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            ph.duration_seconds = *p;
            return true;
        }
        if (k == "get_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            ph.mix.get_pct = *p;
            return true;
        }
        if (k == "update_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            ph.mix.update_pct = *p;
            return true;
        }
        if (k == "insert_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            ph.mix.insert_pct = *p;
            return true;
        }
        if (k == "range_scan_pct") {
            const auto p = parse_uint<std::uint32_t>(v);
            if (!p.has_value()) return false;
            ph.mix.range_scan_pct = *p;
            return true;
        }
        return false;
    };

    while (std::getline(input, raw_line)) {
        ++line_no;
        const std::string_view without_comment = strip_yaml_comment(raw_line);
        const std::string_view trimmed = trim(without_comment);
        if (trimmed.empty()) {
            continue;
        }

        std::size_t indent = 0;
        while (indent < without_comment.size() && without_comment[indent] == ' ') {
            ++indent;
        }

        if (indent == 0 && !trimmed.starts_with('-')) {
            section = TopSection::None;
            std::string_view key;
            std::string_view val;
            if (!split_key_value(trimmed, key, val)) {
                return fail("expected 'key: value' at top level");
            }
            if (key == "experiment_name") {
                cfg.experiment_name = std::string(unquote(val));
            } else if (key == "random_seed") {
                const auto p = parse_uint<std::uint64_t>(val);
                if (!p.has_value()) return fail("invalid random_seed");
                cfg.random_seed = *p;
            } else if (key == "initial_index_keys") {
                const auto p = parse_uint<std::size_t>(val);
                if (!p.has_value()) return fail("invalid initial_index_keys");
                cfg.initial_index_keys = *p;
            } else if (key == "key_space_size") {
                const auto p = parse_uint<std::size_t>(val);
                if (!p.has_value()) return fail("invalid key_space_size");
                cfg.key_space_size = *p;
            } else if (key == "warmup_seconds") {
                const auto p = parse_uint<std::uint32_t>(val);
                if (!p.has_value()) return fail("invalid warmup_seconds");
                cfg.warmup_seconds = *p;
            } else if (key == "measurement_seconds") {
                const auto p = parse_uint<std::uint32_t>(val);
                if (!p.has_value()) return fail("invalid measurement_seconds");
                cfg.measurement_seconds = *p;
            } else if (key == "repetitions") {
                const auto p = parse_uint<std::uint32_t>(val);
                if (!p.has_value()) return fail("invalid repetitions");
                cfg.repetitions = *p;
            } else if (key == "range_scan_min") {
                const auto p = parse_uint<std::size_t>(val);
                if (!p.has_value()) return fail("invalid range_scan_min");
                cfg.range_scan_min = *p;
            } else if (key == "range_scan_max") {
                const auto p = parse_uint<std::size_t>(val);
                if (!p.has_value()) return fail("invalid range_scan_max");
                cfg.range_scan_max = *p;
            } else if (key == "thread_counts") {
                if (val.empty()) {
                    section = TopSection::ThreadCounts;
                } else {
                    const auto list = parse_inline_u32_list(val);
                    if (!list.has_value()) return fail("invalid thread_counts inline list");
                    cfg.thread_counts = *list;
                }
            } else if (key == "lock_modes") {
                section = TopSection::LockModes;
            } else if (key == "distributions") {
                section = TopSection::Distributions;
            } else if (key == "workloads") {
                section = TopSection::Workloads;
            } else {
                return fail("unknown top-level key '" + std::string(key) + "'");
            }
            continue;
        }

        if (section == TopSection::ThreadCounts && trimmed.starts_with('-')) {
            const auto p = parse_uint<std::uint32_t>(trimmed.substr(1));
            if (!p.has_value()) return fail("invalid thread count entry");
            cfg.thread_counts.push_back(*p);
            continue;
        }

        if (section == TopSection::LockModes && trimmed.starts_with('-')) {
            const auto mode = parse_lock_mode(unquote(trimmed.substr(1)));
            if (!mode.has_value()) return fail("unknown lock_mode value");
            cfg.lock_modes.push_back(*mode);
            continue;
        }

        if (section == TopSection::Distributions) {
            std::string_view kv = trimmed;
            if (trimmed.starts_with('-')) {
                cfg.distributions.emplace_back();
                kv = trim(trimmed.substr(1));
            }
            if (cfg.distributions.empty()) {
                return fail("expected distribution list item starting with '-'");
            }
            std::string_view key;
            std::string_view val;
            if (!split_key_value(kv, key, val)) {
                return fail("expected 'key: value' inside distributions");
            }
            if (key == "type") {
                const auto d = parse_distribution(unquote(val));
                if (!d.has_value()) return fail("unknown distribution type");
                cfg.distributions.back().type = *d;
            } else if (key == "zipf_theta") {
                const auto theta = parse_double(val);
                if (!theta.has_value()) return fail("invalid zipf_theta");
                cfg.distributions.back().zipf_theta = *theta;
            } else {
                return fail("unknown distribution field '" + std::string(key) + "'");
            }
            continue;
        }

        if (section == TopSection::Workloads || section == TopSection::WorkloadPhases) {
            if (indent <= 2 && trimmed.starts_with('-')) {
                section = TopSection::Workloads;
                WorkloadConfig wl;
                wl.range_scan_min = cfg.range_scan_min;
                wl.range_scan_max = cfg.range_scan_max;
                cfg.workloads.push_back(std::move(wl));
                const std::string_view kv = trim(trimmed.substr(1));
                if (!kv.empty()) {
                    std::string_view key;
                    std::string_view val;
                    if (!split_key_value(kv, key, val) || !apply_workload_field(cfg.workloads.back(), key, val)) {
                        return fail("invalid workload item field");
                    }
                }
                continue;
            }

            if (cfg.workloads.empty()) {
                return fail("expected workload list item starting with '-'");
            }

            if (section == TopSection::Workloads) {
                std::string_view key;
                std::string_view val;
                if (!split_key_value(trimmed, key, val)) {
                    return fail("expected 'key: value' inside workload");
                }
                if (key == "phases" && val.empty()) {
                    section = TopSection::WorkloadPhases;
                } else if (!apply_workload_field(cfg.workloads.back(), key, val)) {
                    return fail("invalid workload field '" + std::string(key) + "'");
                }
                continue;
            }

            // Inside WorkloadPhases
            std::string_view kv = trimmed;
            if (trimmed.starts_with('-')) {
                cfg.workloads.back().phases.emplace_back();
                kv = trim(trimmed.substr(1));
            }
            if (cfg.workloads.back().phases.empty()) {
                return fail("expected phase list item starting with '-'");
            }
            if (!kv.empty()) {
                std::string_view key;
                std::string_view val;
                if (!split_key_value(kv, key, val) ||
                    !apply_phase_field(cfg.workloads.back().phases.back(), key, val)) {
                    return fail("invalid phase field inside workload");
                }
            }
            continue;
        }

        return fail("unexpected indentation or structure");
    }

    std::string validation_error;
    if (!cfg.is_valid(&validation_error)) {
        result.ok = false;
        result.error_message = "Configuration validation failed: " + validation_error;
        return result;
    }

    result.ok = true;
    result.config = std::move(cfg);
    return result;
}

}  // namespace opallock
