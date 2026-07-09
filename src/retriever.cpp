#include "retriever.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace pigeon {

namespace {

struct ClusterScore {
    std::size_t cid_i = kInvalidIndex;
    double score = 0.0;
};

struct RankedDescriptor {
    double score = 0.0;
    LightDescriptor descriptor;
};

struct RankedSelection {
    Vector query_vector;
    std::vector<std::size_t> selected_clusters;
    std::vector<LightDescriptor> descriptors;
    std::vector<std::string> candidate_ids;
    std::vector<ClusterPositionSet> candidate_positions;
};

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

void append_position(std::vector<ClusterPositionSet> &selections, std::size_t cid_i, std::size_t ell_i) {
    for (auto &selection: selections) {
        if (selection.cid_i == cid_i) {
            selection.ell.push_back(ell_i);
            return;
        }
    }
    selections.push_back(ClusterPositionSet{cid_i, {ell_i}});
}

RankedSelection select_candidates(BulletinBoard &bulletin_board,
                                  const Authorization &auth,
                                  const std::vector<Vector> &centroids,
                                  const std::string &Q,
                                  std::size_t L,
                                  std::size_t R,
                                  std::unordered_map<std::size_t, std::vector<LightDescriptor>> *descriptor_cache,
                                  std::size_t *new_descriptor_count,
                                  ProtocolPhaseTimings *timings) {
    RankedSelection selection;
    auto routing_start = Clock::now();
    selection.query_vector = bulletin_board.embedding_model().embed(Q);
    if (L == 0 || R == 0 || centroids.empty()) {
        if (timings != nullptr) timings->routing_ms += elapsed_ms(routing_start, Clock::now());
        return selection;
    }

    std::vector<ClusterScore> cluster_scores;
    cluster_scores.reserve(centroids.size());
    for (std::size_t cid = 0; cid < centroids.size(); ++cid) {
        cluster_scores.push_back(ClusterScore{cid, similarity(selection.query_vector, centroids[cid])});
    }
    std::sort(cluster_scores.begin(), cluster_scores.end(), [](const auto &left, const auto &right) {
        return left.score > right.score;
    });

    for (const auto &cluster_score: cluster_scores) {
        if (selection.selected_clusters.size() >= L) break;
        std::vector<LightDescriptor> descriptors;
        if (descriptor_cache != nullptr) {
            auto iter = descriptor_cache->find(cluster_score.cid_i);
            if (iter == descriptor_cache->end()) {
                auto inserted = descriptor_cache->emplace(
                        cluster_score.cid_i,
                        bulletin_board.RequestClusterDescriptors(cluster_score.cid_i, &auth));
                iter = inserted.first;
                if (new_descriptor_count != nullptr) *new_descriptor_count += iter->second.size();
            }
            descriptors = iter->second;
        } else {
            descriptors = bulletin_board.RequestClusterDescriptors(cluster_score.cid_i, &auth);
            if (new_descriptor_count != nullptr) *new_descriptor_count += descriptors.size();
        }
        if (descriptors.empty()) continue;
        selection.selected_clusters.push_back(cluster_score.cid_i);
        selection.descriptors.insert(selection.descriptors.end(), descriptors.begin(), descriptors.end());
    }
    if (timings != nullptr) timings->routing_ms += elapsed_ms(routing_start, Clock::now());

    auto ranking_start = Clock::now();
    std::vector<RankedDescriptor> ranked_descriptors;
    ranked_descriptors.reserve(selection.descriptors.size());
    for (const auto &descriptor: selection.descriptors) {
        ranked_descriptors.push_back(RankedDescriptor{similarity(selection.query_vector, descriptor.v_i), descriptor});
    }
    std::sort(ranked_descriptors.begin(), ranked_descriptors.end(), [](const auto &left, const auto &right) {
        return left.score > right.score;
    });
    const std::size_t take = std::min(R, ranked_descriptors.size());
    selection.candidate_ids.reserve(take);
    for (std::size_t i = 0; i < take; ++i) {
        const auto &descriptor = ranked_descriptors[i].descriptor;
        selection.candidate_ids.push_back(descriptor.id_i);
        append_position(selection.candidate_positions, descriptor.cid_i, descriptor.ell_i);
    }
    if (timings != nullptr) timings->local_ranking_ms += elapsed_ms(ranking_start, Clock::now());
    return selection;
}

} // namespace

Retriever::Retriever(std::string ID_R, ServiceProvider &service_provider, BulletinBoard &bulletin_board)
        : ID_R_(std::move(ID_R)),
          service_provider_(service_provider),
          bulletin_board_(bulletin_board),
          wallet_(service_provider) {
}

void Retriever::Registration(std::size_t admission_token_count) {
    wallet_.Registration(admission_token_count, "retriever:" + ID_R_);
}

void Retriever::RegisterSender(Sender &sender) {
    sender_directory_[sender.id()] = &sender;
}

RetrievalResult Retriever::Retrieve(const std::string &Q, std::size_t k) {
    return Retrieval(Q, 1, k);
}

RetrievalResult Retriever::Retrieve(const std::string &Q, std::size_t L, std::size_t R) {
    return Retrieval(Q, L, R);
}

RetrievalResult Retriever::Retrieval(const std::string &Q, std::size_t k) {
    return Retrieval(Q, 1, k);
}

RetrievalResult Retriever::Retrieval(const std::string &Q, std::size_t L, std::size_t R) {
    auto request = wallet_.MakeRedemptionRequest("search");
    Authorization auth = service_provider_.TokenRedeem(request);

    auto centroids = bulletin_board_.RequestCentroids(&auth);
    ProtocolPhaseTimings timings;
    auto selection = select_candidates(bulletin_board_, auth, centroids, Q, L, R, nullptr, nullptr, &timings);
    auto candidates = bulletin_board_.BPIRFetch(selection.candidate_positions, &auth, &timings);
    return RetrievalResult{
            Q,
            selection.selected_clusters.empty() ? kInvalidIndex : selection.selected_clusters.front(),
            std::move(selection.selected_clusters),
            std::move(selection.descriptors),
            std::move(selection.candidate_ids),
            std::move(selection.candidate_positions),
            std::move(candidates),
            timings};
}

PayloadRetrievalResult Retriever::RetrievePayload(const std::string &Q,
                                                  std::size_t k,
                                                  PirPayloadMode mode,
                                                  std::size_t payload_bytes) {
    return RetrievePayload(Q, 1, k, mode, payload_bytes);
}

PayloadRetrievalResult Retriever::RetrievePayload(const std::string &Q,
                                                  std::size_t L,
                                                  std::size_t R,
                                                  PirPayloadMode mode,
                                                  std::size_t payload_bytes) {
    auto request = wallet_.MakeRedemptionRequest("search");
    Authorization auth = service_provider_.TokenRedeem(request);

    auto centroids = bulletin_board_.RequestCentroids(&auth);
    ProtocolPhaseTimings timings;
    auto selection = select_candidates(bulletin_board_, auth, centroids, Q, L, R, nullptr, nullptr, &timings);
    auto payloads = bulletin_board_.BPIRFetchPayloads(selection.candidate_positions, mode, payload_bytes, &auth, &timings);
    return PayloadRetrievalResult{
            Q,
            selection.selected_clusters.empty() ? kInvalidIndex : selection.selected_clusters.front(),
            std::move(selection.selected_clusters),
            std::move(selection.descriptors),
            std::move(selection.candidate_ids),
            std::move(selection.candidate_positions),
            std::move(payloads),
            timings};
}

PayloadBatchRetrievalResult Retriever::RetrievePayloadBatch(const std::vector<std::string> &queries,
                                                            std::size_t k,
                                                            PirPayloadMode mode,
                                                            std::size_t payload_bytes) {
    return RetrievePayloadBatch(queries, 1, k, mode, payload_bytes);
}

PayloadBatchRetrievalResult Retriever::RetrievePayloadBatch(const std::vector<std::string> &queries,
                                                            std::size_t L,
                                                            std::size_t R,
                                                            PirPayloadMode mode,
                                                            std::size_t payload_bytes) {
    auto request = wallet_.MakeRedemptionRequest("search");
    Authorization auth = service_provider_.TokenRedeem(request);

    PayloadBatchRetrievalResult result;
    result.Q = queries;

    auto centroids = bulletin_board_.RequestCentroids(&auth);
    std::unordered_map<std::size_t, std::vector<LightDescriptor>> descriptors_by_cluster;
    descriptors_by_cluster.reserve(queries.size());

    for (const auto &Q: queries) {
        std::size_t new_descriptor_count = 0;
        auto selection = select_candidates(
                bulletin_board_,
                auth,
                centroids,
                Q,
                L,
                R,
                &descriptors_by_cluster,
                &new_descriptor_count,
                &result.phase_timings);
        result.descriptor_count += new_descriptor_count;
        result.selected_clusters.insert(
                result.selected_clusters.end(),
                selection.selected_clusters.begin(),
                selection.selected_clusters.end());
        result.I.insert(result.I.end(), selection.candidate_ids.begin(), selection.candidate_ids.end());
        for (const auto &positions: selection.candidate_positions) {
            for (auto ell_i: positions.ell) {
                append_position(result.I_j, positions.cid_i, ell_i);
            }
        }
    }

    result.payloads = bulletin_board_.BPIRFetchPayloads(result.I_j, mode, payload_bytes, &auth, &result.phase_timings);
    return result;
}

PasswordRecoveryResult Retriever::PasswordRecovery(const StoredRecord &candidate) {
    auto iter = sender_directory_.find(candidate.ID_S_i);
    if (iter == sender_directory_.end()) {
        throw std::runtime_error("unknown sender endpoint: " + candidate.ID_S_i);
    }
    PaymentResult payment = iter->second->AnonymousPay(candidate.id_i, candidate.nu_i);
    ProtocolPhaseTimings timings;
    Bytes plaintext = RecoverContent(candidate, payment.pw_t, &timings);
    return PasswordRecoveryResult{candidate, plaintext, payment.receipt, timings};
}

Bytes Retriever::RecoverContent(const StoredRecord &candidate,
                                const std::string &pw_t,
                                ProtocolPhaseTimings *timings) {
    auto derived = crypto::DeriveKey(
            pw_t,
            candidate.id_i,
            candidate.ID_S_i,
            candidate.nu_i,
            [this, timings](const crypto::OprfBlindedInput &input) {
                auto oprf_start = Clock::now();
                auto value = bulletin_board_.OPRFEvaluate(input);
                if (timings != nullptr) timings->oprf_ms += elapsed_ms(oprf_start, Clock::now());
                return value;
            },
            bulletin_board_.oprf_public_params());

    auto decrypt_start = Clock::now();
    Bytes K_t = crypto::Decrypt(
            derived.rho_i,
            candidate.W_i,
            crypto::make_wrap_aad(candidate.id_i, candidate.ID_S_i, candidate.nu_i));
    Bytes plaintext = crypto::Decrypt(
            K_t,
            candidate.C_i,
            crypto::make_payload_aad(candidate.id_i, candidate.md_i, candidate.ID_S_i, candidate.nu_i));
    if (timings != nullptr) timings->decrypt_ms += elapsed_ms(decrypt_start, Clock::now());
    return plaintext;
}

std::size_t Retriever::wallet_size() const {
    return wallet_.credential_count();
}

} // namespace pigeon