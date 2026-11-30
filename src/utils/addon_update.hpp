/*
 * Copyright (C) 2026 RenoDX contributors
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <Windows.h>

#include <mssip.h>
#include <softpub.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <wintrust.h>
#include <winver.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <deps/imgui/imgui.h>

#pragma comment(lib, "version.lib")

namespace renodx::utils::addon_update {

namespace internal {

enum class Status {
  READY,
  CHECKING,
  INVALID_INSTALLED,
  DOWNLOAD_FAILED,
  NO_ASSET,
  INVALID_DOWNLOAD,
  OLDER_DOWNLOAD,
  UP_TO_DATE,
  FILE_ERROR,
  RESTORE_FAILED,
  INSTALLED,
};

static std::atomic<Status> status = Status::READY;
static constexpr std::wstring_view ASSET_NAME = RENODX_UPDATE_ASSET;

struct Signature {
  std::vector<BYTE> certificate;
  std::array<BYTE, 32> digest = {};
  bool repository_key = false;
};
static bool ReadSignature(HANDLE file, const std::wstring& path, Signature* signature) {
  GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
  WINTRUST_FILE_INFO subject = {
      .cbStruct = sizeof(subject),
      .pcwszFilePath = path.c_str(),
      .hFile = file,
  };
  WINTRUST_DATA data = {
      .cbStruct = sizeof(data),
      .dwUIChoice = WTD_UI_NONE,
      .fdwRevocationChecks = WTD_REVOKE_NONE,
      .dwUnionChoice = WTD_CHOICE_FILE,
      .pFile = &subject,
      .dwStateAction = WTD_STATEACTION_VERIFY,
      .dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_DISABLE_MD2_MD4,
  };
  const LONG trust = WinVerifyTrust(nullptr, &policy, &data);
  auto close_trust = [&policy](WINTRUST_DATA* state) {
    state->dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, state);
  };
  std::unique_ptr<WINTRUST_DATA, decltype(close_trust)> state(&data, close_trust);
  if (trust != ERROR_SUCCESS && trust != CERT_E_UNTRUSTEDROOT) return false;

  const auto* provider = WTHelperProvDataFromStateData(data.hWVTStateData);
  if (provider == nullptr || provider->csSigners != 1 || provider->pasSigners == nullptr
      || provider->pPDSip == nullptr || provider->pPDSip->psIndirectData == nullptr) return false;
  const auto& signer = provider->pasSigners[0];
  if (signer.csCertChain == 0 || signer.pasCertChain == nullptr || signer.pChainContext == nullptr) return false;

  // Allow only the isolated untrusted-root error on a self-signed leaf after
  // Authenticode has checked the PE digest. The signer is checked separately below.
  const auto& leaf = signer.pasCertChain[0];
  if (trust == CERT_E_UNTRUSTEDROOT
      && (signer.csCertChain != 1 || !leaf.fSelfSigned
          || signer.pChainContext->TrustStatus.dwErrorStatus != CERT_TRUST_IS_UNTRUSTED_ROOT)) return false;
  const auto* certificate = leaf.pCert;
  const auto& indirect_data = *provider->pPDSip->psIndirectData;
  if (certificate == nullptr || indirect_data.DigestAlgorithm.pszObjId == nullptr
      || std::strcmp(indirect_data.DigestAlgorithm.pszObjId, szOID_NIST_sha256) != 0
      || indirect_data.Digest.pbData == nullptr || indirect_data.Digest.cbData != signature->digest.size()) return false;

  signature->certificate.assign(certificate->pbCertEncoded, certificate->pbCertEncoded + certificate->cbCertEncoded);
  std::memcpy(signature->digest.data(), indirect_data.Digest.pbData, signature->digest.size());

  BYTE* encoded_key = nullptr;
  DWORD encoded_length = 0;
  if (CryptEncodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, &certificate->pCertInfo->SubjectPublicKeyInfo,
                          CRYPT_ENCODE_ALLOC_FLAG, nullptr, &encoded_key, &encoded_length)) {
    std::unique_ptr<BYTE, decltype(&LocalFree)> key(encoded_key, LocalFree);
    char base64_key[sizeof(RENODX_UPDATE_PUBLIC_KEY)] = {};
    DWORD base64_length = sizeof(base64_key);
    signature->repository_key = CryptBinaryToStringA(key.get(), encoded_length, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                                                     base64_key, &base64_length)
                                && std::string_view(base64_key, base64_length) == RENODX_UPDATE_PUBLIC_KEY;
  }
  return true;
}

struct AddonVersion {
  uint64_t build;
  bool matches_asset;
};

static std::optional<AddonVersion> ReadAddonVersion(const std::wstring& path) {
  const DWORD size = GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL, path.c_str(), nullptr);
  if (size == 0) return std::nullopt;
  std::vector<BYTE> buffer(size);
  if (!GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL, path.c_str(), 0, size, buffer.data())) return std::nullopt;

  void* value = nullptr;
  UINT length = 0;
  if (!VerQueryValueW(buffer.data(), L"\\", &value, &length) || length < sizeof(VS_FIXEDFILEINFO)) return std::nullopt;
  const auto& version = *static_cast<const VS_FIXEDFILEINFO*>(value);
  if (version.dwSignature != 0xFEEF04BD) return std::nullopt;

  const uint64_t build = (static_cast<uint64_t>(version.dwFileVersionMS) << 32) | version.dwFileVersionLS;
  const bool matches_asset = VerQueryValueW(buffer.data(), L"\\StringFileInfo\\040904b0\\OriginalFilename", &value, &length)
                             && length == ASSET_NAME.size() + 1
                             && std::wstring_view(static_cast<const wchar_t*>(value), length - 1) == ASSET_NAME;
  return AddonVersion{.build = build, .matches_asset = matches_asset};
}

static DWORD WINAPI UpdateThread(void* context) {
  auto module = static_cast<HMODULE>(context);
  auto update = [module]() -> Status {
    std::wstring installed_path(32768, L'\0');
    const DWORD path_length = GetModuleFileNameW(module, installed_path.data(), static_cast<DWORD>(installed_path.size()));
    if (path_length == 0 || path_length >= installed_path.size()) return Status::FILE_ERROR;
    installed_path.resize(path_length);
    const auto extension = ASSET_NAME.substr(ASSET_NAME.rfind(L'.'));
    if (installed_path.size() < extension.size()
        || _wcsicmp(installed_path.c_str() + installed_path.size() - extension.size(), extension.data()) != 0) {
      return Status::INVALID_INSTALLED;
    }

    auto close_file = [](void* handle) {
      if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
      }
    };
    const auto staging_path = installed_path + L".update";
    std::unique_ptr<void, decltype(close_file)> staging(
        CreateFileW(staging_path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE,
                    FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (staging.get() == INVALID_HANDLE_VALUE) return Status::FILE_ERROR;
    auto regular_file = [](HANDLE file) {
      FILE_ATTRIBUTE_TAG_INFO attributes = {};
      return GetFileInformationByHandleEx(file, FileAttributeTagInfo, &attributes, sizeof(attributes))
             && (attributes.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0;
    };
    FILE_STANDARD_INFO staging_info = {};
    if (!regular_file(staging.get())
        || !GetFileInformationByHandleEx(staging.get(), FileStandardInfo, &staging_info, sizeof(staging_info))
        || staging_info.NumberOfLinks != 1) return Status::FILE_ERROR;

    bool installed = false;
    std::unique_ptr<void, decltype(close_file)> rename_handle(INVALID_HANDLE_VALUE, close_file);
    auto clean_staging = [&](void*) {
      if (installed) return;
      FILE_DISPOSITION_INFO disposition = {.DeleteFile = TRUE};
      const auto handle = rename_handle.get() == INVALID_HANDLE_VALUE ? staging.get() : rename_handle.get();
      SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition));
    };
    std::unique_ptr<void, decltype(clean_staging)> staging_cleanup(staging.get(), clean_staging);

    std::unique_ptr<void, decltype(close_file)> current(
        CreateFileW(installed_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (current.get() == INVALID_HANDLE_VALUE || !regular_file(current.get())) return Status::FILE_ERROR;

    Signature current_signature;
    const bool current_signature_valid = ReadSignature(current.get(), installed_path, &current_signature)
                                         && current_signature.repository_key;
    const auto current_version = ReadAddonVersion(installed_path);
    if (!current_version) return Status::INVALID_INSTALLED;

    auto close_http = [](void* handle) { WinHttpCloseHandle(handle); };
    std::unique_ptr<void, decltype(close_http)> session(
        WinHttpOpen(L"RenoDX Neo updater", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session || !WinHttpSetTimeouts(session.get(), 5000, 5000, 10000, 15000)) return Status::DOWNLOAD_FAILED;
    std::unique_ptr<void, decltype(close_http)> connection(
        WinHttpConnect(session.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection) return Status::DOWNLOAD_FAILED;
    std::wstring url_path = L"/pmnoxx/renodx-neo/releases/download/snapshot/";
    url_path.append(ASSET_NAME);
    std::unique_ptr<void, decltype(close_http)> request(
        WinHttpOpenRequest(connection.get(), L"GET", url_path.c_str(), nullptr,
                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects))
        || !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(request.get(), nullptr)) return Status::DOWNLOAD_FAILED;
    DWORD http_status = 0;
    DWORD status_size = sizeof(http_status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &http_status, &status_size, WINHTTP_NO_HEADER_INDEX)) {
      return Status::DOWNLOAD_FAILED;
    }
    if (http_status == HTTP_STATUS_NOT_FOUND) return Status::NO_ASSET;
    if (http_status != HTTP_STATUS_OK) return Status::DOWNLOAD_FAILED;

    if (!SetEndOfFile(staging.get())) return Status::FILE_ERROR;
    constexpr size_t MAX_DOWNLOAD_SIZE = 256u * 1024u * 1024u;
    std::array<BYTE, 64 * 1024> buffer;
    size_t total = 0;
    for (;;) {
      DWORD received = 0;
      if (!WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &received)) {
        return Status::DOWNLOAD_FAILED;
      }
      if (received == 0) break;
      total += received;
      if (total > MAX_DOWNLOAD_SIZE) return Status::DOWNLOAD_FAILED;
      DWORD written = 0;
      if (!WriteFile(staging.get(), buffer.data(), received, &written, nullptr) || written != received) {
        return Status::FILE_ERROR;
      }
    }
    if (total == 0) return Status::DOWNLOAD_FAILED;
    if (!FlushFileBuffers(staging.get())) return Status::FILE_ERROR;

    // The version API reopens the file and requires all writable handles to be closed.
    // Keep a handle to the same file while switching to a handle that denies writes.
    rename_handle.reset(ReOpenFile(staging.get(), GENERIC_READ | DELETE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0));
    if (rename_handle.get() == INVALID_HANDLE_VALUE) return Status::FILE_ERROR;
    staging.reset(INVALID_HANDLE_VALUE);
    staging.reset(ReOpenFile(rename_handle.get(), GENERIC_READ | DELETE,
                             FILE_SHARE_READ | FILE_SHARE_DELETE, 0));
    if (staging.get() == INVALID_HANDLE_VALUE) return Status::FILE_ERROR;
    rename_handle.reset(INVALID_HANDLE_VALUE);

    Signature download_signature;
    if (!ReadSignature(staging.get(), staging_path, &download_signature) || !download_signature.repository_key) {
      return Status::INVALID_DOWNLOAD;
    }
    if (current_signature_valid && download_signature.digest == current_signature.digest) return Status::UP_TO_DATE;
    const auto download_version = ReadAddonVersion(staging_path);
    if (!download_version || !download_version->matches_asset) return Status::INVALID_DOWNLOAD;
    if (download_version->build < current_version->build) return Status::OLDER_DOWNLOAD;

    const auto build_version = std::format(L"{}_{}_{}_{}", current_version->build >> 48,
                                           (current_version->build >> 32) & 0xFFFF, (current_version->build >> 16) & 0xFFFF,
                                           current_version->build & 0xFFFF);
#ifdef RENODX_UPDATE_BACKUP_VERSION
    constexpr std::string_view mod_version = RENODX_UPDATE_BACKUP_VERSION;
    std::wstring backup_version(mod_version.begin(), mod_version.end());
    std::replace(backup_version.begin(), backup_version.end(), L'.', L'_');
#else
    const auto& backup_version = build_version;
#endif
    auto backup_path = installed_path + L".version_" + backup_version;
    const auto name_bytes = installed_path.size() * sizeof(wchar_t);
    const auto rename_size = offsetof(FILE_RENAME_INFO, FileName) + name_bytes + sizeof(wchar_t);
    auto rename_buffer = std::make_unique<std::byte[]>(rename_size);
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(rename_buffer.get());
    rename->FileNameLength = static_cast<DWORD>(name_bytes);
    std::memcpy(rename->FileName, installed_path.c_str(), name_bytes + sizeof(wchar_t));

    if (!MoveFileExW(installed_path.c_str(), backup_path.c_str(), MOVEFILE_WRITE_THROUGH)) {
#ifdef RENODX_UPDATE_BACKUP_VERSION
      if (const DWORD error = GetLastError(); error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) {
        return Status::FILE_ERROR;
      }
      backup_path += L".build_" + build_version;
      if (!MoveFileExW(installed_path.c_str(), backup_path.c_str(), MOVEFILE_WRITE_THROUGH)) return Status::FILE_ERROR;
#else
      return Status::FILE_ERROR;
#endif
    }
    // Rename by handle so the file that passed verification is the one we install.
    if (!SetFileInformationByHandle(staging.get(), FileRenameInfo, rename, static_cast<DWORD>(rename_size))) {
      if (!MoveFileExW(backup_path.c_str(), installed_path.c_str(), MOVEFILE_WRITE_THROUGH)) {
        return Status::RESTORE_FAILED;
      }
      return Status::FILE_ERROR;
    }
    installed = true;
    return Status::INSTALLED;
  };

  try {
    status.store(update());
  } catch (...) {
    status.store(Status::FILE_ERROR);
  }
  // Release the worker's module reference without returning through unloaded code.
  FreeLibraryAndExitThread(module, 0);
}

}  // namespace internal

static void DrawOverlay() {
  using internal::Status;
  static const std::string fingerprint = []() -> std::string {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&internal::UpdateThread), &module)) return {};
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) return {};
    path.resize(length);

    internal::Signature signature;
    if (!internal::ReadSignature(nullptr, path, &signature)) return {};
    std::array<BYTE, 32> hash;
    DWORD hash_size = static_cast<DWORD>(hash.size());
    if (!CryptHashCertificate2(L"SHA256", 0, nullptr, signature.certificate.data(),
                               static_cast<DWORD>(signature.certificate.size()), hash.data(), &hash_size)
        || hash_size != hash.size()) return {};
    return std::format("{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}", hash[0], hash[1], hash[2], hash[3], hash[4], hash[5]);
  }();

  const auto status = internal::status.load();
  if (status != Status::CHECKING && status != Status::INSTALLED && status != Status::RESTORE_FAILED
      && ImGui::Button("Update")) {
    auto expected = status;
    if (internal::status.compare_exchange_strong(expected, Status::CHECKING)) {
      HMODULE module = nullptr;
      if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                             reinterpret_cast<LPCWSTR>(&internal::UpdateThread), &module)) {
        if (HANDLE thread = CreateThread(nullptr, 0, internal::UpdateThread, module, 0, nullptr)) {
          CloseHandle(thread);
        } else {
          FreeLibrary(module);
          internal::status.store(Status::FILE_ERROR);
        }
      } else {
        internal::status.store(Status::FILE_ERROR);
      }
    }
  }

  if (fingerprint.empty()) {
    ImGui::TextUnformatted("Signing certificate unavailable");
  } else {
    ImGui::Text("Signing certificate (SHA-256) %s...", fingerprint.c_str());
  }

  switch (internal::status.load()) {
    case Status::READY:             break;
    case Status::CHECKING:          ImGui::TextUnformatted("Downloading and verifying the GitHub update..."); break;
    case Status::INVALID_INSTALLED: ImGui::TextWrapped("The installed addon has an invalid file extension or version."); break;
    case Status::DOWNLOAD_FAILED:   ImGui::TextWrapped("Could not download the update from GitHub."); break;
    case Status::NO_ASSET:          ImGui::TextWrapped("GitHub Snapshot has no update for this addon and architecture."); break;
    case Status::INVALID_DOWNLOAD:  ImGui::TextWrapped("The download failed verification against the RenoDX Neo repository key or has the wrong addon identity."); break;
    case Status::OLDER_DOWNLOAD:    ImGui::TextWrapped("The snapshot is older than the installed build."); break;
    case Status::UP_TO_DATE:     ImGui::TextUnformatted("This RenoDX build is already installed."); break;
    case Status::FILE_ERROR:     ImGui::TextWrapped("Could not update the addon. Check folder permissions or close other instances of the game."); break;
    case Status::RESTORE_FAILED: ImGui::TextWrapped("Restore the addon by renaming its .version_ backup before restarting."); break;
    case Status::INSTALLED:      ImGui::TextWrapped("Update installed. Restart the game to load it."); break;
  }
}

}  // namespace renodx::utils::addon_update
