#pragma once

#include <cstdint>
#include <string>

namespace opallock::benchmarks {

/// Hardware, OS, compiler, and build metadata collected at runtime/configure time.
/// Unrecoverable fields are recorded as "unknown" rather than fabricated.
struct EnvironmentMetadata {
    std::string cpu_model{"unknown"};
    std::uint32_t physical_cores{0};
    std::uint32_t logical_cores{0};
    std::uint64_t total_ram_mib{0};
    std::string os_kernel{"unknown"};
    std::string compiler{"unknown"};
    std::string cpp_standard{"unknown"};
    std::string build_type{"unknown"};
    std::string optimization_flags{"unknown"};
    std::string executable_version{"0.4.0"};
    std::string git_commit{"unknown"};
    std::string cpu_affinity{"not_pinned"};
    std::string frequency_scaling{"unknown"};

    [[nodiscard]] std::string physical_cores_str() const;
    [[nodiscard]] std::string logical_cores_str() const;
    [[nodiscard]] std::string total_ram_mib_str() const;
};

[[nodiscard]] EnvironmentMetadata collect_environment_metadata();

}  // namespace opallock::benchmarks
