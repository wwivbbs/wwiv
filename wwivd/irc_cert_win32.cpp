/**************************************************************************/
/*                                                                        */
/*                          WWIV Version 5.x                              */
/*             Copyright (C)2021-2022, WWIV Software Services             */
/*                                                                        */
/*    Licensed  under the  Apache License, Version  2.0 (the "License");  */
/*    you may not use this  file  except in compliance with the License.  */
/*    You may obtain a copy of the License at                             */
/*                                                                        */
/*                http://www.apache.org/licenses/LICENSE-2.0              */
/*                                                                        */
/*    Unless  required  by  applicable  law  or agreed to  in  writing,   */
/*    software  distributed  under  the  License  is  distributed on an   */
/*    "AS IS"  BASIS, WITHOUT  WARRANTIES  OR  CONDITIONS OF ANY  KIND,   */
/*    either  express  or implied.  See  the  License for  the specific   */
/*    language governing permissions and limitations under the License.   */
/**************************************************************************/
#include "wwivd/irc_connection.h"

#include "core/scope_exit.h"
#include "fmt/format.h"
#include <string>
#include <vector>

// For dwUrlRetrievalTimeout. Before anything that includes wincrypt.h.
#define CERT_CHAIN_PARA_HAS_EXTRA_FIELDS
#include <WinSock2.h>
// After WinSock2.h.
#include <wincrypt.h>
#pragma comment(lib, "Crypt32.lib")

using namespace wwiv::core;

namespace wwiv::wwivd {

namespace {

constexpr DWORD ENCODING = X509_ASN_ENCODING | PKCS_7_ASN_ENCODING;

// For each thing that Windows fetches. Nothing can interrupt it, so this is less
// than wwivd waits for its threads when it stops.
constexpr DWORD FETCH_TIMEOUT_MS = 5000;

std::string describe(DWORD error) {
  switch (error) {
  case static_cast<DWORD>(CERT_E_UNTRUSTEDROOT):
  case static_cast<DWORD>(CERT_E_CHAINING):
    return "it isn't from an authority that Windows trusts";
  case static_cast<DWORD>(CERT_E_CN_NO_MATCH):
    return "it's for a server with another name";
  case static_cast<DWORD>(CERT_E_EXPIRED):
    return "it has expired, or isn't valid yet";
  default:
    return fmt::format("Windows error 0x{:08x}", static_cast<unsigned int>(error));
  }
}

} // namespace

std::string check_cert_with_windows(const std::vector<std::string>& certs,
                                    const std::string& server) {
  if (certs.empty()) {
    return "there is no certificate";
  }
  auto* const store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
  if (store == nullptr) {
    return describe(GetLastError());
  }
  auto close_store = finally([store] { CertCloseStore(store, 0); });

  const CERT_CONTEXT* cert = nullptr;
  auto free_cert = finally([&cert] {
    if (cert != nullptr) {
      CertFreeCertificateContext(cert);
    }
  });
  for (const auto& c : certs) {
    const auto is_first = &c == &certs.front();
    if (!CertAddEncodedCertificateToStore(store, ENCODING, reinterpret_cast<const BYTE*>(c.data()),
                                          static_cast<DWORD>(c.size()), CERT_STORE_ADD_ALWAYS,
                                          is_first ? &cert : nullptr) &&
        is_first) {
      return describe(GetLastError());
    }
  }

  char server_auth[] = szOID_PKIX_KP_SERVER_AUTH;
  LPSTR usages[] = {server_auth};
  CERT_CHAIN_PARA para{};
  para.cbSize = sizeof(para);
  para.RequestedUsage.dwType = USAGE_MATCH_TYPE_OR;
  para.RequestedUsage.Usage.cUsageIdentifier = 1;
  para.RequestedUsage.Usage.rgpszUsageIdentifier = usages;
  para.dwUrlRetrievalTimeout = FETCH_TIMEOUT_MS;
  const CERT_CHAIN_CONTEXT* chain = nullptr;
  if (!CertGetCertificateChain(nullptr, cert, nullptr, store, &para, 0, nullptr, &chain)) {
    return describe(GetLastError());
  }
  auto free_chain = finally([chain] { CertFreeCertificateChain(chain); });

  // The name of a server is ASCII.
  std::wstring name(server.begin(), server.end());
  HTTPSPolicyCallbackData https{};
  https.cbStruct = sizeof(https);
  https.dwAuthType = AUTHTYPE_SERVER;
  https.pwszServerName = name.data();
  CERT_CHAIN_POLICY_PARA policy{};
  policy.cbSize = sizeof(policy);
  policy.pvExtraPolicyPara = &https;
  CERT_CHAIN_POLICY_STATUS status{};
  status.cbSize = sizeof(status);
  // This only fails if it can't check. What it found is in status.
  if (!CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &policy, &status)) {
    return describe(GetLastError());
  }
  return status.dwError != 0 ? describe(status.dwError) : std::string{};
}

} // namespace wwiv::wwivd
