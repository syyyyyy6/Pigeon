#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "bulletin_board.h"
#include "models.h"
#include "sender.h"
#include "service_provider.h"

namespace pigeon {

class Retriever {
public:
    Retriever(std::string ID_R, ServiceProvider &service_provider, BulletinBoard &bulletin_board);

    void Registration(std::size_t admission_token_count);
    void RegisterSender(Sender &sender);
    RetrievalResult Retrieve(const std::string &Q, std::size_t k);
    RetrievalResult Retrieve(const std::string &Q, std::size_t L, std::size_t R);
    RetrievalResult Retrieval(const std::string &Q, std::size_t k);
    RetrievalResult Retrieval(const std::string &Q, std::size_t L, std::size_t R);
    PayloadRetrievalResult RetrievePayload(const std::string &Q,
                                           std::size_t k,
                                           PirPayloadMode mode,
                                           std::size_t payload_bytes);
    PayloadRetrievalResult RetrievePayload(const std::string &Q,
                                           std::size_t L,
                                           std::size_t R,
                                           PirPayloadMode mode,
                                           std::size_t payload_bytes);
    PayloadBatchRetrievalResult RetrievePayloadBatch(const std::vector<std::string> &queries,
                                                     std::size_t k,
                                                     PirPayloadMode mode,
                                                     std::size_t payload_bytes);
    PayloadBatchRetrievalResult RetrievePayloadBatch(const std::vector<std::string> &queries,
                                                     std::size_t L,
                                                     std::size_t R,
                                                     PirPayloadMode mode,
                                                     std::size_t payload_bytes);
    PasswordRecoveryResult PasswordRecovery(const StoredRecord &candidate);
    Bytes RecoverContent(const StoredRecord &candidate,
                         const std::string &pw_t,
                         ProtocolPhaseTimings *timings = nullptr);

    std::size_t wallet_size() const;

private:
    std::string ID_R_;
    ServiceProvider &service_provider_;
    BulletinBoard &bulletin_board_;
    AdmissionWallet wallet_;
    std::unordered_map<std::string, Sender *> sender_directory_;
};

} // namespace pigeon