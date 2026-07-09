#include "toy_crypto.h"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>

namespace pigeon {

std::string Ciphertext::short_hex(std::size_t prefix_bytes) const {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    const std::size_t count = std::min(prefix_bytes, body.size());
    for (std::size_t i = 0; i < count; ++i) {
        out << std::setw(2) << static_cast<int>(body[i]);
    }
    if (body.size() > prefix_bytes) {
        out << "...";
    }
    return out.str();
}

} // namespace pigeon

namespace pigeon::crypto {

namespace {

std::mt19937_64 &rng() {
    static std::mt19937_64 engine([] {
        std::random_device rd;
        const auto now = static_cast<std::uint64_t>(
                std::chrono::high_resolution_clock::now().time_since_epoch().count());
        return (static_cast<std::uint64_t>(rd()) << 32U) ^ rd() ^ now;
    }());
    return engine;
}

std::uint64_t fnv1a64(const Bytes &data) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (auto byte: data) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::uint64_t fnv1a64(const std::string &data) {
    return fnv1a64(Bytes(data.begin(), data.end()));
}

std::uint64_t mix64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27U)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31U);
}

Bytes derive_bytes(const Bytes &seed, std::size_t length) {
    Bytes out;
    out.reserve(length);
    std::uint64_t base = fnv1a64(seed);
    std::uint64_t counter = 0;
    while (out.size() < length) {
        std::uint64_t block = mix64(base ^ counter++);
        for (int i = 0; i < 8 && out.size() < length; ++i) {
            out.push_back(static_cast<std::uint8_t>((block >> (i * 8)) & 0xffU));
        }
    }
    return out;
}

Bytes concat(const Bytes &a, const Bytes &b) {
    Bytes out = a;
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

std::uint64_t pow_mod(std::uint64_t base, std::uint64_t exponent, std::uint64_t modulus) {
    std::uint64_t result = 1;
    base %= modulus;
    while (exponent > 0) {
        if (exponent & 1ULL) {
            result = (result * base) % modulus;
        }
        base = (base * base) % modulus;
        exponent >>= 1ULL;
    }
    return result;
}

std::int64_t egcd(std::int64_t a, std::int64_t b, std::int64_t &x, std::int64_t &y) {
    if (b == 0) {
        x = 1;
        y = 0;
        return a;
    }
    std::int64_t x1 = 0;
    std::int64_t y1 = 0;
    std::int64_t d = egcd(b, a % b, x1, y1);
    x = y1;
    y = x1 - y1 * (a / b);
    return d;
}

std::uint64_t mod_inverse(std::uint64_t value, std::uint64_t modulus) {
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t d = egcd(static_cast<std::int64_t>(value), static_cast<std::int64_t>(modulus), x, y);
    if (d != 1) {
        throw std::runtime_error("value is not invertible");
    }
    std::int64_t mod = static_cast<std::int64_t>(modulus);
    std::int64_t normalized = (x % mod + mod) % mod;
    return static_cast<std::uint64_t>(normalized);
}

std::uint64_t sample_invertible(std::uint64_t modulus) {
    std::uniform_int_distribution<std::uint64_t> dist(2, modulus - 1);
    while (true) {
        auto value = dist(rng());
        if (std::gcd(value, modulus) == 1) {
            return value;
        }
    }
}

std::uint64_t group_hash(const GroupParams &pp, const std::string &domain, const std::string &value) {
    return (fnv1a64(domain + "|" + value) % (pp.p - 3)) + 2;
}

std::string proof_digest(const VerificationKey &pk,
                         const std::vector<BlindedToken> &tokens,
                         const std::vector<std::uint64_t> &Q,
                         const std::string &md) {
    std::ostringstream payload;
    payload << "proof|" << pk.y << "|" << md;
    for (const auto &token: tokens) {
        payload << "|" << token.T_tilde;
    }
    for (const auto q: Q) {
        payload << "|" << q;
    }
    return std::to_string(fnv1a64(payload.str()));
}

Bytes key_material(const std::string &domain, const Bytes &key, const Bytes &payload) {
    Bytes seed(domain.begin(), domain.end());
    seed.insert(seed.end(), key.begin(), key.end());
    seed.insert(seed.end(), payload.begin(), payload.end());
    return seed;
}

std::string redemption_payload(const std::string &t, const std::string &scope, const std::string &nonce) {
    return "redeem|" + t + "|" + scope + "|" + nonce;
}

std::string mac_hex(const Bytes &key, const std::string &payload) {
    auto tag = derive_bytes(key_material("mac", key, bytes_from_string(payload)), 16);
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (auto byte: tag) {
        out << std::setw(2) << static_cast<int>(byte);
    }
    return out.str();
}

std::string oprf_input(const std::string &pw_i, const std::string &id_i, const std::string &ID_S_i, int nu_i) {
    return pw_i + "|" + id_i + "|" + ID_S_i + "|" + std::to_string(nu_i);
}

} // namespace

Bytes random_bytes(std::size_t length) {
    Bytes out(length);
    std::uniform_int_distribution<int> dist(0, 255);
    for (auto &byte: out) {
        byte = static_cast<std::uint8_t>(dist(rng()));
    }
    return out;
}

std::string random_hex(std::size_t byte_length) {
    const Bytes bytes = random_bytes(byte_length);
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (auto byte: bytes) {
        out << std::setw(2) << static_cast<int>(byte);
    }
    return out.str();
}

Bytes bytes_from_string(const std::string &value) {
    return Bytes(value.begin(), value.end());
}

std::string string_from_bytes(const Bytes &value) {
    return std::string(value.begin(), value.end());
}

Ciphertext Encrypt(const Bytes &key, const Bytes &plaintext, const Bytes &aad) {
    Ciphertext ct;
    ct.nonce = random_bytes(16);
    Bytes seed = concat(key, ct.nonce);
    Bytes stream = derive_bytes(seed, plaintext.size());
    ct.body.resize(plaintext.size());
    for (std::size_t i = 0; i < plaintext.size(); ++i) {
        ct.body[i] = plaintext[i] ^ stream[i];
    }

    Bytes tag_payload = ct.nonce;
    tag_payload.insert(tag_payload.end(), aad.begin(), aad.end());
    tag_payload.insert(tag_payload.end(), ct.body.begin(), ct.body.end());
    ct.tag = derive_bytes(key_material("tag", key, tag_payload), 16);
    return ct;
}

Ciphertext EncryptString(const Bytes &key, const std::string &plaintext, const Bytes &aad) {
    return Encrypt(key, bytes_from_string(plaintext), aad);
}

Bytes Decrypt(const Bytes &key, const Ciphertext &ciphertext, const Bytes &aad) {
    Bytes tag_payload = ciphertext.nonce;
    tag_payload.insert(tag_payload.end(), aad.begin(), aad.end());
    tag_payload.insert(tag_payload.end(), ciphertext.body.begin(), ciphertext.body.end());
    Bytes expected = derive_bytes(key_material("tag", key, tag_payload), 16);
    if (expected != ciphertext.tag) {
        throw std::runtime_error("ciphertext authentication failed");
    }

    Bytes stream = derive_bytes(concat(key, ciphertext.nonce), ciphertext.body.size());
    Bytes plaintext(ciphertext.body.size());
    for (std::size_t i = 0; i < ciphertext.body.size(); ++i) {
        plaintext[i] = ciphertext.body[i] ^ stream[i];
    }
    return plaintext;
}

Bytes GenerateContentKey(std::size_t byte_length) {
    return random_bytes(byte_length);
}

std::string GeneratePassword(std::size_t byte_length) {
    return random_hex(byte_length);
}

SigningKey GenerateSigningKey(const GroupParams &pp) {
    std::uniform_int_distribution<std::uint64_t> dist(2, pp.p - 3);
    return SigningKey{dist(rng()), pp};
}

VerificationKey MakeVerificationKey(const SigningKey &sk) {
    return VerificationKey{pow_mod(sk.pp.generator, sk.k, sk.pp.p), sk.pp};
}

TokenSeed TokenGen(const GroupParams &pp) {
    std::string t = random_hex(24);
    return TokenSeed{t, group_hash(pp, "token-h1", t)};
}

BlindResult Blind(const TokenSeed &token, const GroupParams &pp) {
    std::uint64_t r = sample_invertible(pp.p - 1);
    return BlindResult{token, BlindedToken{pow_mod(token.T, r, pp.p)}, mod_inverse(r, pp.p - 1)};
}

BatchBlindSignature Sign(const SigningKey &sk, const std::vector<BlindedToken> &tokens, const std::string &md) {
    BatchBlindSignature signature;
    signature.md = md;
    signature.Q.reserve(tokens.size());
    for (const auto &token: tokens) {
        signature.Q.push_back(pow_mod(token.T_tilde, sk.k, sk.pp.p));
    }
    signature.proof = proof_digest(MakeVerificationKey(sk), tokens, signature.Q, md);
    return signature;
}

bool Verify(const VerificationKey &pk,
            const std::vector<BlindedToken> &tokens,
            const BatchBlindSignature &signature,
            const std::string &md) {
    if (signature.Q.size() != tokens.size()) {
        return false;
    }
    return signature.proof == proof_digest(pk, tokens, signature.Q, md);
}

std::vector<AdmissionCredential> Unblind(const VerificationKey &pk,
                                         const BatchBlindSignature &signature,
                                         const std::vector<BlindResult> &blind_results,
                                         const std::string &md) {
    std::vector<BlindedToken> tokens;
    tokens.reserve(blind_results.size());
    for (const auto &result: blind_results) {
        tokens.push_back(result.blinded);
    }
    if (!Verify(pk, tokens, signature, md)) {
        throw std::runtime_error("invalid blind-signature proof");
    }

    std::vector<AdmissionCredential> credentials;
    credentials.reserve(blind_results.size());
    for (std::size_t i = 0; i < blind_results.size(); ++i) {
        std::uint64_t W = pow_mod(signature.Q[i], blind_results[i].r_inv, pk.pp.p);
        credentials.push_back(AdmissionCredential{blind_results[i].token.t, W});
    }
    return credentials;
}

RedemptionRequest BuildRedemptionRequest(const AdmissionCredential &credential, const std::string &scope) {
    std::string nonce = random_hex(12);
    Bytes key = bytes_from_string(std::to_string(fnv1a64(credential.t + "|" + std::to_string(credential.W))));
    std::string payload = redemption_payload(credential.t, scope, nonce);
    return RedemptionRequest{credential.t, scope, nonce, mac_hex(key, payload)};
}

Authorization TokenRedeem(const SigningKey &sk,
                           const RedemptionRequest &request,
                           std::set<std::string> &spent_tokens,
                           int ttl_seconds) {
    if (spent_tokens.count(request.t) != 0) {
        throw std::runtime_error("admission token already redeemed");
    }
    std::uint64_t expected_T = group_hash(sk.pp, "token-h1", request.t);
    std::uint64_t expected_W = pow_mod(expected_T, sk.k, sk.pp.p);
    Bytes key = bytes_from_string(std::to_string(fnv1a64(request.t + "|" + std::to_string(expected_W))));
    std::string expected_mac = mac_hex(key, redemption_payload(request.t, request.scope, request.nonce));
    if (expected_mac != request.mac) {
        throw std::runtime_error("invalid admission token MAC");
    }

    spent_tokens.insert(request.t);
    auto now = Clock::now();
    return Authorization{
            request.scope,
            std::to_string(fnv1a64(request.t)).substr(0, 16),
            now,
            now + std::chrono::seconds(ttl_seconds)
    };
}

OprfServer::OprfServer(int) {
    sk_.pp = GroupParams{};
    std::uniform_int_distribution<std::uint64_t> dist(2, sk_.pp.p - 3);
    sk_.k_oprf = dist(rng());
}

std::uint64_t OprfServer::Evaluate(const OprfBlindedInput &input) const {
    return pow_mod(input.blinded, sk_.k_oprf, sk_.pp.p);
}

const GroupParams &OprfServer::params() const {
    return sk_.pp;
}

DerivedKey DeriveKey(const std::string &pw_i,
                     const std::string &id_i,
                     const std::string &ID_S_i,
                     int nu_i,
                     const std::function<std::uint64_t(const OprfBlindedInput &)> &evaluate,
                     const GroupParams &pp) {
    std::string x_i = oprf_input(pw_i, id_i, ID_S_i, nu_i);
    std::uint64_t r = sample_invertible(pp.p - 1);
    std::uint64_t r_inv = mod_inverse(r, pp.p - 1);
    std::uint64_t h = group_hash(pp, "oprf-h1", x_i);
    OprfBlindedInput blinded{pow_mod(h, r, pp.p)};
    std::uint64_t evaluated = evaluate(blinded);
    std::uint64_t z = pow_mod(evaluated, r_inv, pp.p);

    Bytes seed = bytes_from_string("oprf-h2|" + x_i + "|" + std::to_string(z));
    return DerivedKey{id_i, ID_S_i, nu_i, derive_bytes(seed, 32), z};
}

Bytes make_payload_aad(const std::string &id_i, const std::string &md_i, const std::string &ID_S_i, int nu_i) {
    return bytes_from_string("payload|" + id_i + "|" + md_i + "|" + ID_S_i + "|" + std::to_string(nu_i));
}

Bytes make_wrap_aad(const std::string &id_i, const std::string &ID_S_i, int nu_i) {
    return bytes_from_string("wrap|" + id_i + "|" + ID_S_i + "|" + std::to_string(nu_i));
}

} // namespace pigeon::crypto
