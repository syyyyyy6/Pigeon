#include <cstdlib>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <stdexcept>
#include <vector>

#include "benchmark.h"

namespace {

std::size_t parse_size(const char *value, const std::string &name) {
    char *end = nullptr;
    unsigned long long parsed = std::strtoull(value, &end, 10);
    if (end == value || *end != '\0') {
        throw std::runtime_error("invalid numeric value for " + name);
    }
    return static_cast<std::size_t>(parsed);
}

std::vector<std::size_t> parse_size_list(const char *value, const std::string &name) {
    std::vector<std::size_t> result;
    std::stringstream stream(value);
    std::string item;
    while (std::getline(stream, item, ',')) {
        if (item.empty()) {
            throw std::runtime_error("empty item in " + name);
        }
        result.push_back(parse_size(item.c_str(), name));
    }
    if (result.empty()) {
        throw std::runtime_error("empty list for " + name);
    }
    return result;
}

pigeon::PirPayloadMode parse_pir_payload_mode(const char *value) {
    std::string mode(value);
    if (mode == "full-record") {
        return pigeon::PirPayloadMode::FullRecord;
    }
    if (mode == "id") {
        return pigeon::PirPayloadMode::Id;
    }
    if (mode == "metadata") {
        return pigeon::PirPayloadMode::Metadata;
    }
    throw std::runtime_error("invalid --pir-payload-mode: " + mode);
}

} // namespace

int main(int argc, char **argv) {
    pigeon::BenchmarkConfig config;
    pigeon::ExperimentGridConfig grid;
    bool skip_demo = false;
    bool demo_only = false;
    bool sweep_grid = false;
    bool write_single_csv = false;
    bool topk_set = false;
    std::string output_csv;

    try {
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            auto require_value = [&](const std::string &name) -> const char * {
                if (i + 1 >= argc) {
                    throw std::runtime_error("missing value for " + name);
                }
                return argv[++i];
            };

            if (arg == "--records") {
                config.record_count = parse_size(require_value(arg), arg);
            } else if (arg == "--queries") {
                config.query_count = parse_size(require_value(arg), arg);
            } else if (arg == "--clusters") {
                config.cluster_count = parse_size(require_value(arg), arg);
            } else if (arg == "--topk") {
                config.top_k = parse_size(require_value(arg), arg);
                grid.top_k = config.top_k;
                topk_set = true;
            } else if (arg == "--corpus") {
                config.corpus_path = require_value(arg);
                grid.corpus_path = config.corpus_path;
            } else if (arg == "--query-file") {
                config.query_path = require_value(arg);
                grid.query_path = config.query_path;
            } else if (arg == "--dataset-label") {
                config.dataset_label = require_value(arg);
                grid.dataset_label = config.dataset_label;
            } else if (arg == "--max-text-chars") {
                config.max_text_chars = parse_size(require_value(arg), arg);
                grid.max_text_chars = config.max_text_chars;
            } else if (arg == "--skip-recovery") {
                config.run_recovery = false;
                grid.run_recovery = false;
            } else if (arg == "--pir-payload-mode") {
                auto mode = parse_pir_payload_mode(require_value(arg));
                config.pir_payload_mode = mode;
                grid.pir_payload_mode = mode;
            } else if (arg == "--pir-payload-bytes") {
                config.pir_payload_bytes = parse_size(require_value(arg), arg);
                grid.pir_payload_bytes = config.pir_payload_bytes;
            } else if (arg == "--output-csv") {
                output_csv = require_value(arg);
                write_single_csv = true;
                grid.output_csv = output_csv;
            } else if (arg == "--sweep-grid") {
                sweep_grid = true;
                skip_demo = true;
            } else if (arg == "--db-sizes") {
                grid.record_counts = parse_size_list(require_value(arg), arg);
            } else if (arg == "--cluster-grid") {
                grid.cluster_counts = parse_size_list(require_value(arg), arg);
            } else if (arg == "--batch-sizes") {
                grid.batch_sizes = parse_size_list(require_value(arg), arg);
            } else if (arg == "--max-measured-queries") {
                grid.max_measured_queries = parse_size(require_value(arg), arg);
            } else if (arg == "--append-csv") {
                grid.append_csv = true;
            } else if (arg == "--benchmark-only") {
                skip_demo = true;
            } else if (arg == "--demo-only") {
                demo_only = true;
            } else if (arg == "--help") {
                std::cout
                        << "Usage: Pigeon [--records N] [--queries N] [--clusters N] [--topk N]\n"
                        << "              [--corpus PATH] [--query-file PATH] [--dataset-label NAME]\n"
                        << "              [--max-text-chars N] [--skip-recovery]\n"
                        << "              [--pir-payload-mode full-record|id|metadata]\n"
                        << "              [--pir-payload-bytes N] [--output-csv PATH]\n"
                        << "              [--benchmark-only] [--demo-only]\n"
                        << "       Pigeon --sweep-grid --output-csv PATH [--corpus PATH]\n"
                        << "              [--db-sizes A,B,C] [--cluster-grid A,B,C]\n"
                        << "              [--batch-sizes A,B,C] [--max-measured-queries N]\n";
                return 0;
            } else {
                throw std::runtime_error("unknown argument: " + arg);
            }
        }

        if (sweep_grid) {
            if (topk_set) {
                grid.top_k = config.top_k;
            }
            if (grid.output_csv.empty()) {
                grid.output_csv = output_csv;
            }
            pigeon::run_experiment_grid(grid);
            return 0;
        }

        if (!skip_demo) {
            pigeon::run_demo();
        }
        if (demo_only) {
            return 0;
        }
        auto result = pigeon::run_benchmark(config);
        pigeon::print_benchmark_result(config, result);
        if (write_single_csv) {
            pigeon::write_benchmark_csv_row(
                    output_csv,
                    config,
                    result,
                    config.query_count,
                    false,
                    true);
        }
    } catch (const std::exception &ex) {
        std::cerr << "error: " << ex.what() << std::endl;
        return 1;
    }

    return 0;
}
