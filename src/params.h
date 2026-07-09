#pragma once

#include <cstddef>

namespace pigeon {

struct Params {
    static constexpr int lambda_bits = 128;
#ifdef PIGEON_USE_TIPTOE_EMBEDDING
    static constexpr std::size_t embedding_dimension = 192;
#else
    static constexpr std::size_t embedding_dimension = 32;
#endif
    static constexpr std::size_t default_cluster_count = 3;
    static constexpr std::size_t default_top_k = 2;
    static constexpr int auth_ttl_seconds = 300;
};

} // namespace pigeon
