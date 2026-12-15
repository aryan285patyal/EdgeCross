#include "edgecross/net/identity.hpp"

#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>

#include "edgecross/core/crypto.hpp"
#include "edgecross/core/pem.hpp"

namespace edgecross::net {

namespace fs = std::filesystem;

namespace {

// In days: 100 years in seconds do not fit in a long on Windows.
constexpr int valid_days = 100 * 365;

struct FreeKey {
    void operator()(EVP_PKEY* key) const { EVP_PKEY_free(key); }
};
struct FreeCertificate {
    void operator()(X509* certificate) const { X509_free(certificate); }
};
struct FreeBio {
    void operator()(BIO* bio) const { BIO_free(bio); }
};
using Key = std::unique_ptr<EVP_PKEY, FreeKey>;
using Certificate = std::unique_ptr<X509, FreeCertificate>;
using Bio = std::unique_ptr<BIO, FreeBio>;

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

void require(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("cannot make this device's certificate: ") + what + " failed");
}

std::string pem_of(const std::function<int(BIO*)>& write) {
    const Bio bio(BIO_new(BIO_s_mem()));
    require(bio != nullptr && write(bio.get()) == 1, "writing PEM");
    char* data = nullptr;
    const long size = BIO_get_mem_data(bio.get(), &data);
    return {data, static_cast<std::size_t>(size)};
}

// Writes a file that only the user may read, in one piece: a crash never
// leaves half a key behind.
void write_private_file(const fs::path& path, const std::string& text) {
    fs::path temporary = path;
    temporary += ".new";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) throw std::runtime_error("cannot write " + utf8(temporary));
        // Before the content goes in. On Windows the user's own folder already
        // keeps other users out.
        std::error_code ignored;
        fs::permissions(temporary, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace,
                        ignored);
        file << text;
        file.close();
        if (!file) throw std::runtime_error("cannot write " + utf8(temporary));
    }
    std::error_code error;
    fs::rename(temporary, path, error);
    if (error) throw std::runtime_error("cannot write " + utf8(path) + ": " + error.message());
}

void create(const fs::path& certificate_path, const fs::path& key_path) {
    const Key key(EVP_EC_gen("P-256"));
    require(key != nullptr, "making a key");

    const Certificate certificate(X509_new());
    require(certificate != nullptr, "X509_new");
    require(X509_set_version(certificate.get(), X509_VERSION_3) == 1, "setting the version");
    const core::Bytes serial = core::random_bytes(16);
    BIGNUM* number = BN_bin2bn(serial.data(), static_cast<int>(serial.size()), nullptr);
    require(number != nullptr, "making a serial number");
    BN_set_negative(number, 0);
    ASN1_INTEGER* asn1_serial = BN_to_ASN1_INTEGER(number, X509_get_serialNumber(certificate.get()));
    BN_free(number);
    require(asn1_serial != nullptr, "setting the serial number");
    require(X509_gmtime_adj(X509_getm_notBefore(certificate.get()), -60 * 60) != nullptr, "setting the dates");
    require(X509_time_adj_ex(X509_getm_notAfter(certificate.get()), valid_days, 0, nullptr) != nullptr,
            "setting the dates");
    X509_NAME* name = X509_get_subject_name(certificate.get());
    require(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                       reinterpret_cast<const unsigned char*>("EdgeCross"), -1, -1, 0) == 1,
            "naming it");
    require(X509_set_issuer_name(certificate.get(), name) == 1, "naming it");
    require(X509_set_pubkey(certificate.get(), key.get()) == 1, "adding the key");
    require(X509_sign(certificate.get(), key.get(), EVP_sha256()) > 0, "signing it");

    const std::string key_pem = pem_of([&](BIO* bio) {
        return PEM_write_bio_PrivateKey(bio, key.get(), nullptr, nullptr, 0, nullptr, nullptr);
    });
    const std::string certificate_pem = pem_of([&](BIO* bio) { return PEM_write_bio_X509(bio, certificate.get()); });
    // The key first: a certificate without its key is useless.
    write_private_file(key_path, key_pem);
    write_private_file(certificate_path, certificate_pem);
}

std::string read_text(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + utf8(path));
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace

Identity load_or_create_identity(const fs::path& folder) {
    Identity identity{folder / "device.crt", folder / "device.key", {}};
    std::error_code error;
    const bool complete = fs::exists(identity.certificate, error) && fs::exists(identity.private_key, error);
    if (!complete) {
        fs::create_directories(folder, error);
        if (error) throw std::runtime_error("cannot make the folder " + utf8(folder) + ": " + error.message());
        create(identity.certificate, identity.private_key);
    }
    try {
        identity.certificate_der = core::certificate_from_pem(read_text(identity.certificate));
    } catch (const std::invalid_argument& problem) {
        throw std::runtime_error("cannot use " + utf8(identity.certificate) + ": " + problem.what() +
                                 ". Delete it and device.key to make new ones, then pair again");
    }
    return identity;
}

}  // namespace edgecross::net
