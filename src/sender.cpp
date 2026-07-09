#include "sender.h"

#include <stdexcept>
#include <utility>

namespace pigeon {

PaymentResult PaymentProcessor::AnonymousPay(
        const std::string &ID_S_t,
        const std::string &id_t,
        int nu_t,
        const std::function<std::string(const std::string &, int)> &password_lookup) {
    auto pw_t = password_lookup(id_t, nu_t);
    PaymentReceipt receipt{crypto::random_hex(12), ID_S_t, id_t, nu_t, Clock::now()};
    ledger_.push_back(receipt);
    return PaymentResult{pw_t, receipt};
}

const std::vector<PaymentReceipt> &PaymentProcessor::ledger() const {
    return ledger_;
}

Sender::Sender(std::string ID_S_i, ServiceProvider &service_provider, BulletinBoard &bulletin_board)
        : ID_S_i_(std::move(ID_S_i)),
          service_provider_(service_provider),
          bulletin_board_(bulletin_board),
          wallet_(service_provider) {
}

void Sender::Registration(std::size_t admission_token_count) {
    wallet_.Registration(admission_token_count, "sender:" + ID_S_i_);
}

UploadResult Sender::Upload(const std::string &id_i,
                            const std::string &md_i,
                            const std::string &M_i,
                            const std::string &ID_S_i) {
    std::string sender_id = ID_S_i.empty() ? ID_S_i_ : ID_S_i;
    if (sender_id != ID_S_i_) {
        throw std::runtime_error("uploaded Sender identity must match this Sender endpoint");
    }

    auto request = wallet_.MakeRedemptionRequest("upload");
    Authorization auth = service_provider_.TokenRedeem(request);

    int nu_i = 0;
    std::string pw_i = crypto::GeneratePassword();
    Bytes K_i = crypto::GenerateContentKey();
    auto C_i = crypto::EncryptString(K_i, M_i, crypto::make_payload_aad(id_i, md_i, sender_id, nu_i));

    auto derived = crypto::DeriveKey(
            pw_i,
            id_i,
            sender_id,
            nu_i,
            [this](const crypto::OprfBlindedInput &input) {
                return bulletin_board_.OPRFEvaluate(input);
            },
            bulletin_board_.oprf_public_params());

    auto W_i = crypto::Encrypt(derived.rho_i, K_i, crypto::make_wrap_aad(id_i, sender_id, nu_i));
    StoredRecord record{id_i, md_i, C_i, W_i, sender_id, nu_i};
    password_store_[key_for(id_i, nu_i)] = pw_i;
    auto placement = bulletin_board_.StoreRecord(record, &auth);
    return UploadResult{record, placement.cid_i, placement.ell_i, placement.v_i};
}

PaymentResult Sender::AnonymousPay(const std::string &id_t, int nu_t) {
    return payment_processor_.AnonymousPay(
            ID_S_i_,
            id_t,
            nu_t,
            [this](const std::string &id, int version) {
                return ReleasePassword(id, version);
            });
}

std::string Sender::ReleasePassword(const std::string &id_t, int nu_t) const {
    auto iter = password_store_.find(key_for(id_t, nu_t));
    if (iter == password_store_.end()) {
        throw std::runtime_error("no password registered for sender=" + ID_S_i_ + ", id=" + id_t);
    }
    return iter->second;
}

const std::string &Sender::id() const {
    return ID_S_i_;
}

std::size_t Sender::wallet_size() const {
    return wallet_.credential_count();
}

std::size_t Sender::payment_count() const {
    return payment_processor_.ledger().size();
}

std::string Sender::key_for(const std::string &id_i, int nu_i) {
    return id_i + "|" + std::to_string(nu_i);
}

} // namespace pigeon
