#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "bulletin_board.h"
#include "models.h"
#include "service_provider.h"

namespace pigeon {

class PaymentProcessor {
public:
    PaymentResult AnonymousPay(const std::string &ID_S_t,
                               const std::string &id_t,
                               int nu_t,
                               const std::function<std::string(const std::string &, int)> &password_lookup);

    const std::vector<PaymentReceipt> &ledger() const;

private:
    std::vector<PaymentReceipt> ledger_;
};

class Sender {
public:
    Sender(std::string ID_S_i, ServiceProvider &service_provider, BulletinBoard &bulletin_board);

    void Registration(std::size_t admission_token_count);
    UploadResult Upload(const std::string &id_i,
                        const std::string &md_i,
                        const std::string &M_i,
                        const std::string &ID_S_i = "");

    PaymentResult AnonymousPay(const std::string &id_t, int nu_t);
    std::string ReleasePassword(const std::string &id_t, int nu_t) const;

    const std::string &id() const;
    std::size_t wallet_size() const;
    std::size_t payment_count() const;

private:
    static std::string key_for(const std::string &id_i, int nu_i);

    std::string ID_S_i_;
    ServiceProvider &service_provider_;
    BulletinBoard &bulletin_board_;
    AdmissionWallet wallet_;
    std::unordered_map<std::string, std::string> password_store_;
    PaymentProcessor payment_processor_;
};

} // namespace pigeon
