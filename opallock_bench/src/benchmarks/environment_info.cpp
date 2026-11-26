#include "benchmarks/environment_info.hpp"

#include <sstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vector>
#elif defined(__linux__)
#include <fstream>
#include <set>
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace opallock::benchmarks {
namespace {

[[nodiscard]] std::string detect_compiler() {
#if defined(__clang__)
    return "Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__) + "." +
           std::to_string(__clang_patchlevel__);
#elif defined(__GNUC__)
    return "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__) + "." +
           std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    return "MSVC " + std::to_string(_MSC_VER);
#else
    return "unknown";
#endif
}

[[nodiscard]] std::string detect_cpp_standard() {
#if defined(_MSVC_LANG)
    const long std_val = _MSVC_LANG;
#else
    const long std_val = __cplusplus;
#endif
    if (std_val >= 202002L) {
        return "C++20 (" + std::to_string(std_val) + ")";
    }
    return std::to_string(std_val);
}

[[nodiscard]] std::string detect_build_type() {
#ifdef OPALLOCK_CMAKE_BUILD_TYPE
    const std::string cfg = OPALLOCK_CMAKE_BUILD_TYPE;
    if (!cfg.empty()) return cfg;
#endif
#ifdef NDEBUG
    return "Release";
#else
    return "Debug";
#endif
}

#ifdef _WIN32
[[nodiscard]] std::string read_win_reg_string(HKEY root, const char* subkey, const char* value_name) {
    HKEY key = nullptr;
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return "";
    }
    char buf[512]{};
    DWORD buf_size = sizeof(buf);
    DWORD type = 0;
    const LONG rc = RegQueryValueExA(key, value_name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &buf_size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || buf_size == 0) {
        return "";
    }
    std::string s(buf);
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    return s;
}
#endif

}  // namespace

std::string EnvironmentMetadata::physical_cores_str() const {
    return physical_cores > 0 ? std::to_string(physical_cores) : "unknown";
}

std::string EnvironmentMetadata::logical_cores_str() const {
    return logical_cores > 0 ? std::to_string(logical_cores) : "unknown";
}

std::string EnvironmentMetadata::total_ram_mib_str() const {
    return total_ram_mib > 0 ? std::to_string(total_ram_mib) : "unknown";
}

EnvironmentMetadata collect_environment_metadata() {
    EnvironmentMetadata meta{};
    meta.compiler = detect_compiler();
    meta.cpp_standard = detect_cpp_standard();
    meta.build_type = detect_build_type();
    meta.cpu_affinity = "not_pinned";

#ifdef OPALLOCK_OPT_FLAGS_STR
    if (std::string(OPALLOCK_OPT_FLAGS_STR).size() > 0) {
        meta.optimization_flags = OPALLOCK_OPT_FLAGS_STR;
    }
#endif
#ifdef OPALLOCK_GIT_COMMIT_STR
    if (std::string(OPALLOCK_GIT_COMMIT_STR).size() > 0) {
        meta.git_commit = OPALLOCK_GIT_COMMIT_STR;
    }
#endif

#ifdef _WIN32
    SYSTEM_INFO sys_info{};
    GetSystemInfo(&sys_info);
    meta.logical_cores = static_cast<std::uint32_t>(sys_info.dwNumberOfProcessors);

    DWORD len = 0;
    (void)GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && len > 0) {
        std::vector<unsigned char> buffer(len);
        if (GetLogicalProcessorInformationEx(
                RelationProcessorCore,
                reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
                &len)) {
            std::uint32_t phys = 0;
            DWORD offset = 0;
            while (offset < len) {
                const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                    buffer.data() + offset
                );
                if (info->Relationship == RelationProcessorCore) {
                    ++phys;
                }
                if (info->Size == 0) break;
                offset += info->Size;
            }
            meta.physical_cores = phys;
        }
    }

    MEMORYSTATUSEX mem_status{};
    mem_status.dwLength = sizeof(mem_status);
    if (GlobalMemoryStatusEx(&mem_status)) {
        meta.total_ram_mib = static_cast<std::uint64_t>(mem_status.ullTotalPhys / (1024ULL * 1024ULL));
    }

    const std::string cpu_name = read_win_reg_string(
        HKEY_LOCAL_MACHINE,
        "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        "ProcessorNameString"
    );
    if (!cpu_name.empty()) {
        meta.cpu_model = cpu_name;
    }

    const std::string prod = read_win_reg_string(
        HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
        "ProductName"
    );
    const std::string build = read_win_reg_string(
        HKEY_LOCAL_MACHINE,
        "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
        "CurrentBuildNumber"
    );
    std::string arch = "unknown";
    if (sys_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64) {
        arch = "x86_64";
    } else if (sys_info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) {
        arch = "arm64";
    }
    if (!prod.empty() || !build.empty()) {
        meta.os_kernel = (prod.empty() ? "Windows" : prod) +
                         (build.empty() ? "" : " build " + build) +
                         " (" + arch + ")";
    } else {
        meta.os_kernel = "Windows (" + arch + ")";
    }

#elif defined(__linux__)
    const long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    if (nprocs > 0) {
        meta.logical_cores = static_cast<std::uint32_t>(nprocs);
    }

    struct utsname uts {};
    if (uname(&uts) == 0) {
        meta.os_kernel = std::string(uts.sysname) + " " + uts.release + " (" + uts.machine + ")";
    }

    {
        std::ifstream cpuinfo("/proc/cpuinfo");
        std::string line;
        std::string cur_phys_id;
        std::string cur_core_id;
        std::set<std::pair<std::string, std::string>> unique_cores;
        while (std::getline(cpuinfo, line)) {
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string k = line.substr(0, colon);
            std::string v = line.substr(colon + 1);
            while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            if (k == "model name" && meta.cpu_model == "unknown" && !v.empty()) {
                meta.cpu_model = v;
            } else if (k == "physical id") {
                cur_phys_id = v;
            } else if (k == "core id") {
                cur_core_id = v;
                if (!cur_phys_id.empty()) {
                    unique_cores.emplace(cur_phys_id, cur_core_id);
                }
            }
        }
        if (!unique_cores.empty()) {
            meta.physical_cores = static_cast<std::uint32_t>(unique_cores.size());
        }
    }

    {
        std::ifstream meminfo("/proc/meminfo");
        std::string key;
        std::uint64_t kb = 0;
        std::string unit;
        while (meminfo >> key >> kb >> unit) {
            if (key == "MemTotal:") {
                meta.total_ram_mib = kb / 1024ULL;
                break;
            }
        }
    }

    {
        std::ifstream gov("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
        std::string g;
        if (std::getline(gov, g) && !g.empty()) {
            meta.frequency_scaling = g;
        }
    }
#endif

    return meta;
}

}  // namespace opallock::benchmarks
