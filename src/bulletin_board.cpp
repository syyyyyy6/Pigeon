#include "bulletin_board.h"

#include "batch_pir_backend.h"

#include <cstdint>
#include <stdexcept>

namespace pigeon {

BulletinBoard::BulletinBoard(std::size_t cluster_count, std::size_t embedding_dimension, int lambda_bits)
        : index_(cluster_count, embedding_dimension),
          oprf_server_(lambda_bits),
          cluster_tables_(cluster_count) {
}

ClusterPlacement BulletinBoard::StoreRecord(const StoredRecord &record, const Authorization *auth_up) {
    require_scope(auth_up, "upload");
    if (records_.count(record.id_i) != 0) {
        throw std::runtime_error("duplicate content id: " + record.id_i);
    }
    records_[record.id_i] = record;
    return ClusterInsert(record);
}

ClusterPlacement BulletinBoard::ClusterInsert(const StoredRecord &record) {
    auto [cid_i, v_i] = index_.ClusterInsert(record.id_i, record.md_i);
    if (cid_i == kInvalidIndex) {
        return ClusterPlacement{kInvalidIndex, kInvalidIndex, std::move(v_i)};
    }

    rebuild_cluster_table(cid_i);
    auto location = location_by_id_.find(record.id_i);
    if (location == location_by_id_.end()) {
        throw std::runtime_error("cluster insert did not create a local position for: " + record.id_i);
    }
    return ClusterPlacement{cid_i, location->second.second, std::move(v_i)};
}

std::uint64_t BulletinBoard::OPRFEvaluate(const crypto::OprfBlindedInput &input) const {
    return oprf_server_.Evaluate(input);
}

const crypto::GroupParams &BulletinBoard::oprf_public_params() const {
    return oprf_server_.params();
}

const EmbeddingModel &BulletinBoard::embedding_model() const {
    return index_.embedding_model();
}

std::vector<Vector> BulletinBoard::RequestCentroids(const Authorization *auth_sr) {
    require_scope(auth_sr, "search");
    ensure_index_ready();
    return index_.RequestCentroids();
}

std::vector<std::size_t> BulletinBoard::RequestClusterSizes(const Authorization *auth_sr) {
    require_scope(auth_sr, "search");
    ensure_index_ready();
    std::vector<std::size_t> sizes;
    sizes.reserve(cluster_tables_.size());
    for (const auto &table: cluster_tables_) {
        sizes.push_back(table.records.size());
    }
    return sizes;
}

std::vector<LightDescriptor> BulletinBoard::RequestClusterDescriptors(std::size_t cid_i,
                                                                      const Authorization *auth_sr) {
    require_scope(auth_sr, "search");
    ensure_index_ready();
    if (cid_i >= cluster_tables_.size()) {
        throw std::out_of_range("cluster id out of range");
    }
    return cluster_tables_[cid_i].descriptors;
}

std::vector<StoredRecord> BulletinBoard::BPIRFetch(const std::vector<ClusterPositionSet> &candidate_positions,
                                                   const Authorization *auth_sr,
                                                   ProtocolPhaseTimings *timings) {
    return BPIRAnswer(BpirQuery{candidate_positions}, auth_sr, timings).records;
}

BpirResponse BulletinBoard::BPIRAnswer(const BpirQuery &query,
                                       const Authorization *auth_sr,
                                       ProtocolPhaseTimings *timings) {
    require_scope(auth_sr, "search");
    ensure_index_ready();

    BpirResponse response;
    for (const auto &selection: query.I_j) {
        if (selection.cid_i >= cluster_tables_.size()) {
            throw std::out_of_range("cluster id out of range");
        }
        auto fetched = vectorized_batch_pir_fetch(
                cluster_tables_[selection.cid_i].records,
                selection.ell,
                timings);
        response.records.insert(response.records.end(), fetched.begin(), fetched.end());
    }
    return response;
}

std::vector<PirPayloadRecord> BulletinBoard::BPIRFetchPayloads(const std::vector<ClusterPositionSet> &candidate_positions,
                                                               PirPayloadMode mode,
                                                               std::size_t payload_bytes,
                                                               const Authorization *auth_sr,
                                                               ProtocolPhaseTimings *timings) {
    require_scope(auth_sr, "search");
    ensure_index_ready();
    if (mode == PirPayloadMode::FullRecord) {
        throw std::runtime_error("BPIRFetchPayloads does not support full-record mode");
    }

    std::vector<PirPayloadRecord> result;
    for (const auto &selection: candidate_positions) {
        if (selection.cid_i >= cluster_tables_.size()) {
            throw std::out_of_range("cluster id out of range");
        }
        auto payload_table = payload_table_for_cluster(selection.cid_i, mode, payload_bytes);
        auto fetched = vectorized_batch_pir_fetch_payloads(payload_table, selection.ell, timings);
        result.insert(result.end(), fetched.begin(), fetched.end());
    }
    return result;
}

std::vector<StoredRecord> BulletinBoard::BatchPIR(const std::vector<ClusterPositionSet> &candidate_positions,
                                                  const Authorization *auth_sr,
                                                  ProtocolPhaseTimings *timings) {
    return BPIRFetch(candidate_positions, auth_sr, timings);
}

void BulletinBoard::Recluster(std::size_t iterations) {
    index_.Recluster(iterations);
    rebuild_all_cluster_tables();
}

std::size_t BulletinBoard::record_count() const {
    return records_.size();
}

std::size_t BulletinBoard::storage_bytes() const {
    std::size_t total = 0;
    for (const auto &entry: records_) {
        total += entry.second.serialized_size();
    }
    return total;
}

void BulletinBoard::require_scope(const Authorization *auth, const std::string &scope) {
    if (auth == nullptr) {
        return;
    }
    if (auth->scope != scope) {
        throw std::runtime_error("authorization scope mismatch");
    }
    if (Clock::now() > auth->expires_at) {
        throw std::runtime_error("authorization has expired");
    }
}

Bytes BulletinBoard::fixed_payload_bytes(const std::string &source, std::size_t payload_bytes) {
    Bytes payload;
    payload.reserve(payload_bytes);
    for (char ch: source) {
        if (payload.size() == payload_bytes) {
            break;
        }
        payload.push_back(static_cast<std::uint8_t>(ch));
    }
    payload.resize(payload_bytes, 0);
    return payload;
}

PirPayloadRecord BulletinBoard::make_payload_record(const StoredRecord &record,
                                                    PirPayloadMode mode,
                                                    std::size_t payload_bytes) {
    switch (mode) {
        case PirPayloadMode::Id:
            return PirPayloadRecord{record.id_i, fixed_payload_bytes(record.id_i, payload_bytes)};
        case PirPayloadMode::Metadata:
            return PirPayloadRecord{record.id_i, fixed_payload_bytes(record.md_i, payload_bytes)};
        case PirPayloadMode::FullRecord:
            throw std::runtime_error("full-record payload mode uses BPIRFetch, not BPIRFetchPayloads");
    }
    throw std::runtime_error("unknown PIR payload mode");
}

void BulletinBoard::ensure_index_ready() {
    if (!index_.has_centroids() && !records_.empty()) {
        Recluster();
    }
}

void BulletinBoard::rebuild_all_cluster_tables() {
    cluster_tables_.assign(index_.cluster_count(), {});
    location_by_id_.clear();
    for (std::size_t cid = 0; cid < index_.cluster_count(); ++cid) {
        rebuild_cluster_table(cid);
    }
}

void BulletinBoard::rebuild_cluster_table(std::size_t cid_i) {
    if (cid_i >= cluster_tables_.size()) {
        throw std::out_of_range("cluster id out of range");
    }

    for (auto iter = location_by_id_.begin(); iter != location_by_id_.end();) {
        if (iter->second.first == cid_i) {
            iter = location_by_id_.erase(iter);
        } else {
            ++iter;
        }
    }

    ClusterTable table;
    auto ids = index_.ids_in_cluster(cid_i);
    table.records.reserve(ids.size());
    table.descriptors.reserve(ids.size());
    for (std::size_t ell = 0; ell < ids.size(); ++ell) {
        const auto &id_i = ids[ell];
        const auto &record = records_.at(id_i);
        table.records.push_back(record);
        table.descriptors.push_back(LightDescriptor{id_i, index_.vector_for(id_i), cid_i, ell});
        table.position_by_id[id_i] = ell;
        location_by_id_[id_i] = {cid_i, ell};
    }
    cluster_tables_[cid_i] = std::move(table);
}

std::vector<PirPayloadRecord> BulletinBoard::payload_table_for_cluster(std::size_t cid_i,
                                                                        PirPayloadMode mode,
                                                                        std::size_t payload_bytes) const {
    if (cid_i >= cluster_tables_.size()) {
        throw std::out_of_range("cluster id out of range");
    }
    std::vector<PirPayloadRecord> payload_records;
    payload_records.reserve(cluster_tables_[cid_i].records.size());
    for (const auto &record: cluster_tables_[cid_i].records) {
        payload_records.push_back(make_payload_record(record, mode, payload_bytes));
    }
    return payload_records;
}

} // namespace pigeon