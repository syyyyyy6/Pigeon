#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace pigeon {

using Bytes = std::vector<std::uint8_t>;
using Vector = std::vector<double>;
using Clock = std::chrono::steady_clock;

inline constexpr std::size_t kInvalidIndex = std::numeric_limits<std::size_t>::max();

struct Ciphertext {
    Bytes nonce;
    Bytes body;
    Bytes tag;

    std::size_t serialized_size() const {
        return nonce.size() + body.size() + tag.size();
    }

    std::string short_hex(std::size_t prefix_bytes = 12) const;
};

struct Authorization {
    std::string scope;
    std::string token_id;
    Clock::time_point issued_at;
    Clock::time_point expires_at;
};

struct StoredRecord {
    std::string id_i;
    std::string md_i;
    Ciphertext C_i;
    Ciphertext W_i;
    std::string ID_S_i;
    int nu_i = 0;

    std::size_t serialized_size() const {
        return id_i.size() + md_i.size() + C_i.serialized_size() +
               W_i.serialized_size() + ID_S_i.size() + sizeof(nu_i);
    }
};

enum class PirPayloadMode {
    FullRecord,
    Id,
    Metadata
};

inline const char *pir_payload_mode_name(PirPayloadMode mode) {
    switch (mode) {
        case PirPayloadMode::FullRecord:
            return "full-record";
        case PirPayloadMode::Id:
            return "id";
        case PirPayloadMode::Metadata:
            return "metadata";
    }
    return "unknown";
}

struct PirPayloadRecord {
    std::string id_i;
    Bytes payload;

    std::size_t serialized_size() const {
        return id_i.size() + payload.size();
    }
};

struct LightDescriptor {
    std::string id_i;
    Vector v_i;
    std::size_t cid_i = kInvalidIndex;
    std::size_t ell_i = kInvalidIndex;
};

struct ClusterPlacement {
    std::size_t cid_i = kInvalidIndex;
    std::size_t ell_i = kInvalidIndex;
    Vector v_i;
};

struct ProtocolPhaseTimings {
    double routing_ms = 0.0;
    double local_ranking_ms = 0.0;
    double bpir_query_generation_ms = 0.0;
    double bb_answer_ms = 0.0;
    double client_decode_ms = 0.0;
    double oprf_ms = 0.0;
    double decrypt_ms = 0.0;
};

struct UploadResult {
    StoredRecord rec_i;
    std::size_t cid_i = kInvalidIndex;
    std::size_t ell_i = kInvalidIndex;
    Vector v_i;
};

struct ClusterPositionSet {
    std::size_t cid_i = kInvalidIndex;
    std::vector<std::size_t> ell;

    std::size_t calculate_total_size() const {
        return sizeof(cid_i) + ell.size() * sizeof(std::size_t);
    }
};

struct RetrievalResult {
    std::string Q;
    std::size_t selected_cluster = kInvalidIndex;
    std::vector<std::size_t> selected_clusters;
    std::vector<LightDescriptor> descriptors;
    std::vector<std::string> I;
    std::vector<ClusterPositionSet> I_j;
    std::vector<StoredRecord> cand;
    ProtocolPhaseTimings phase_timings;
};

struct PayloadRetrievalResult {
    std::string Q;
    std::size_t selected_cluster = kInvalidIndex;
    std::vector<std::size_t> selected_clusters;
    std::vector<LightDescriptor> descriptors;
    std::vector<std::string> I;
    std::vector<ClusterPositionSet> I_j;
    std::vector<PirPayloadRecord> payloads;
    ProtocolPhaseTimings phase_timings;
};

struct PayloadBatchRetrievalResult {
    std::vector<std::string> Q;
    std::vector<std::size_t> selected_clusters;
    std::vector<std::string> I;
    std::vector<ClusterPositionSet> I_j;
    std::vector<PirPayloadRecord> payloads;
    std::size_t descriptor_count = 0;
    ProtocolPhaseTimings phase_timings;
};

struct BpirQuery {
    std::vector<ClusterPositionSet> I_j;

    std::size_t calculate_total_size() const {
        std::size_t total = 0;
        for (const auto &selection: I_j) {
            total += selection.calculate_total_size();
        }
        return total;
    }
};

struct BpirResponse {
    std::vector<StoredRecord> records;

    std::size_t calculate_total_size() const {
        std::size_t total = 0;
        for (const auto &record: records) {
            total += record.serialized_size();
        }
        return total;
    }
};

struct PaymentReceipt {
    std::string receipt_id;
    std::string ID_S_t;
    std::string id_t;
    int nu_t = 0;
    Clock::time_point issued_at;
};

struct PaymentResult {
    std::string pw_t;
    PaymentReceipt receipt;
};

struct PasswordRecoveryResult {
    StoredRecord candidate;
    Bytes plaintext;
    PaymentReceipt receipt;
    ProtocolPhaseTimings phase_timings;
};

struct DemoItem {
    std::string id;
    std::string metadata;
    std::string plaintext;
};

} // namespace pigeon