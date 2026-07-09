#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "models.h"

namespace pigeon {

struct BenchmarkConfig {
    std::size_t record_count = 1000;
    std::size_t query_count = 100;
    std::size_t cluster_count = 16;
    std::size_t top_k = 4;
    std::string corpus_path;
    std::string query_path;
    std::string dataset_label = "synthetic";
    std::size_t max_text_chars = 2048;
    bool run_recovery = true;
    PirPayloadMode pir_payload_mode = PirPayloadMode::FullRecord;
    std::size_t pir_payload_bytes = 128;
};

struct BenchmarkResult {
    double registration_ms = 0.0;
    double upload_ms = 0.0;
    double retrieval_ms = 0.0;
    double recovery_ms = 0.0;
    double total_ms = 0.0;
    ProtocolPhaseTimings phase_timings;
    double avg_descriptors = 0.0;
    double avg_candidates = 0.0;
    double query_comm_kb = 0.0;
    double response_comm_kb = 0.0;
    double qps = 0.0;
    std::size_t uploaded_records = 0;
    std::size_t recovered_records = 0;
    std::size_t storage_bytes = 0;
    std::size_t pir_payload_bytes = 0;
    std::string recovered_id;
    std::string recovered_plaintext;
};

struct ExperimentGridConfig {
    std::vector<std::size_t> record_counts = {1000, 16000, 36000, 100000};
    std::vector<std::size_t> cluster_counts = {256, 512, 1024};
    std::vector<std::size_t> batch_sizes = {500, 1000, 2000, 5000};
    std::size_t top_k = 1;
    std::size_t max_measured_queries = 1000;
    std::string corpus_path;
    std::string query_path;
    std::string dataset_label = "synthetic";
    std::string output_csv;
    std::size_t max_text_chars = 2048;
    bool run_recovery = false;
    bool append_csv = false;
    PirPayloadMode pir_payload_mode = PirPayloadMode::Metadata;
    std::size_t pir_payload_bytes = 128;
};

std::vector<DemoItem> make_demo_items();
std::vector<DemoItem> make_synthetic_items(std::size_t count);
std::vector<std::string> make_synthetic_queries(std::size_t count);
std::vector<DemoItem> load_text_items(const std::string &path,
                                      std::size_t count,
                                      std::size_t max_text_chars = 2048);
std::vector<std::string> load_text_queries(const std::string &path,
                                           std::size_t count,
                                           std::size_t max_text_chars = 2048);

void run_demo();
BenchmarkResult run_benchmark(const BenchmarkConfig &config);
void print_benchmark_result(const BenchmarkConfig &config, const BenchmarkResult &result);
void write_benchmark_csv_row(const std::string &path,
                             const BenchmarkConfig &config,
                             const BenchmarkResult &result,
                             std::size_t target_batch_size,
                             bool projected,
                             bool append);
void run_experiment_grid(const ExperimentGridConfig &grid);

} // namespace pigeon
