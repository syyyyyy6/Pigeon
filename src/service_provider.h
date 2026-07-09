#pragma once

#include <set>
#include <string>
#include <vector>

#include "models.h"
#include "params.h"
#include "toy_crypto.h"

namespace pigeon {

class ServiceProvider {
public:
    explicit ServiceProvider(int lambda_bits = Params::lambda_bits);

    crypto::BatchBlindSignature Registration(const std::vector<crypto::BlindedToken> &blinded_tokens,
                                             bool challenge_ok = true,
                                             const std::string &md = "registration");
    Authorization TokenRedeem(const crypto::RedemptionRequest &request);

    const crypto::GroupParams &public_params() const;
    const crypto::VerificationKey &verification_key() const;

private:
    crypto::GroupParams pp_;
    crypto::SigningKey sk_;
    crypto::VerificationKey pk_;
    std::set<std::string> redeemed_tokens_;
};

class AdmissionWallet {
public:
    explicit AdmissionWallet(ServiceProvider &service_provider);

    std::vector<crypto::AdmissionCredential> Registration(std::size_t count, const std::string &md);
    crypto::RedemptionRequest MakeRedemptionRequest(const std::string &scope);
    std::size_t credential_count() const;

private:
    ServiceProvider &service_provider_;
    std::vector<crypto::AdmissionCredential> credentials_;
};

} // namespace pigeon
