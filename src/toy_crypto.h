#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "models.h"

namespace pigeon::crypto {

struct GroupParams {
    std::uint64_t p = 4294967291ULL;
    std::uint64_t generator = 3;
};

struct SigningKey {
    std::uint64_t k = 0;
    GroupParams pp;
};

struct VerificationKey {
    std::uint64_t y = 0;
    GroupParams pp;
};

struct TokenSeed {
    std::string t;
    std::uint64_t T = 0;
};

struct BlindedToken {
    std::uint64_t T_tilde = 0;
};

struct BlindResult {
    TokenSeed token;
    BlindedToken blinded;
    std::uint64_t r_inv = 0;
};

struct BatchBlindSignature {
    std::vector<std::uint64_t> Q;
    std::string proof;
    std::string md;
};

struct AdmissionCredential {
    std::string t;
    std::uint64_t W = 0;
};

struct RedemptionRequest {
    std::string t;
    std::string scope;
    std::string nonce;
    std::string mac;
};

struct OprfBlindedInput {
    std::uint64_t blinded = 0;
};

struct OprfBlindState {
    std::string x_i;
    std::uint64_t r_inv = 0;
    GroupParams pp;
};

struct OprfBlindResult {
    OprfBlindState state;
    OprfBlindedInput blinded_input;
};

struct OprfSecretKey {
    std::uint64_t k_oprf = 0;
    GroupParams pp;
};

struct DerivedKey {
    std::string id_i;
    std::string ID_S_i;
    int nu_i = 0;
    Bytes rho_i;
    std::uint64_t oprf_output = 0;
};

class OprfServer {
public:
    explicit OprfServer(int lambda_bits = 128);

    std::uint64_t Evaluate(const OprfBlindedInput &input) const;
    const GroupParams &params() const;

private:
    OprfSecretKey sk_;
};

Bytes random_bytes(std::size_t length);
std::string random_hex(std::size_t byte_length);
Bytes bytes_from_string(const std::string &value);
std::string string_from_bytes(const Bytes &value);

Ciphertext Encrypt(const Bytes &key, const Bytes &plaintext, const Bytes &aad = {});
Ciphertext EncryptString(const Bytes &key, const std::string &plaintext, const Bytes &aad = {});
Bytes Decrypt(const Bytes &key, const Ciphertext &ciphertext, const Bytes &aad = {});
Bytes GenerateContentKey(std::size_t byte_length = 32);
std::string GeneratePassword(std::size_t byte_length = 24);

SigningKey GenerateSigningKey(const GroupParams &pp);
VerificationKey MakeVerificationKey(const SigningKey &sk);
TokenSeed TokenGen(const GroupParams &pp);
BlindResult Blind(const TokenSeed &token, const GroupParams &pp);
BatchBlindSignature Sign(const SigningKey &sk, const std::vector<BlindedToken> &tokens, const std::string &md);
bool Verify(const VerificationKey &pk,
            const std::vector<BlindedToken> &tokens,
            const BatchBlindSignature &signature,
            const std::string &md);
std::vector<AdmissionCredential> Unblind(const VerificationKey &pk,
                                         const BatchBlindSignature &signature,
                                         const std::vector<BlindResult> &blind_results,
                                         const std::string &md);
RedemptionRequest BuildRedemptionRequest(const AdmissionCredential &credential, const std::string &scope);
Authorization TokenRedeem(const SigningKey &sk,
                           const RedemptionRequest &request,
                           std::set<std::string> &spent_tokens,
                           int ttl_seconds);

DerivedKey DeriveKey(const std::string &pw_i,
                     const std::string &id_i,
                     const std::string &ID_S_i,
                     int nu_i,
                     const std::function<std::uint64_t(const OprfBlindedInput &)> &evaluate,
                     const GroupParams &pp);

Bytes make_payload_aad(const std::string &id_i, const std::string &md_i, const std::string &ID_S_i, int nu_i);
Bytes make_wrap_aad(const std::string &id_i, const std::string &ID_S_i, int nu_i);

} // namespace pigeon::crypto
