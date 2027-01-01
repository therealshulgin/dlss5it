#include "model_file.hpp"

#include <windows.h>
#include <bcrypt.h>
#include <wintrust.h>
#include <softpub.h>

#include <array>
#include <format>
#include <stdexcept>

namespace lens {
namespace {

void checkHash(NTSTATUS status) {
    if (status < 0) {
        throw std::runtime_error(std::format("CNG SHA-256 failed (NTSTATUS 0x{:08X})",
                                             static_cast<DWORD>(status)));
    }
}

std::string sha256(HANDLE file) {
    BCRYPT_HASH_HANDLE raw = nullptr;
    checkHash(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &raw, nullptr, 0, nullptr, 0, 0));
    std::unique_ptr<void, decltype(&BCryptDestroyHash)> hash(raw, &BCryptDestroyHash);
    std::array<BYTE, 65536> block;
    for (;;) {
        DWORD count = 0;
        if (!ReadFile(file, block.data(), static_cast<DWORD>(block.size()), &count, nullptr)) {
            throw std::runtime_error(std::format("Cannot read model file (Win32 {})", GetLastError()));
        }
        if (!count) {
            break;
        }
        checkHash(BCryptHashData(hash.get(), block.data(), count, 0));
    }
    std::array<BYTE, 32> digest{};
    checkHash(BCryptFinishHash(hash.get(), digest.data(), static_cast<ULONG>(digest.size()), 0));
    std::string result;
    result.reserve(64);
    for (BYTE byte : digest) {
        result += std::format("{:02x}", byte);
    }
    return result;
}

template<typename Header>
Header readHeader(HANDLE file, LONG offset) {
    Header header{};
    LARGE_INTEGER at{};
    at.QuadPart = offset;
    DWORD count = 0;
    if (!SetFilePointerEx(file, at, nullptr, FILE_BEGIN)
        || !ReadFile(file, &header, sizeof(header), &count, nullptr) || count != sizeof(header)) {
        throw std::runtime_error("Cannot read PE header of model file");
    }
    return header;
}

void checkPe(HANDLE file) {
    const auto dos = readHeader<IMAGE_DOS_HEADER>(file, 0);
    if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos))) {
        throw std::runtime_error("Invalid model file DOS header");
    }
    const auto pe = readHeader<IMAGE_NT_HEADERS64>(file, dos.e_lfanew);
    if (pe.Signature != IMAGE_NT_SIGNATURE || pe.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64
        || pe.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC
        || !(pe.FileHeader.Characteristics & IMAGE_FILE_DLL)) {
        throw std::runtime_error("Expected an x64 PE DLL as model file");
    }
}

std::string authenticode(HANDLE file, const std::filesystem::path& path) {
    WINTRUST_FILE_INFO target{};
    target.cbStruct = sizeof(target);
    target.pcwszFilePath = path.c_str();
    target.hFile = file;
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &target;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE;
    trust.dwStateAction = WTD_STATEACTION_IGNORE;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(nullptr, &action, &trust);
    const char* label = "Unverified";
    if (status == ERROR_SUCCESS) label = "Valid";
    if (status == TRUST_E_BAD_DIGEST) label = "HashMismatch (modified DLL)";
    if (status == TRUST_E_NOSIGNATURE) label = "NotSigned";
    return std::format("{} (0x{:08X}, cache only)", label, static_cast<DWORD>(status));
}

} // namespace

void ModelFile::CloseFile::operator()(void* handle) const noexcept {
    CloseHandle(handle);
}

bool ModelFile::offersFast(const std::filesystem::path& path) {
    // Creation cannot tell. An older runtime accepts the request for this
    // network, reports success and builds the full one. Map as plain data,
    // an image mapping of the whole file takes several milliseconds.
    const HMODULE data = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!data) return false;
    const bool found = FindResourceW(data, L"WEIGHTS_CC_SMALL_FP8", RT_RCDATA) != nullptr;
    FreeLibrary(data);
    return found;
}

ModelFile::ModelFile(const std::filesystem::path& path) {
    std::error_code ec;
    path_ = std::filesystem::canonical(path, ec);
    if (ec) {
        throw std::runtime_error(std::format("Cannot resolve model file (error {})", ec.value()));
    }
    if (_wcsicmp(path_.filename().c_str(), L"nvngx_dlssnr.dll") != 0) {
        throw std::runtime_error("Expected model file named nvngx_dlssnr.dll");
    }
    HANDLE raw = CreateFileW(path_.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        throw std::runtime_error(std::format("Cannot open model file (Win32 {})", GetLastError()));
    }
    file_.reset(raw);
    checkPe(file_.get());

    // Identify the local build in logs. Compatibility depends on the NGX API,
    // independent of the file version, digest and Authenticode status.
    LARGE_INTEGER start{};
    if (!SetFilePointerEx(file_.get(), start, nullptr, FILE_BEGIN))
        throw std::runtime_error(std::format("Cannot read model file (Win32 {})", GetLastError()));
    const auto digest = sha256(file_.get());
    const auto utf8 = path_.u8string();
    info_ = std::format("{} | SHA-256 {} | x64 PE{} | Authenticode {}",
                        reinterpret_cast<const char*>(utf8.c_str()), digest,
                        offersFast(path_) ? " | fast network" : "", authenticode(file_.get(), path_));
}

} // namespace lens
