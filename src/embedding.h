#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "models.h"

namespace pigeon {

class EmbeddingModel {
public:
    explicit EmbeddingModel(std::size_t dimension);

    Vector embed(const std::string &text) const;
    std::size_t dimension() const;
    std::string backend_name() const;

private:
    std::size_t dimension_;
    mutable std::unordered_map<std::string, Vector> cache_;
};

double similarity(const Vector &left, const Vector &right);
std::size_t nearest_centroid(const Vector &query, const std::vector<Vector> &centroids);

class ClusterIndex {
public:
    ClusterIndex(std::size_t cluster_count, std::size_t embedding_dimension);

    std::pair<std::size_t, Vector> ClusterInsert(const std::string &id_i, const std::string &md_i);
    std::vector<Vector> RequestCentroids() const;
    std::vector<std::string> ids_in_cluster(std::size_t cid_i) const;
    const Vector &vector_for(const std::string &id_i) const;
    const EmbeddingModel &embedding_model() const;
    bool has_centroids() const;
    std::size_t cluster_count() const;
    std::size_t cluster_size(std::size_t cid_i) const;
    std::vector<std::size_t> non_empty_clusters() const;
    void Recluster(std::size_t iterations = 5);

private:
    std::size_t first_empty_cluster() const;
    std::size_t nearest_cluster(const Vector &vector) const;
    void assign(const std::string &id_i, std::size_t cid_i);
    void recompute_centroid(std::size_t cid_i);
    void recompute_centroids();

    std::size_t cluster_count_;
    std::size_t embedding_dimension_;
    EmbeddingModel embedding_model_;
    std::vector<std::vector<std::string>> clusters_;
    std::vector<Vector> centroids_;
    std::unordered_map<std::string, Vector> vectors_;
    std::unordered_map<std::string, std::size_t> assignments_;
    bool centroids_initialized_ = false;
};

} // namespace pigeon