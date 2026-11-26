#include "a0/phase0/sha256_hex.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// Definition of Sha256Hex, kept apart from phase0.cpp so that the WPD Camera
// Agent (which must not link the SDK transport or the rest of phase0.cpp) can
// link it together with the process lease.

namespace a0::phase0 {

std::string Sha256Hex(const std::vector<unsigned char>& bytes) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD object_size = 0, hash_size = 0, written = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) throw std::runtime_error("BCrypt open failed");
    const auto close_algorithm = [&]() { if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); };
    if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size), &written, 0) < 0 ||
        BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hash_size), sizeof(hash_size), &written, 0) < 0) {
        close_algorithm(); throw std::runtime_error("BCrypt property failed");
    }
    std::vector<unsigned char> object(object_size), digest(hash_size);
    if (BCryptCreateHash(algorithm, &hash, object.data(), object_size, nullptr, 0, 0) < 0 ||
        BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0) < 0 ||
        BCryptFinishHash(hash, digest.data(), hash_size, 0) < 0) {
        if (hash) BCryptDestroyHash(hash); close_algorithm(); throw std::runtime_error("BCrypt SHA-256 failed");
    }
    BCryptDestroyHash(hash); close_algorithm();
    std::ostringstream stream;
    for (const auto byte : digest) stream << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
    return stream.str();
}

} // namespace a0::phase0
