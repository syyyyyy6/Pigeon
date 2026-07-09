#include "batch_pir_backend.h"

#ifdef PIGEON_USE_VECTOR_BATCH_PIR
#include "batchpirclient.h"
#include "batchpirserver.h"
#include "src/utils.h"
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace pigeon {

namespace {

constexpr std::uint32_t kRecordMagic = 0x50495231U; // PIR1
constexpr std::uint32_t kPayloadMagic = 0x504C4431U; // PLD1
constexpr std::size_t kMinimumEntrySize = 32;

void write_u32(Bytes &out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

std::uint32_t read_u32(const Bytes &input, std::size_t &offset) {
    if (offset + 4 > input.size()) {
        throw std::runtime_error("truncated Batch-PIR record");
    }
    std::uint32_t value = static_cast<std::uint32_t>(input[offset]) |
                          (static_cast<std::uint32_t>(input[offset + 1]) << 8U) |
                          (static_cast<std::uint32_t>(input[offset + 2]) << 16U) |
                          (static_cast<std::uint32_t>(input[offset + 3]) << 24U);
    offset += 4;
    return value;
}

void write_bytes(Bytes &out, const Bytes &value) {
    if (value.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("Batch-PIR field is too large");
    }
    write_u32(out, static_cast<std::uint32_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

Bytes read_bytes(const Bytes &input, std::size_t &offset) {
    std::uint32_t size = read_u32(input, offset);
    if (offset + size > input.size()) {
        throw std::runtime_error("truncated Batch-PIR byte field");
    }
    Bytes value(input.begin() + static_cast<std::ptrdiff_t>(offset),
                input.begin() + static_cast<std::ptrdiff_t>(offset + size));
    offset += size;
    return value;
}

void write_string(Bytes &out, const std::string &value) {
    Bytes bytes(value.begin(), value.end());
    write_bytes(out, bytes);
}

std::string read_string(const Bytes &input, std::size_t &offset) {
    Bytes bytes = read_bytes(input, offset);
    return std::string(bytes.begin(), bytes.end());
}

void write_ciphertext(Bytes &out, const Ciphertext &ciphertext) {
    write_bytes(out, ciphertext.nonce);
    write_bytes(out, ciphertext.body);
    write_bytes(out, ciphertext.tag);
}

Ciphertext read_ciphertext(const Bytes &input, std::size_t &offset) {
    Ciphertext ciphertext;
    ciphertext.nonce = read_bytes(input, offset);
    ciphertext.body = read_bytes(input, offset);
    ciphertext.tag = read_bytes(input, offset);
    return ciphertext;
}

void write_total_size(Bytes &out) {
    if (out.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("serialized Batch-PIR entry is too large");
    }
    std::uint32_t total = static_cast<std::uint32_t>(out.size());
    out[0] = static_cast<std::uint8_t>(total & 0xFFU);
    out[1] = static_cast<std::uint8_t>((total >> 8U) & 0xFFU);
    out[2] = static_cast<std::uint8_t>((total >> 16U) & 0xFFU);
    out[3] = static_cast<std::uint8_t>((total >> 24U) & 0xFFU);
}

Bytes serialize_record(const StoredRecord &record) {
    Bytes out;
    write_u32(out, 0);
    write_u32(out, kRecordMagic);
    write_string(out, record.id_i);
    write_string(out, record.md_i);
    write_ciphertext(out, record.C_i);
    write_ciphertext(out, record.W_i);
    write_string(out, record.ID_S_i);
    write_u32(out, static_cast<std::uint32_t>(record.nu_i));
    write_total_size(out);
    return out;
}

StoredRecord deserialize_record(const std::vector<unsigned char> &entry) {
    Bytes input(entry.begin(), entry.end());
    std::size_t offset = 0;
    std::uint32_t total = read_u32(input, offset);
    if (total < 8 || total > input.size()) {
        throw std::runtime_error("invalid Batch-PIR record length");
    }
    input.resize(total);

    std::uint32_t magic = read_u32(input, offset);
    if (magic != kRecordMagic) {
        throw std::runtime_error("invalid Batch-PIR record magic");
    }

    StoredRecord record;
    record.id_i = read_string(input, offset);
    record.md_i = read_string(input, offset);
    record.C_i = read_ciphertext(input, offset);
    record.W_i = read_ciphertext(input, offset);
    record.ID_S_i = read_string(input, offset);
    record.nu_i = static_cast<int>(read_u32(input, offset));
    return record;
}

Bytes serialize_payload_record(const PirPayloadRecord &record) {
    Bytes out;
    write_u32(out, 0);
    write_u32(out, kPayloadMagic);
    write_string(out, record.id_i);
    write_bytes(out, record.payload);
    write_total_size(out);
    return out;
}

PirPayloadRecord deserialize_payload_record(const std::vector<unsigned char> &entry) {
    Bytes input(entry.begin(), entry.end());
    std::size_t offset = 0;
    std::uint32_t total = read_u32(input, offset);
    if (total < 8 || total > input.size()) {
        throw std::runtime_error("invalid Batch-PIR payload length");
    }
    input.resize(total);

    std::uint32_t magic = read_u32(input, offset);
    if (magic != kPayloadMagic) {
        throw std::runtime_error("invalid Batch-PIR payload magic");
    }

    PirPayloadRecord record;
    record.id_i = read_string(input, offset);
    record.payload = read_bytes(input, offset);
    return record;
}

std::string serialized_entry_id(const std::vector<unsigned char> &entry) {
    Bytes input(entry.begin(), entry.end());
    std::size_t offset = 0;
    std::uint32_t total = read_u32(input, offset);
    if (total < 8 || total > input.size()) {
        throw std::runtime_error("invalid Batch-PIR entry length");
    }
    input.resize(total);

    std::uint32_t magic = read_u32(input, offset);
    if (magic != kRecordMagic && magic != kPayloadMagic) {
        throw std::runtime_error("invalid Batch-PIR entry magic");
    }
    return read_string(input, offset);
}

std::string serialized_entry_id_from_bytes(const Bytes &entry) {
    return serialized_entry_id(std::vector<unsigned char>(entry.begin(), entry.end()));
}

class ScopedCoutSilencer {
public:
    ScopedCoutSilencer() : old_(std::cout.rdbuf(sink_.rdbuf())) {
    }

    ~ScopedCoutSilencer() {
        std::cout.rdbuf(old_);
    }

private:
    std::ostringstream sink_;
    std::streambuf *old_;
};

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::vector<Bytes> vectorized_batch_pir_fetch_serialized(
        const std::vector<Bytes> &records,
        const std::vector<std::size_t> &positions,
        ProtocolPhaseTimings *timings) {
    if (positions.empty()) {
        return {};
    }

    for (auto position: positions) {
        if (position >= records.size()) {
            throw std::out_of_range("cluster-local Batch-PIR position out of range");
        }
    }

#ifndef PIGEON_USE_VECTOR_BATCH_PIR
    auto answer_start = Clock::now();
    std::vector<Bytes> direct;
    direct.reserve(positions.size());
    for (auto position: positions) {
        direct.push_back(records[position]);
    }
    if (timings != nullptr) {
        timings->bb_answer_ms += elapsed_ms(answer_start, Clock::now());
    }
    return direct;
#else
    std::vector<std::size_t> unique_positions;
    unique_positions.reserve(positions.size());
    std::unordered_set<std::size_t> seen_positions;
    seen_positions.reserve(positions.size());
    for (auto position: positions) {
        if (seen_positions.insert(position).second) {
            unique_positions.push_back(position);
        }
    }

    std::size_t entry_size = kMinimumEntrySize;
    for (const auto &record_bytes: records) {
        entry_size = std::max(entry_size, record_bytes.size());
    }

    RawDB rawdb;
    rawdb.reserve(records.size());
    for (const auto &record_bytes: records) {
        std::vector<unsigned char> entry(entry_size, 0);
        std::copy(record_bytes.begin(), record_bytes.end(), entry.begin());
        rawdb.push_back(std::move(entry));
    }

    std::vector<std::uint64_t> batch;
    batch.reserve(unique_positions.size());
    for (auto position: unique_positions) {
        batch.push_back(static_cast<std::uint64_t>(position));
    }

    std::unordered_map<std::size_t, std::string> expected_id_by_position;
    for (auto position: unique_positions) {
        expected_id_by_position[position] = serialized_entry_id_from_bytes(records[position]);
    }

    std::cout << "[BatchPIR] cluster_records=" << rawdb.size()
              << ", batch=" << batch.size()
              << ", entry_size=" << entry_size << " bytes"
              << std::endl;

    ScopedCoutSilencer silence;
    auto answer_start = Clock::now();
    auto encryption_params = utils::create_encryption_parameters();
    BatchPirParams params(
            static_cast<int>(batch.size()),
            rawdb.size(),
            entry_size,
            encryption_params);

    BatchPIRServer server(params, rawdb);
    if (timings != nullptr) {
        timings->bb_answer_ms += elapsed_ms(answer_start, Clock::now());
    }

    auto query_start = Clock::now();
    BatchPIRClient client(params);
    client.set_map(server.get_hash_map());
    server.set_client_keys(0, client.get_public_keys());
    auto queries = client.create_queries(batch);
    if (timings != nullptr) {
        timings->bpir_query_generation_ms += elapsed_ms(query_start, Clock::now());
    }

    answer_start = Clock::now();
    PIRResponseList response = server.generate_response(0, queries);
    if (timings != nullptr) {
        timings->bb_answer_ms += elapsed_ms(answer_start, Clock::now());
    }

    auto decode_start = Clock::now();
    auto decoded_entries = client.decode_responses_chunks(response);
    std::unordered_map<std::string, Bytes> decoded_by_id;
    for (const auto &server_entries: decoded_entries) {
        for (const auto &entry: server_entries) {
            try {
                std::string id = serialized_entry_id(entry);
                decoded_by_id[id] = Bytes(entry.begin(), entry.end());
            } catch (const std::runtime_error &) {
                // Default cuckoo buckets decode to padding entries, not records.
            }
        }
    }

    std::vector<Bytes> result;
    result.reserve(positions.size());
    for (auto position: positions) {
        const auto &expected_id = expected_id_by_position.at(position);
        auto iter = decoded_by_id.find(expected_id);
        if (iter == decoded_by_id.end()) {
            throw std::runtime_error("Batch-PIR response did not contain local position " +
                                     std::to_string(position));
        }
        result.push_back(iter->second);
    }
    if (timings != nullptr) {
        timings->client_decode_ms += elapsed_ms(decode_start, Clock::now());
    }
    return result;
#endif
}

} // namespace

std::vector<StoredRecord> vectorized_batch_pir_fetch(
        const std::vector<StoredRecord> &records,
        const std::vector<std::size_t> &positions,
        ProtocolPhaseTimings *timings) {
    std::vector<Bytes> serialized;
    serialized.reserve(records.size());
    for (const auto &record: records) {
        serialized.push_back(serialize_record(record));
    }

    auto entries = vectorized_batch_pir_fetch_serialized(serialized, positions, timings);
    std::vector<StoredRecord> result;
    result.reserve(entries.size());
    for (const auto &entry: entries) {
        result.push_back(deserialize_record(std::vector<unsigned char>(entry.begin(), entry.end())));
    }
    return result;
}

std::vector<PirPayloadRecord> vectorized_batch_pir_fetch_payloads(
        const std::vector<PirPayloadRecord> &records,
        const std::vector<std::size_t> &positions,
        ProtocolPhaseTimings *timings) {
    std::vector<Bytes> serialized;
    serialized.reserve(records.size());
    for (const auto &record: records) {
        serialized.push_back(serialize_payload_record(record));
    }

    auto entries = vectorized_batch_pir_fetch_serialized(serialized, positions, timings);
    std::vector<PirPayloadRecord> result;
    result.reserve(entries.size());
    for (const auto &entry: entries) {
        result.push_back(deserialize_payload_record(std::vector<unsigned char>(entry.begin(), entry.end())));
    }
    return result;
}

} // namespace pigeon