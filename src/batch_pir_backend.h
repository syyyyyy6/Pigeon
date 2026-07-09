#pragma once

#include <cstddef>
#include <vector>

#include "models.h"

namespace pigeon {

std::vector<StoredRecord> vectorized_batch_pir_fetch(
        const std::vector<StoredRecord> &records,
        const std::vector<std::size_t> &positions,
        ProtocolPhaseTimings *timings = nullptr);

std::vector<PirPayloadRecord> vectorized_batch_pir_fetch_payloads(
        const std::vector<PirPayloadRecord> &records,
        const std::vector<std::size_t> &positions,
        ProtocolPhaseTimings *timings = nullptr);

} // namespace pigeon