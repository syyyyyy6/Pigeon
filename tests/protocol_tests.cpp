#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "benchmark.h"
#include "retriever.h"
#include "sender.h"
#include "service_provider.h"

#ifdef PIGEON_USE_VECTOR_BATCH_PIR
#include "src/utils.h"
#endif

using namespace pigeon;

namespace {

std::uint64_t fnv1a64(const std::string &data) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (auto ch: data) {
        hash ^= static_cast<unsigned char>(ch);
        hash *= 1099511628211ULL;
    }
    return hash;
}

void set_env_var(const std::string &name, const std::string &value) {
#ifdef _WIN32
    _putenv_s(name.c_str(), value.c_str());
#else
    setenv(name.c_str(), value.c_str(), 1);
#endif
}

Vector basis_vector(std::size_t axis) {
    Vector vector(Params::embedding_dimension, 0.0);
    vector[axis % Params::embedding_dimension] = 1.0;
    return vector;
}

void write_embedding_row(std::ofstream &out, const std::string &text, const Vector &vector) {
    out << std::hex << std::setw(16) << std::setfill('0') << fnv1a64(text) << std::dec;
    out << std::setprecision(12);
    for (double value: vector) {
        out << ' ' << value;
    }
    out << '\n';
}

void configure_protocol_test_embeddings() {
    static bool configured = false;
    if (configured) {
        return;
    }

    const auto path = std::filesystem::temp_directory_path() / "pigeon_protocol_test_embeddings.txt";
    std::ofstream out(path);
    if (!out) {
        throw std::runtime_error("failed to create protocol test embeddings");
    }
    out << "PIGEON_EMBEDDINGS " << Params::embedding_dimension << '\n';

    auto items = make_demo_items();
    for (std::size_t i = 0; i < items.size(); ++i) {
        write_embedding_row(out, items[i].metadata, basis_vector(i));
    }
    write_embedding_row(out, "private video retrieval with pir", basis_vector(0));
    out.close();

    set_env_var("PIGEON_PRECOMPUTED_EMBEDDINGS_PATH", path.string());
    configured = true;
}

} // namespace

void test_end_to_end_recovery() {
    configure_protocol_test_embeddings();
    auto items = make_demo_items();

    ServiceProvider sp;
    BulletinBoard bb(3, Params::embedding_dimension);
    Sender sender("sender-sun", sp, bb);
    Retriever retriever("retriever-yang", sp, bb);
    retriever.RegisterSender(sender);

    sender.Registration(items.size());
    retriever.Registration(1);
    for (const auto &item: items) {
        sender.Upload(item.id, item.metadata, item.plaintext);
    }

    auto retrieval = retriever.Retrieve("private video retrieval with pir", 2);
    assert(!retrieval.cand.empty());
    auto recovered = retriever.PasswordRecovery(retrieval.cand.front());
    assert(recovered.candidate.id_i == "msg-001");
    assert(recovered.receipt.ID_S_t == "sender-sun");
    assert(recovered.receipt.nu_t == recovered.candidate.nu_i);
    assert(crypto::string_from_bytes(recovered.plaintext).find("PIR and semantic embeddings") != std::string::npos);
    assert(sender.payment_count() == 1);
}

void test_wrong_password_fails() {
    configure_protocol_test_embeddings();
    auto items = make_demo_items();

    ServiceProvider sp;
    BulletinBoard bb(3, Params::embedding_dimension);
    Sender sender("sender-sun", sp, bb);
    Retriever retriever("retriever-yang", sp, bb);
    retriever.RegisterSender(sender);

    sender.Registration(items.size());
    retriever.Registration(1);
    for (const auto &item: items) {
        sender.Upload(item.id, item.metadata, item.plaintext);
    }

    auto retrieval = retriever.Retrieve("private video retrieval with pir", 2);
    bool failed = false;
    try {
        (void) retriever.RecoverContent(retrieval.cand.front(), "wrong-password");
    } catch (const std::runtime_error &) {
        failed = true;
    }
    assert(failed);
}

void test_compact_payload_fetch() {
    configure_protocol_test_embeddings();
    auto items = make_demo_items();

    ServiceProvider sp;
    BulletinBoard bb(3, Params::embedding_dimension);
    Sender sender("sender-sun", sp, bb);
    Retriever retriever("retriever-yang", sp, bb);
    retriever.RegisterSender(sender);

    sender.Registration(items.size());
    retriever.Registration(1);
    for (const auto &item: items) {
        sender.Upload(item.id, item.metadata, item.plaintext);
    }

    auto retrieval = retriever.RetrievePayload(
            "private video retrieval with pir",
            1,
            PirPayloadMode::Metadata,
            32);
    assert(retrieval.payloads.size() == 1);
    assert(retrieval.payloads.front().id_i == "msg-001");
    assert(retrieval.payloads.front().payload.size() == 32);
}

void test_compact_payload_batch_fetch() {
    configure_protocol_test_embeddings();
    auto items = make_demo_items();

    ServiceProvider sp;
    BulletinBoard bb(3, Params::embedding_dimension);
    Sender sender("sender-sun", sp, bb);
    Retriever retriever("retriever-yang", sp, bb);
    retriever.RegisterSender(sender);

    sender.Registration(items.size());
    retriever.Registration(1);
    for (const auto &item: items) {
        sender.Upload(item.id, item.metadata, item.plaintext);
    }

    std::vector<std::string> queries = {
            "private video retrieval with pir",
            "private video retrieval with pir",
    };
    auto retrieval = retriever.RetrievePayloadBatch(
            queries,
            1,
            PirPayloadMode::Metadata,
            32);
    assert(retrieval.payloads.size() == 2);
    assert(retrieval.payloads[0].id_i == "msg-001");
    assert(retrieval.payloads[1].id_i == "msg-001");
    assert(retrieval.descriptor_count > 0);
}

void test_batch_pir_hash_map_key_is_unambiguous() {
#ifdef PIGEON_USE_VECTOR_BATCH_PIR
    assert(utils::batch_hash_map_key(1, 11) != utils::batch_hash_map_key(11, 1));
    assert(utils::hash_mod(1, 11, 1, 97) == utils::hash_mod(1, 11, 1, 97));
#endif
}

int main() {
    test_batch_pir_hash_map_key_is_unambiguous();
    test_end_to_end_recovery();
    test_wrong_password_fails();
    test_compact_payload_fetch();
    test_compact_payload_batch_fetch();
    std::cout << "Pigeon protocol tests passed." << std::endl;
    return 0;
}
