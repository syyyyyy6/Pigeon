#include "benchmark.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "bulletin_board.h"
#include "retriever.h"
#include "sender.h"
#include "service_provider.h"
#include "toy_crypto.h"

namespace pigeon {

namespace {

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

void add_phase_timings(ProtocolPhaseTimings &target, const ProtocolPhaseTimings &sample) {
    target.routing_ms += sample.routing_ms;
    target.local_ranking_ms += sample.local_ranking_ms;
    target.bpir_query_generation_ms += sample.bpir_query_generation_ms;
    target.bb_answer_ms += sample.bb_answer_ms;
    target.client_decode_ms += sample.client_decode_ms;
    target.oprf_ms += sample.oprf_ms;
    target.decrypt_ms += sample.decrypt_ms;
}

std::string padded_id(const std::string &prefix, std::size_t index) {
    std::ostringstream out;
    out << prefix << "-" << std::setw(6) << std::setfill('0') << index;
    return out.str();
}

std::string trim_copy(const std::string &value) {
    std::size_t first = 0;
    while (first < value.size() && std::isspace(static_cast<unsigned char>(value[first]))) {
        ++first;
    }
    std::size_t last = value.size();
    while (last > first && std::isspace(static_cast<unsigned char>(value[last - 1]))) {
        --last;
    }
    return value.substr(first, last - first);
}

std::string collapse_whitespace(const std::string &value) {
    std::string out;
    out.reserve(value.size());
    bool in_space = false;
    for (char ch: value) {
        if (std::isspace(static_cast<unsigned char>(ch))) {
            if (!in_space) {
                out.push_back(' ');
                in_space = true;
            }
        } else {
            out.push_back(ch);
            in_space = false;
        }
    }
    return trim_copy(out);
}

std::string truncate_text(const std::string &value, std::size_t max_text_chars) {
    if (max_text_chars == 0) {
        return value;
    }

    std::size_t byte_pos = 0;
    std::size_t chars = 0;
    while (byte_pos < value.size() && chars < max_text_chars) {
        unsigned char ch = static_cast<unsigned char>(value[byte_pos]);
        std::size_t width = 1;
        if ((ch & 0x80U) == 0) {
            width = 1;
        } else if ((ch & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((ch & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((ch & 0xF8U) == 0xF0U) {
            width = 4;
        }
        if (byte_pos + width > value.size()) {
            break;
        }
        byte_pos += width;
        ++chars;
    }
    if (byte_pos >= value.size()) {
        return value;
    }
    return value.substr(0, byte_pos);
}

std::string json_unescape(const std::string &value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        char ch = value[i];
        if (ch != '\\' || i + 1 >= value.size()) {
            out.push_back(ch);
            continue;
        }
        char escaped = value[++i];
        switch (escaped) {
            case '"':
            case '\\':
            case '/':
                out.push_back(escaped);
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u':
                // Keep non-ASCII escapes readable enough for experiments without
                // pulling in a JSON dependency.
                if (i + 4 < value.size()) {
                    i += 4;
                }
                out.push_back(' ');
                break;
            default:
                out.push_back(escaped);
                break;
        }
    }
    return out;
}

std::string extract_json_string_field(const std::string &line, const std::string &field) {
    std::string key = "\"" + field + "\"";
    std::size_t key_pos = line.find(key);
    if (key_pos == std::string::npos) {
        return {};
    }
    std::size_t colon = line.find(':', key_pos + key.size());
    if (colon == std::string::npos) {
        return {};
    }
    std::size_t quote = line.find('"', colon + 1);
    if (quote == std::string::npos) {
        return {};
    }

    std::string raw;
    bool escaping = false;
    for (std::size_t i = quote + 1; i < line.size(); ++i) {
        char ch = line[i];
        if (!escaping && ch == '"') {
            return json_unescape(raw);
        }
        raw.push_back(ch);
        escaping = (!escaping && ch == '\\');
        if (ch != '\\') {
            escaping = false;
        }
    }
    return {};
}

std::string line_to_text(const std::string &line) {
    std::string trimmed = trim_copy(line);
    if (trimmed.empty()) {
        return {};
    }
    if (trimmed.front() == '{') {
        auto text = extract_json_string_field(trimmed, "text");
        if (!text.empty()) {
            return text;
        }
    }
    std::size_t tab = trimmed.find('\t');
    if (tab != std::string::npos && tab + 1 < trimmed.size()) {
        return trimmed.substr(tab + 1);
    }
    return trimmed;
}

std::string csv_escape(const std::string &value) {
    bool needs_quotes = value.find_first_of(",\"\r\n") != std::string::npos;
    if (!needs_quotes) {
        return value;
    }
    std::string out = "\"";
    for (char ch: value) {
        if (ch == '"') {
            out += "\"\"";
        } else {
            out.push_back(ch);
        }
    }
    out.push_back('"');
    return out;
}

bool file_exists_and_nonempty(const std::string &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    return in && in.tellg() > 0;
}

bool env_is_empty(const char *name) {
    const char *value = std::getenv(name);
    return value == nullptr || *value == '\0';
}

void set_env_var(const std::string &name, const std::string &value) {
#ifdef _WIN32
    _putenv_s(name.c_str(), value.c_str());
#else
    setenv(name.c_str(), value.c_str(), 1);
#endif
}

std::string default_embedding_path_for_corpus(const std::string &corpus_path) {
    std::size_t slash = corpus_path.find_last_of("/\\");
    std::size_t dot = corpus_path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return corpus_path + ".emb.txt";
    }
    return corpus_path.substr(0, dot) + ".emb.txt";
}

void configure_precomputed_embeddings_from_corpus(const BenchmarkConfig &config) {
    if (config.corpus_path.empty() || !env_is_empty("PIGEON_PRECOMPUTED_EMBEDDINGS_PATH")) {
        return;
    }

    std::string candidate = default_embedding_path_for_corpus(config.corpus_path);
    if (file_exists_and_nonempty(candidate)) {
        set_env_var("PIGEON_PRECOMPUTED_EMBEDDINGS_PATH", candidate);
        std::cout << "[Embedding] using precomputed embeddings: " << candidate << std::endl;
    } else {
        std::cout << "[Embedding] no precomputed embeddings configured; expected "
                  << candidate << " or set PIGEON_PRECOMPUTED_EMBEDDINGS_PATH" << std::endl;
    }
}

} // namespace

std::vector<DemoItem> make_demo_items() {
    return {
            {
                    "msg-001",
                    "privacy preserving video retrieval pir embeddings encrypted cloud",
                    "Message 001: a private video retrieval note about PIR and semantic embeddings."
            },
            {
                    "msg-002",
                    "recipe cooking pasta tomato kitchen tutorial",
                    "Message 002: a pasta recipe with tomato sauce."
            },
            {
                    "msg-003",
                    "medical imaging privacy encrypted diagnosis retrieval",
                    "Message 003: encrypted medical imaging retrieval notes."
            },
            {
                    "msg-004",
                    "football match highlights sports video archive",
                    "Message 004: sports highlights from a football match."
            },
    };
}

std::vector<DemoItem> make_synthetic_items(std::size_t count) {
    const std::vector<std::string> topics = {
            "privacy preserving retrieval pir semantic embedding encrypted content",
            "anonymous payment token sender password release access control",
            "medical imaging diagnosis encrypted search privacy",
            "course material lecture notes cloud marketplace",
            "sports video archive highlight retrieval",
            "recipe cooking tomato pasta kitchen tutorial",
            "legal document private search compliance archive",
            "research paper vector database nearest neighbor"
    };

    std::vector<DemoItem> items;
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto &topic = topics[i % topics.size()];
        std::ostringstream metadata;
        metadata << topic << " item " << i << " cluster-key " << (i % 17);
        std::ostringstream plaintext;
        plaintext << "Synthetic content " << i << ": " << topic << ".";
        items.push_back(DemoItem{padded_id("msg", i), metadata.str(), plaintext.str()});
    }
    return items;
}

std::vector<std::string> make_synthetic_queries(std::size_t count) {
    const std::vector<std::string> seeds = {
            "private video retrieval with pir",
            "sender password release anonymous payment",
            "encrypted medical imaging retrieval",
            "course notes semantic search",
            "sports video archive",
            "cooking pasta recipe",
            "private legal document search",
            "nearest neighbor vector database"
    };
    std::vector<std::string> queries;
    queries.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        queries.push_back(seeds[i % seeds.size()]);
    }
    return queries;
}

std::vector<DemoItem> load_text_items(const std::string &path,
                                      std::size_t count,
                                      std::size_t max_text_chars) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("failed to open corpus file: " + path);
    }

    std::vector<DemoItem> items;
    items.reserve(count);
    std::string line;
    while (items.size() < count && std::getline(in, line)) {
        std::string text = truncate_text(collapse_whitespace(line_to_text(line)), max_text_chars);
        if (text.empty()) {
            continue;
        }
        std::size_t index = items.size();
        items.push_back(DemoItem{padded_id("doc", index), text, text});
    }
    if (items.size() < count) {
        throw std::runtime_error("corpus file only provided " + std::to_string(items.size()) +
                                 " usable records; requested " + std::to_string(count));
    }
    return items;
}

std::vector<std::string> load_text_queries(const std::string &path,
                                           std::size_t count,
                                           std::size_t max_text_chars) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("failed to open query file: " + path);
    }

    std::vector<std::string> queries;
    queries.reserve(count);
    std::string line;
    while (queries.size() < count && std::getline(in, line)) {
        std::string text = truncate_text(collapse_whitespace(line_to_text(line)), max_text_chars);
        if (!text.empty()) {
            queries.push_back(text);
        }
    }
    if (queries.size() < count) {
        throw std::runtime_error("query file only provided " + std::to_string(queries.size()) +
                                 " usable queries; requested " + std::to_string(count));
    }
    return queries;
}

void run_demo() {
    auto demo_items = make_demo_items();

    std::cout << "== Pigeon C++ Chapter 4 prototype ==" << std::endl;
    ServiceProvider sp;
    BulletinBoard bb(3, Params::embedding_dimension);
    Sender sender("sender-sun", sp, bb);
    Retriever retriever("retriever-yang", sp, bb);
    retriever.RegisterSender(sender);
    std::cout << "embedding backend: " << bb.embedding_model().backend_name()
              << " (dim=" << bb.embedding_model().dimension() << ")" << std::endl;

    std::cout << "\n[1] Registration" << std::endl;
    sender.Registration(demo_items.size());
    retriever.Registration(1);
    std::cout << "sender admission tokens: " << sender.wallet_size() << std::endl;
    std::cout << "retriever admission tokens: " << retriever.wallet_size() << std::endl;

    std::cout << "\n[2] Upload + ClusterInsert" << std::endl;
    for (const auto &item: demo_items) {
        auto result = sender.Upload(item.id, item.metadata, item.plaintext);
        std::cout << "uploaded " << item.id;
        if (result.cid_i == kInvalidIndex) {
            std::cout << " -> pending initial index rebuild";
        } else {
            std::cout << " -> cluster " << result.cid_i << ", ell " << result.ell_i;
        }
        std::cout << ", C_i=" << result.rec_i.C_i.short_hex()
                  << ", W_i=" << result.rec_i.W_i.short_hex()
                  << ", nu=" << result.rec_i.nu_i
                  << std::endl;
    }
    bb.Recluster();

    std::cout << "\n[3] Retrieval + BPIRFetch" << std::endl;
    std::string query = "private video retrieval with pir";
    auto retrieval = retriever.Retrieve(query, 2);
    std::cout << "query: '" << query << "'" << std::endl;
    std::cout << "selected cluster: " << retrieval.selected_cluster << std::endl;
    std::cout << "light descriptors returned:";
    for (const auto &descriptor: retrieval.descriptors) {
        std::cout << " " << descriptor.id_i;
    }
    std::cout << std::endl;
    std::cout << "candidate id set I:";
    for (const auto &id: retrieval.I) {
        std::cout << " " << id;
    }
    std::cout << std::endl;
    std::cout << "BPIR candidates:";
    for (const auto &candidate: retrieval.cand) {
        std::cout << " " << candidate.id_i;
    }
    std::cout << std::endl;

    std::cout << "\n[4] AnonymousPay(Sender) + PasswordRecovery" << std::endl;
    auto recovered = retriever.PasswordRecovery(retrieval.cand.front());
    std::cout << "paid receipt: " << recovered.receipt.receipt_id << std::endl;
    std::cout << "recovered id: " << recovered.candidate.id_i << std::endl;
    std::cout << "plaintext: " << crypto::string_from_bytes(recovered.plaintext) << std::endl;
}

BenchmarkResult run_benchmark(const BenchmarkConfig &config) {
    if (config.run_recovery && config.pir_payload_mode != PirPayloadMode::FullRecord) {
        throw std::runtime_error("password recovery requires --pir-payload-mode full-record");
    }

    configure_precomputed_embeddings_from_corpus(config);

    auto items = config.corpus_path.empty()
                 ? make_synthetic_items(config.record_count)
                 : load_text_items(config.corpus_path, config.record_count, config.max_text_chars);
    auto queries = config.query_path.empty()
                   ? (config.corpus_path.empty()
                      ? make_synthetic_queries(config.query_count)
                      : load_text_queries(config.corpus_path, config.query_count, config.max_text_chars))
                   : load_text_queries(config.query_path, config.query_count, config.max_text_chars);

    BenchmarkResult result;
    auto total_start = Clock::now();

    ServiceProvider sp;
    BulletinBoard bb(config.cluster_count, Params::embedding_dimension);
    Sender sender("sender-benchmark", sp, bb);
    Retriever retriever("retriever-benchmark", sp, bb);
    retriever.RegisterSender(sender);

    auto start = Clock::now();
    sender.Registration(items.size());
    retriever.Registration(config.pir_payload_mode == PirPayloadMode::FullRecord ? queries.size() : 1);
    result.registration_ms = elapsed_ms(start, Clock::now());

    start = Clock::now();
    for (const auto &item: items) {
        sender.Upload(item.id, item.metadata, item.plaintext);
    }
    bb.Recluster();
    result.upload_ms = elapsed_ms(start, Clock::now());

    start = Clock::now();
    std::size_t descriptor_total = 0;
    std::size_t candidate_total = 0;
    std::size_t query_comm_bytes = 0;
    std::size_t response_comm_bytes = 0;
    std::vector<StoredRecord> selected_targets;
    selected_targets.reserve(queries.size());
    query_comm_bytes = queries.size() * Params::embedding_dimension * sizeof(double);
    if (config.pir_payload_mode == PirPayloadMode::FullRecord) {
        for (const auto &query: queries) {
            auto retrieval = retriever.Retrieve(query, config.top_k);
            add_phase_timings(result.phase_timings, retrieval.phase_timings);
            descriptor_total += retrieval.descriptors.size();
            candidate_total += retrieval.cand.size();
            response_comm_bytes += retrieval.descriptors.size() *
                                   (sizeof(double) * Params::embedding_dimension + 2 * sizeof(std::size_t));
            for (const auto &candidate: retrieval.cand) {
                response_comm_bytes += candidate.serialized_size();
            }
            if (!retrieval.cand.empty()) {
                selected_targets.push_back(retrieval.cand.front());
            }
        }
    } else {
        auto retrieval = retriever.RetrievePayloadBatch(
                queries,
                config.top_k,
                config.pir_payload_mode,
                config.pir_payload_bytes);
        add_phase_timings(result.phase_timings, retrieval.phase_timings);
        descriptor_total += retrieval.descriptor_count;
        candidate_total += retrieval.payloads.size();
        response_comm_bytes += retrieval.descriptor_count *
                               (sizeof(double) * Params::embedding_dimension + 2 * sizeof(std::size_t));
        for (const auto &payload: retrieval.payloads) {
            response_comm_bytes += payload.serialized_size();
        }
    }
    result.retrieval_ms = elapsed_ms(start, Clock::now());

    if (config.run_recovery) {
        start = Clock::now();
        for (const auto &target: selected_targets) {
            auto recovered = retriever.PasswordRecovery(target);
            add_phase_timings(result.phase_timings, recovered.phase_timings);
            ++result.recovered_records;
            result.recovered_id = recovered.candidate.id_i;
            result.recovered_plaintext = crypto::string_from_bytes(recovered.plaintext);
        }
        result.recovery_ms = elapsed_ms(start, Clock::now());
    } else {
        result.recovery_ms = 0.0;
    }

    result.total_ms = elapsed_ms(total_start, Clock::now());
    result.uploaded_records = bb.record_count();
    result.storage_bytes = bb.storage_bytes();
    result.pir_payload_bytes = config.pir_payload_mode == PirPayloadMode::FullRecord
                               ? 0
                               : config.pir_payload_bytes;
    result.avg_descriptors = queries.empty() ? 0.0 : static_cast<double>(descriptor_total) / queries.size();
    result.avg_candidates = queries.empty() ? 0.0 : static_cast<double>(candidate_total) / queries.size();
    result.query_comm_kb = static_cast<double>(query_comm_bytes) / 1024.0;
    result.response_comm_kb = static_cast<double>(response_comm_bytes) / 1024.0;
    result.qps = result.retrieval_ms == 0.0 ? 0.0 : static_cast<double>(queries.size()) / (result.retrieval_ms / 1000.0);
    return result;
}

void print_benchmark_result(const BenchmarkConfig &config, const BenchmarkResult &result) {
    std::cout << "\n******************************************" << std::endl;
    std::cout << "Results for: records = " << config.record_count
              << ", queries = " << config.query_count
              << ", clusters = " << config.cluster_count
              << ", top_k = " << config.top_k
              << ", pir_payload_mode = " << pir_payload_mode_name(config.pir_payload_mode)
              << ", pir_payload_bytes = " << result.pir_payload_bytes
              << "." << std::endl;
    std::cout << std::fixed << std::setprecision(3);
    std::cout << "Registration time: " << result.registration_ms << " ms." << std::endl;
    std::cout << "Upload time: " << result.upload_ms << " ms." << std::endl;
    std::cout << "Retrieval time: " << result.retrieval_ms << " ms." << std::endl;
    std::cout << "Recovery time: " << result.recovery_ms << " ms." << std::endl;
    std::cout << "Routing phase time: " << result.phase_timings.routing_ms << " ms." << std::endl;
    std::cout << "Local ranking phase time: " << result.phase_timings.local_ranking_ms << " ms." << std::endl;
    std::cout << "BPIR query generation phase time: " << result.phase_timings.bpir_query_generation_ms << " ms." << std::endl;
    std::cout << "BB answer phase time: " << result.phase_timings.bb_answer_ms << " ms." << std::endl;
    std::cout << "Client decode phase time: " << result.phase_timings.client_decode_ms << " ms." << std::endl;
    std::cout << "OPRF phase time: " << result.phase_timings.oprf_ms << " ms." << std::endl;
    std::cout << "Decrypt phase time: " << result.phase_timings.decrypt_ms << " ms." << std::endl;
    std::cout << "End-to-end time: " << result.total_ms << " ms." << std::endl;
    std::cout << "Average descriptors/query: " << result.avg_descriptors << "." << std::endl;
    std::cout << "Average candidates/query: " << result.avg_candidates << "." << std::endl;
    std::cout << "Query communication: " << result.query_comm_kb << " KB." << std::endl;
    std::cout << "Response communication: " << result.response_comm_kb << " KB." << std::endl;
    std::cout << "Stored encrypted bytes: " << result.storage_bytes << "." << std::endl;
    std::cout << "QPS: " << result.qps << "." << std::endl;
    std::cout << "Recovered records: " << result.recovered_records << "." << std::endl;
    std::cout << "Last recovered target: " << result.recovered_id << "." << std::endl;
    std::cout << "******************************************" << std::endl;
}

void write_benchmark_csv_row(const std::string &path,
                             const BenchmarkConfig &config,
                             const BenchmarkResult &result,
                             std::size_t target_batch_size,
                             bool projected,
                             bool append) {
    bool write_header = !append || !file_exists_and_nonempty(path);
    std::ofstream out(path, append ? std::ios::app : std::ios::trunc);
    if (!out) {
        throw std::runtime_error("failed to open benchmark CSV: " + path);
    }

    if (write_header) {
        out << "dataset,corpus_path,query_path,records,clusters,target_batch,measured_queries,"
               "top_k,pir_payload_mode,pir_payload_bytes,embedding_dim,projected,"
               "registration_ms,upload_ms,retrieval_ms,recovery_ms,"
               "routing_ms,local_ranking_ms,bpir_query_generation_ms,bb_answer_ms,"
               "client_decode_ms,oprf_ms,decrypt_ms,"
               "total_ms,qps,kqps,query_comm_mb,response_comm_mb,total_comm_mb,comm_mb_per_query,"
               "avg_descriptors,avg_candidates,storage_mb,recovered_records,last_recovered_id\n";
    }

    double query_comm_mb = result.query_comm_kb / 1024.0;
    double response_comm_mb = result.response_comm_kb / 1024.0;
    double total_comm_mb = query_comm_mb + response_comm_mb;
    double comm_mb_per_query = config.query_count == 0 ? 0.0 : total_comm_mb / static_cast<double>(config.query_count);

    out << csv_escape(config.dataset_label) << ','
        << csv_escape(config.corpus_path) << ','
        << csv_escape(config.query_path) << ','
        << config.record_count << ','
        << config.cluster_count << ','
        << target_batch_size << ','
        << config.query_count << ','
        << config.top_k << ','
        << csv_escape(pir_payload_mode_name(config.pir_payload_mode)) << ','
        << result.pir_payload_bytes << ','
        << Params::embedding_dimension << ','
        << (projected ? "true" : "false") << ','
        << std::fixed << std::setprecision(6)
        << result.registration_ms << ','
        << result.upload_ms << ','
        << result.retrieval_ms << ','
        << result.recovery_ms << ','
        << result.phase_timings.routing_ms << ','
        << result.phase_timings.local_ranking_ms << ','
        << result.phase_timings.bpir_query_generation_ms << ','
        << result.phase_timings.bb_answer_ms << ','
        << result.phase_timings.client_decode_ms << ','
        << result.phase_timings.oprf_ms << ','
        << result.phase_timings.decrypt_ms << ','
        << result.total_ms << ','
        << result.qps << ','
        << result.qps / 1000.0 << ','
        << query_comm_mb << ','
        << response_comm_mb << ','
        << total_comm_mb << ','
        << comm_mb_per_query << ','
        << result.avg_descriptors << ','
        << result.avg_candidates << ','
        << static_cast<double>(result.storage_bytes) / (1024.0 * 1024.0) << ','
        << result.recovered_records << ','
        << csv_escape(result.recovered_id)
        << '\n';
    out.flush();
}

void run_experiment_grid(const ExperimentGridConfig &grid) {
    if (grid.output_csv.empty()) {
        throw std::runtime_error("--output-csv is required with --sweep-grid");
    }

    bool append = grid.append_csv;
    for (std::size_t records: grid.record_counts) {
        for (std::size_t clusters: grid.cluster_counts) {
            for (std::size_t batch_size: grid.batch_sizes) {
                BenchmarkConfig config;
                config.record_count = records;
                config.cluster_count = clusters;
                config.query_count = grid.max_measured_queries == 0
                                     ? batch_size
                                     : std::min(batch_size, grid.max_measured_queries);
                config.top_k = grid.top_k;
                config.corpus_path = grid.corpus_path;
                config.query_path = grid.query_path;
                config.dataset_label = grid.dataset_label;
                config.max_text_chars = grid.max_text_chars;
                config.run_recovery = grid.run_recovery;
                config.pir_payload_mode = grid.pir_payload_mode;
                config.pir_payload_bytes = grid.pir_payload_bytes;

                bool projected = config.query_count != batch_size;
                std::cout << "[Grid] records=" << records
                          << ", clusters=" << clusters
                          << ", target_batch=" << batch_size
                          << ", measured_queries=" << config.query_count
                          << ", projected=" << (projected ? "true" : "false")
                          << std::endl;

                auto result = run_benchmark(config);
                write_benchmark_csv_row(grid.output_csv, config, result, batch_size, projected, append);
                append = true;
            }
        }
    }
}

} // namespace pigeon
