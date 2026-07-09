#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "embedding.h"
#include "models.h"
#include "params.h"
#include "toy_crypto.h"

namespace pigeon {

class BulletinBoard {
public:
    BulletinBoard(std::size_t cluster_count = Params::default_cluster_count,
                  std::size_t embedding_dimension = Params::embedding_dimension,
                  int lambda_bits = Params::lambda_bits);

    ClusterPlacement StoreRecord(const StoredRecord &record, const Authorization *auth_up = nullptr);
    ClusterPlacement ClusterInsert(const StoredRecord &record);

    std::uint64_t OPRFEvaluate(const crypto::OprfBlindedInput &input) const;
    const crypto::GroupParams &oprf_public_params() const;
    const EmbeddingModel &embedding_model() const;

    std::vector<Vector> RequestCentroids(const Authorization *auth_sr = nullptr);
    std::vector<std::size_t> RequestClusterSizes(const Authorization *auth_sr = nullptr);
    std::vector<LightDescriptor> RequestClusterDescriptors(std::size_t cid_i,
                                                           const Authorization *auth_sr = nullptr);
    BpirResponse BPIRAnswer(const BpirQuery &query,
                            const Authorization *auth_sr = nullptr,
                            ProtocolPhaseTimings *timings = nullptr);
    std::vector<StoredRecord> BPIRFetch(const std::vector<ClusterPositionSet> &candidate_positions,
                                        const Authorization *auth_sr = nullptr,
                                        ProtocolPhaseTimings *timings = nullptr);
    std::vector<PirPayloadRecord> BPIRFetchPayloads(const std::vector<ClusterPositionSet> &candidate_positions,
                                                    PirPayloadMode mode,
                                                    std::size_t payload_bytes,
                                                    const Authorization *auth_sr = nullptr,
                                                    ProtocolPhaseTimings *timings = nullptr);
    std::vector<StoredRecord> BatchPIR(const std::vector<ClusterPositionSet> &candidate_positions,
                                       const Authorization *auth_sr = nullptr,
                                       ProtocolPhaseTimings *timings = nullptr);

    void Recluster(std::size_t iterations = 5);
    std::size_t record_count() const;
    std::size_t storage_bytes() const;

private:
    struct ClusterTable {
        std::vector<LightDescriptor> descriptors;
        std::vector<StoredRecord> records;
        std::unordered_map<std::string, std::size_t> position_by_id;
    };

    static void require_scope(const Authorization *auth, const std::string &scope);
    static Bytes fixed_payload_bytes(const std::string &source, std::size_t payload_bytes);
    static PirPayloadRecord make_payload_record(const StoredRecord &record,
                                                PirPayloadMode mode,
                                                std::size_t payload_bytes);

    void ensure_index_ready();
    void rebuild_all_cluster_tables();
    void rebuild_cluster_table(std::size_t cid_i);
    std::vector<PirPayloadRecord> payload_table_for_cluster(std::size_t cid_i,
                                                            PirPayloadMode mode,
                                                            std::size_t payload_bytes) const;

    ClusterIndex index_;
    crypto::OprfServer oprf_server_;
    std::unordered_map<std::string, StoredRecord> records_;
    std::vector<ClusterTable> cluster_tables_;
    std::unordered_map<std::string, std::pair<std::size_t, std::size_t>> location_by_id_;
};

} // namespace pigeon