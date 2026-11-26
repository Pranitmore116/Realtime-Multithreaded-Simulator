#include "metrics/benchmark_metrics.hpp"

#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace opallock {

std::string benchmark_csv_header() {
    return "experiment_name,workload_name,lock_mode,lock_provenance,distribution,zipf_theta,"
           "thread_count,repetition_index,total_operations,elapsed_seconds,"
           "throughput_ops_per_sec,latency_samples,mean_ns,p50_ns,p95_ns,p99_ns,max_ns,"
           "optimistic_retries,batched_updates,batch_flushes,smo_operations,"
           "exclusive_acquisitions,shared_acquisitions,valid_measurement";
}

std::string format_benchmark_csv_row(const BenchmarkResult& result) {
    if (!result.valid_measurement) {
        throw std::logic_error(
            "Refusing to serialize unmeasured BenchmarkResult (valid_measurement == false)"
        );
    }

    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(4)
        << result.experiment_name << ','
        << result.workload_name << ','
        << to_string(result.lock_mode) << ','
        << to_string(result.lock_provenance) << ','
        << to_string(result.distribution) << ','
        << result.zipf_theta << ','
        << result.thread_count << ','
        << result.repetition_index << ','
        << result.total_operations << ','
        << result.elapsed_seconds << ','
        << result.throughput_ops_per_sec << ','
        << result.latency.sample_count << ','
        << result.latency.mean_ns << ','
        << result.latency.p50_ns << ','
        << result.latency.p95_ns << ','
        << result.latency.p99_ns << ','
        << result.latency.max_ns << ','
        << result.contention.optimistic_retries << ','
        << result.contention.batched_updates << ','
        << result.contention.batch_flushes << ','
        << result.contention.smo_operations << ','
        << result.contention.exclusive_acquisitions << ','
        << result.contention.shared_acquisitions << ','
        << (result.valid_measurement ? 1 : 0);
    return oss.str();
}

}  // namespace opallock
