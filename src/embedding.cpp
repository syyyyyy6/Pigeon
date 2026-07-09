#include "embedding.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

#ifdef PIGEON_USE_FAISS
#include <faiss/Clustering.h>
#include <faiss/IndexFlat.h>
#endif

namespace pigeon {

namespace {

std::uint64_t fnv1a64(const std::string &data) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (auto ch: data) {
        hash ^= static_cast<unsigned char>(ch);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::vector<std::string> tokenize(const std::string &text) {
    std::vector<std::string> tokens;
    std::string current;
    for (char ch: text) {
        unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isalnum(uch)) {
            current.push_back(static_cast<char>(std::tolower(uch)));
        } else if (!current.empty()) {
            tokens.push_back(current);
            current.clear();
        }
    }
    if (!current.empty()) {
        tokens.push_back(current);
    }
    return tokens;
}

double norm(const Vector &vector) {
    double sum = 0.0;
    for (double value: vector) {
        sum += value * value;
    }
    return std::sqrt(sum);
}

void normalize_in_place(Vector &vector) {
    double n = norm(vector);
    if (n == 0.0) {
        return;
    }
    for (auto &value: vector) {
        value /= n;
    }
}

std::vector<float> to_float_vector(const Vector &vector) {
    std::vector<float> result(vector.size());
    for (std::size_t i = 0; i < vector.size(); ++i) {
        result[i] = static_cast<float>(vector[i]);
    }
    return result;
}

std::vector<float> flatten_float_vectors(const std::vector<Vector> &vectors) {
    std::vector<float> result;
    if (vectors.empty()) {
        return result;
    }
    result.reserve(vectors.size() * vectors.front().size());
    for (const auto &vector: vectors) {
        for (double value: vector) {
            result.push_back(static_cast<float>(value));
        }
    }
    return result;
}

Vector from_float_slice(const std::vector<float> &values, std::size_t offset, std::size_t dimension) {
    Vector result(dimension);
    for (std::size_t i = 0; i < dimension; ++i) {
        result[i] = static_cast<double>(values[offset + i]);
    }
    return result;
}

std::string env_or(const char *name, const std::string &fallback) {
    const char *value = std::getenv(name);
    if (value == nullptr || *value == '\0') {
        return fallback;
    }
    return value;
}

struct PrecomputedEmbeddingStore {
    std::size_t dimension = 0;
    std::string path;
    std::unordered_map<std::uint64_t, Vector> vectors;
};

const char *compiled_embedding_mode() {
#ifdef PIGEON_USE_TIPTOE_EMBEDDING
    return "Tiptoe msmarco-distilbert-base-tas-b + PCA";
#else
    return "hashing-vector fallback";
#endif
}

const PrecomputedEmbeddingStore &precomputed_embedding_store() {
    static PrecomputedEmbeddingStore store = [] {
        PrecomputedEmbeddingStore loaded;
        std::string path = env_or("PIGEON_PRECOMPUTED_EMBEDDINGS_PATH", "");
        if (path.empty()) {
            return loaded;
        }
        loaded.path = path;

        std::ifstream in(path);
        if (!in) {
            throw std::runtime_error("failed to open precomputed embeddings: " + path);
        }

        std::string magic;
        std::size_t dimension = 0;
        in >> magic >> dimension;
        if (magic != "PIGEON_EMBEDDINGS" || dimension == 0) {
            throw std::runtime_error("invalid precomputed embeddings header: " + path);
        }
        loaded.dimension = dimension;

        std::string key;
        while (in >> key) {
            std::uint64_t hash = 0;
            std::stringstream key_stream(key);
            key_stream >> std::hex >> hash;
            if (!key_stream) {
                throw std::runtime_error("invalid embedding hash key in: " + path);
            }
            Vector vector(dimension);
            for (auto &value: vector) {
                in >> value;
            }
            if (!in) {
                throw std::runtime_error("truncated embedding vector in: " + path);
            }
            normalize_in_place(vector);
            loaded.vectors[hash] = std::move(vector);
        }
        return loaded;
    }();
    return store;
}

bool try_precomputed_embedding(const std::string &text, std::size_t dimension, Vector &out) {
    const auto &store = precomputed_embedding_store();
    if (store.dimension != 0 && store.dimension != dimension) {
        throw std::runtime_error(
                "precomputed embedding dimension mismatch: " + store.path +
                " has dimension " + std::to_string(store.dimension) +
                ", but this build expects " + std::to_string(dimension) +
                " (" + compiled_embedding_mode() + ")");
    }
    if (store.vectors.empty()) {
        return false;
    }
    auto iter = store.vectors.find(fnv1a64(text));
    if (iter == store.vectors.end()) {
        return false;
    }
    out = iter->second;
    return true;
}

bool precomputed_embeddings_configured() {
    return precomputed_embedding_store().dimension != 0;
}

std::string preview_text(const std::string &text) {
    constexpr std::size_t max_preview = 120;
    std::string out = text.substr(0, std::min(max_preview, text.size()));
    for (char &ch: out) {
        if (ch == '\r' || ch == '\n' || ch == '\t') {
            ch = ' ';
        }
    }
    if (text.size() > max_preview) {
        out += "...";
    }
    return out;
}

#ifdef PIGEON_USE_TIPTOE_EMBEDDING

constexpr const char *kTiptoeModelName = "sentence-transformers/msmarco-distilbert-base-tas-b";
constexpr std::size_t kTiptoeRawDimension = 768;
constexpr std::size_t kTiptoeMaxTokens = 512;

bool needs_shell_quotes(const std::string &value) {
    if (value.empty()) {
        return true;
    }
    return value.find_first_of(" \t\r\n\"&()[]{}^=;!'+,`~") != std::string::npos;
}

std::string quote_arg(const std::string &value) {
    if (!needs_shell_quotes(value)) {
        return value;
    }
    std::string quoted = "\"";
    for (char ch: value) {
        if (ch == '"' || ch == '\\') {
            quoted += "\\";
            quoted.push_back(ch);
        } else if (ch == '%') {
            quoted += "%%";
        } else {
            quoted.push_back(ch);
        }
    }
    quoted += "\"";
    return quoted;
}

std::string base64_encode(const std::string &text) {
    static constexpr char table[] =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    std::uint32_t accumulator = 0;
    int bits = -6;
    for (unsigned char ch: text) {
        accumulator = (accumulator << 8U) | ch;
        bits += 8;
        while (bits >= 0) {
            out.push_back(table[(accumulator >> bits) & 0x3FU]);
            bits -= 6;
        }
    }
    if (bits > -6) {
        out.push_back(table[((accumulator << 8U) >> (bits + 8)) & 0x3FU]);
    }
    while (out.size() % 4 != 0) {
        out.push_back('=');
    }
    return out;
}

std::string read_process_stdout(const std::string &command) {
#ifdef _WIN32
    FILE *pipe = _popen(command.c_str(), "r");
#else
    FILE *pipe = popen(command.c_str(), "r");
#endif
    if (pipe == nullptr) {
        throw std::runtime_error("failed to start Tiptoe embedding process");
    }

    std::string output;
    char buffer[4096];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }

#ifdef _WIN32
    int exit_code = _pclose(pipe);
#else
    int exit_code = pclose(pipe);
#endif
    if (exit_code != 0) {
        throw std::runtime_error("Tiptoe embedding process failed with exit code " +
                                 std::to_string(exit_code));
    }
    return output;
}

Vector parse_vector_stdout(const std::string &output, std::size_t expected_dimension) {
    std::istringstream in(output);
    Vector vector;
    double value = 0.0;
    while (in >> value) {
        vector.push_back(value);
    }
    if (vector.size() != expected_dimension) {
        throw std::runtime_error("Tiptoe embedding backend returned " +
                                 std::to_string(vector.size()) +
                                 " dimensions; expected " +
                                 std::to_string(expected_dimension));
    }
    return vector;
}

Vector run_tiptoe_embedding_script(const std::string &text) {
    std::string python = env_or("PIGEON_TIPTOE_PYTHON", "python");
    std::string script = env_or("PIGEON_TIPTOE_EMBED_SCRIPT", "scripts/tiptoe_embed.py");
    std::string model = env_or("PIGEON_TIPTOE_MODEL", kTiptoeModelName);

    std::ostringstream command;
    command << quote_arg(python)
            << " " << quote_arg(script)
            << " --model " << quote_arg(model)
            << " --max-tokens " << kTiptoeMaxTokens
            << " --text-b64 " << quote_arg(base64_encode(text));
    return parse_vector_stdout(read_process_stdout(command.str()), kTiptoeRawDimension);
}

struct PcaProjection {
    std::size_t raw_dimension = 0;
    std::size_t output_dimension = 0;
    Vector mean;
    std::vector<Vector> components;
};

PcaProjection load_projection_file(const std::string &path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("failed to open Tiptoe PCA projection: " + path);
    }

    std::string magic;
    PcaProjection projection;
    in >> magic >> projection.raw_dimension >> projection.output_dimension;
    if (magic != "TIPTOE_PCA") {
        throw std::runtime_error("invalid Tiptoe PCA projection header in: " + path);
    }
    if (projection.raw_dimension != kTiptoeRawDimension || projection.output_dimension == 0) {
        throw std::runtime_error("unsupported Tiptoe PCA projection dimensions in: " + path);
    }

    std::string label;
    in >> label;
    if (label != "mean") {
        throw std::runtime_error("Tiptoe PCA projection missing mean row: " + path);
    }
    projection.mean.resize(projection.raw_dimension);
    for (auto &value: projection.mean) {
        in >> value;
    }

    projection.components.resize(projection.output_dimension, Vector(projection.raw_dimension));
    for (std::size_t row = 0; row < projection.output_dimension; ++row) {
        std::size_t index = 0;
        in >> label >> index;
        if (label != "component" || index != row) {
            throw std::runtime_error("Tiptoe PCA projection component row mismatch: " + path);
        }
        for (auto &value: projection.components[row]) {
            in >> value;
        }
    }
    if (!in) {
        throw std::runtime_error("failed while reading Tiptoe PCA projection: " + path);
    }
    return projection;
}

const PcaProjection &tiptoe_projection() {
    static PcaProjection projection = [] {
        std::string path = env_or("PIGEON_TIPTOE_PCA_PATH", "");
        if (path.empty()) {
            throw std::runtime_error(
                    "PIGEON_TIPTOE_PCA_PATH is required when PIGEON_USE_TIPTOE_EMBEDDING=ON");
        }
        return load_projection_file(path);
    }();
    return projection;
}

Vector project_tiptoe_embedding(const Vector &raw, std::size_t output_dimension) {
    const auto &projection = tiptoe_projection();
    if (raw.size() != projection.raw_dimension) {
        throw std::runtime_error("raw Tiptoe embedding dimension mismatch");
    }
    if (output_dimension != projection.output_dimension) {
        throw std::runtime_error("Pigeon embedding dimension is " +
                                 std::to_string(output_dimension) +
                                 " but Tiptoe PCA projection outputs " +
                                 std::to_string(projection.output_dimension));
    }

    Vector centered(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        centered[i] = raw[i] - projection.mean[i];
    }

    Vector projected(output_dimension, 0.0);
    for (std::size_t row = 0; row < output_dimension; ++row) {
        double value = 0.0;
        for (std::size_t col = 0; col < raw.size(); ++col) {
            value += projection.components[row][col] * centered[col];
        }
        projected[row] = value;
    }
    normalize_in_place(projected);
    return projected;
}

#endif

} // namespace

EmbeddingModel::EmbeddingModel(std::size_t dimension) : dimension_(dimension) {
    if (dimension_ == 0) {
        throw std::invalid_argument("embedding dimension must be positive");
    }
}

Vector EmbeddingModel::embed(const std::string &text) const {
    auto cached = cache_.find(text);
    if (cached != cache_.end()) {
        return cached->second;
    }

    Vector vector;
    if (try_precomputed_embedding(text, dimension_, vector)) {
        cache_.emplace(text, vector);
        return vector;
    }

    if (precomputed_embeddings_configured()) {
        throw std::runtime_error(
                "text was not found in precomputed embeddings; regenerate the .emb.txt file "
                "with the same corpus/query text and --max-text-chars setting, or unset "
                "PIGEON_PRECOMPUTED_EMBEDDINGS_PATH to allow runtime Tiptoe embedding. text='"
                + preview_text(text) + "'");
    }

#ifdef PIGEON_USE_TIPTOE_EMBEDDING
    vector = project_tiptoe_embedding(run_tiptoe_embedding_script(text), dimension_);
#else
    vector = Vector(dimension_, 0.0);
    auto tokens = tokenize(text);
    std::vector<std::string> features = tokens;
    for (std::size_t i = 1; i < tokens.size(); ++i) {
        features.push_back(tokens[i - 1] + "_" + tokens[i]);
    }

    for (const auto &feature: features) {
        auto digest = fnv1a64(feature);
        std::size_t index = digest % dimension_;
        double sign = ((digest >> 8U) & 1U) == 0 ? 1.0 : -1.0;
        vector[index] += sign;
    }

    normalize_in_place(vector);
#endif
    cache_.emplace(text, vector);
    return vector;
}

std::size_t EmbeddingModel::dimension() const {
    return dimension_;
}

std::string EmbeddingModel::backend_name() const {
    return compiled_embedding_mode();
}

double similarity(const Vector &left, const Vector &right) {
    if (left.size() != right.size()) {
        throw std::invalid_argument("vector dimension mismatch");
    }
    double left_norm = norm(left);
    double right_norm = norm(right);
    if (left_norm == 0.0 || right_norm == 0.0) {
        return 0.0;
    }
    double dot = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        dot += left[i] * right[i];
    }
    return dot / (left_norm * right_norm);
}

std::size_t nearest_centroid(const Vector &query, const std::vector<Vector> &centroids) {
    if (centroids.empty()) {
        throw std::invalid_argument("no centroids available");
    }
#ifdef PIGEON_USE_FAISS
    std::vector<float> centroid_data = flatten_float_vectors(centroids);
    std::vector<float> query_data = to_float_vector(query);
    faiss::IndexFlatIP index(static_cast<int>(query.size()));
    index.add(static_cast<faiss::idx_t>(centroids.size()), centroid_data.data());
    faiss::idx_t nearest = 0;
    float score = 0.0F;
    index.search(1, query_data.data(), 1, &score, &nearest);
    return static_cast<std::size_t>(nearest);
#else
    std::size_t best = 0;
    double best_score = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < centroids.size(); ++i) {
        double score = similarity(query, centroids[i]);
        if (score > best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
#endif
}

ClusterIndex::ClusterIndex(std::size_t cluster_count, std::size_t embedding_dimension)
        : cluster_count_(cluster_count),
          embedding_dimension_(embedding_dimension),
          embedding_model_(embedding_dimension),
          clusters_(cluster_count),
          centroids_(cluster_count, Vector(embedding_dimension, 0.0)),
          centroids_initialized_(false) {
    if (cluster_count_ == 0) {
        throw std::invalid_argument("cluster count must be positive");
    }
}

std::pair<std::size_t, Vector> ClusterIndex::ClusterInsert(const std::string &id_i, const std::string &md_i) {
    if (vectors_.count(id_i) != 0) {
        throw std::runtime_error("duplicate content id: " + id_i);
    }
    Vector v_i = embedding_model_.embed(md_i);
    vectors_[id_i] = v_i;

    if (!centroids_initialized_) {
        return {kInvalidIndex, v_i};
    }

    std::size_t cid_i = first_empty_cluster();
    if (cid_i == cluster_count_) {
        cid_i = nearest_cluster(v_i);
    }
    assign(id_i, cid_i);
    return {cid_i, v_i};
}

std::vector<Vector> ClusterIndex::RequestCentroids() const {
    return centroids_;
}

std::vector<std::string> ClusterIndex::ids_in_cluster(std::size_t cid_i) const {
    if (cid_i >= clusters_.size()) {
        throw std::out_of_range("cluster id out of range");
    }
    return clusters_[cid_i];
}

const Vector &ClusterIndex::vector_for(const std::string &id_i) const {
    auto iter = vectors_.find(id_i);
    if (iter == vectors_.end()) {
        throw std::out_of_range("unknown vector id: " + id_i);
    }
    return iter->second;
}

const EmbeddingModel &ClusterIndex::embedding_model() const {
    return embedding_model_;
}

bool ClusterIndex::has_centroids() const {
    return centroids_initialized_;
}

std::size_t ClusterIndex::cluster_count() const {
    return cluster_count_;
}

std::size_t ClusterIndex::cluster_size(std::size_t cid_i) const {
    if (cid_i >= clusters_.size()) {
        throw std::out_of_range("cluster id out of range");
    }
    return clusters_[cid_i].size();
}

std::vector<std::size_t> ClusterIndex::non_empty_clusters() const {
    std::vector<std::size_t> result;
    for (std::size_t cid = 0; cid < clusters_.size(); ++cid) {
        if (!clusters_[cid].empty()) {
            result.push_back(cid);
        }
    }
    return result;
}

void ClusterIndex::Recluster(std::size_t iterations) {
    if (vectors_.empty()) {
        return;
    }
    std::vector<std::string> ids;
    ids.reserve(vectors_.size());
    for (const auto &entry: vectors_) {
        ids.push_back(entry.first);
    }
    std::sort(ids.begin(), ids.end());

#ifdef PIGEON_USE_FAISS
    std::vector<Vector> ordered_vectors;
    ordered_vectors.reserve(ids.size());
    for (const auto &id: ids) {
        ordered_vectors.push_back(vectors_.at(id));
    }
    std::vector<float> training_set = flatten_float_vectors(ordered_vectors);
    std::size_t active_cluster_count = std::min(cluster_count_, ids.size());

    faiss::Clustering clustering(
            static_cast<int>(embedding_dimension_),
            static_cast<int>(active_cluster_count));
    clustering.niter = static_cast<int>(std::max<std::size_t>(iterations, 1));
    clustering.spherical = true;
    faiss::IndexFlatIP quantizer(static_cast<int>(embedding_dimension_));
    clustering.train(
            static_cast<faiss::idx_t>(ids.size()),
            training_set.data(),
            quantizer);

    centroids_.assign(cluster_count_, Vector(embedding_dimension_, 0.0));
    for (std::size_t cid = 0; cid < active_cluster_count; ++cid) {
        centroids_[cid] = from_float_slice(
                clustering.centroids,
                cid * embedding_dimension_,
                embedding_dimension_);
        normalize_in_place(centroids_[cid]);
    }

    clusters_.assign(cluster_count_, {});
    assignments_.clear();
    std::vector<faiss::idx_t> nearest(ids.size());
    std::vector<float> distances(ids.size());
    quantizer.reset();
    quantizer.add(
            static_cast<faiss::idx_t>(active_cluster_count),
            clustering.centroids.data());
    quantizer.search(
            static_cast<faiss::idx_t>(ids.size()),
            training_set.data(),
            1,
            distances.data(),
            nearest.data());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::size_t cid = static_cast<std::size_t>(nearest[i]);
        clusters_[cid].push_back(ids[i]);
        assignments_[ids[i]] = cid;
    }
#else
    for (std::size_t i = 0; i < cluster_count_; ++i) {
        centroids_[i] = i < ids.size() ? vectors_.at(ids[i]) : Vector(embedding_dimension_, 0.0);
    }

    for (std::size_t iter = 0; iter < iterations; ++iter) {
        std::vector<std::vector<std::string>> next(cluster_count_);
        for (const auto &id: ids) {
            next[nearest_cluster(vectors_.at(id))].push_back(id);
        }
        clusters_ = std::move(next);
        recompute_centroids();
    }

    assignments_.clear();
    for (std::size_t cid = 0; cid < clusters_.size(); ++cid) {
        for (const auto &id: clusters_[cid]) {
            assignments_[id] = cid;
        }
    }
#endif
    centroids_initialized_ = true;
}

std::size_t ClusterIndex::first_empty_cluster() const {
    for (std::size_t cid = 0; cid < clusters_.size(); ++cid) {
        if (clusters_[cid].empty()) {
            return cid;
        }
    }
    return cluster_count_;
}

std::size_t ClusterIndex::nearest_cluster(const Vector &vector) const {
#ifdef PIGEON_USE_FAISS
    std::vector<float> centroid_data = flatten_float_vectors(centroids_);
    std::vector<float> query_data = to_float_vector(vector);
    faiss::IndexFlatIP index(static_cast<int>(embedding_dimension_));
    index.add(static_cast<faiss::idx_t>(centroids_.size()), centroid_data.data());
    faiss::idx_t nearest = 0;
    float score = 0.0F;
    index.search(1, query_data.data(), 1, &score, &nearest);
    return static_cast<std::size_t>(nearest);
#else
    return nearest_centroid(vector, centroids_);
#endif
}

void ClusterIndex::assign(const std::string &id_i, std::size_t cid_i) {
    auto &cluster = clusters_[cid_i];
    cluster.push_back(id_i);
    assignments_[id_i] = cid_i;
    recompute_centroid(cid_i);
}

void ClusterIndex::recompute_centroid(std::size_t cid_i) {
    if (cid_i >= cluster_count_) {
        throw std::out_of_range("cluster id out of range");
    }
    if (clusters_[cid_i].empty()) {
        centroids_[cid_i] = Vector(embedding_dimension_, 0.0);
        return;
    }

    Vector centroid(embedding_dimension_, 0.0);
    for (const auto &id: clusters_[cid_i]) {
        const Vector &vector = vectors_.at(id);
        for (std::size_t d = 0; d < embedding_dimension_; ++d) {
            centroid[d] += vector[d];
        }
    }
    for (auto &value: centroid) {
        value /= static_cast<double>(clusters_[cid_i].size());
    }
    normalize_in_place(centroid);
    centroids_[cid_i] = std::move(centroid);
}

void ClusterIndex::recompute_centroids() {
    for (std::size_t cid = 0; cid < cluster_count_; ++cid) {
        recompute_centroid(cid);
    }
}

} // namespace pigeon
