#include "service_provider.h"

#include <stdexcept>

namespace pigeon {

ServiceProvider::ServiceProvider(int) {
    pp_ = crypto::GroupParams{};
    sk_ = crypto::GenerateSigningKey(pp_);
    pk_ = crypto::MakeVerificationKey(sk_);
}

crypto::BatchBlindSignature ServiceProvider::Registration(const std::vector<crypto::BlindedToken> &blinded_tokens,
                                                          bool challenge_ok,
                                                          const std::string &md) {
    if (!challenge_ok) {
        throw std::runtime_error("human-verification challenge failed");
    }
    return crypto::Sign(sk_, blinded_tokens, md);
}

Authorization ServiceProvider::TokenRedeem(const crypto::RedemptionRequest &request) {
    return crypto::TokenRedeem(sk_, request, redeemed_tokens_, Params::auth_ttl_seconds);
}

const crypto::GroupParams &ServiceProvider::public_params() const {
    return pp_;
}

const crypto::VerificationKey &ServiceProvider::verification_key() const {
    return pk_;
}

AdmissionWallet::AdmissionWallet(ServiceProvider &service_provider)
        : service_provider_(service_provider) {
}

std::vector<crypto::AdmissionCredential> AdmissionWallet::Registration(std::size_t count, const std::string &md) {
    std::vector<crypto::BlindResult> blind_results;
    std::vector<crypto::BlindedToken> blinded_tokens;
    blind_results.reserve(count);
    blinded_tokens.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        auto token = crypto::TokenGen(service_provider_.public_params());
        auto blind_result = crypto::Blind(token, service_provider_.public_params());
        blinded_tokens.push_back(blind_result.blinded);
        blind_results.push_back(blind_result);
    }

    auto signature = service_provider_.Registration(blinded_tokens, true, md);
    auto credentials = crypto::Unblind(service_provider_.verification_key(), signature, blind_results, md);
    credentials_.insert(credentials_.end(), credentials.begin(), credentials.end());
    return credentials;
}

crypto::RedemptionRequest AdmissionWallet::MakeRedemptionRequest(const std::string &scope) {
    if (credentials_.empty()) {
        throw std::runtime_error("no unused admission tokens in wallet");
    }
    auto credential = credentials_.front();
    credentials_.erase(credentials_.begin());
    return crypto::BuildRedemptionRequest(credential, scope);
}

std::size_t AdmissionWallet::credential_count() const {
    return credentials_.size();
}

} // namespace pigeon
