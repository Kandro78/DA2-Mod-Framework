#pragma once
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

static std::string FileDigest(const Bytes& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    UCHAR hash[32];
    auto status = BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data.data()), (ULONG)data.size(), hash, sizeof hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (status < 0) return {};
    const char* digits = "0123456789abcdef";
    std::string result;
    for (auto byte : hash) { result += digits[byte >> 4]; result += digits[byte & 15]; }
    return result;
}

// Community Patch with Anarchil's Patch v0.4. Match the actual bytes, independent of folder names.
struct Compatibility {
    const wchar_t* name;
    const char* body;
    const char* extra;
    const char* numbered;
    const wchar_t* helper;
};
static const Compatibility compatibility[] = {
    {L"rules_core.ncs",
        "c433ef9ce89437f8292ce91e0253a67b014500484ff74d70a6dd5762f1347d2e",
        "17202f32eb618cb190755113e7522f71e8edb15fc4fe29f09692086822e61be9",
        "96eab1fd2c94a0c3c25331e7c3d2d2b30dbf27650894e5c7fa1d9e533bf18954", L"mf_potion_pre"},
    {L"fen200pt_bitterpill.ncs",
        "55861ab0420b087280af0a9bf36f4da22e5b4eaf2d9aafdbe23fcbb97f0a74d6",
        "94b887d250e49dc6373cfdc3ddb21cf8f0432be466af255617e32c74e308deb2",
        "9964645fef95a6f9c6afcb533c72ac07aa0c3b5b6cc092c80fa6e2e030b1cfe8", L"mf_bitter_pre"},
    {L"fen200ar_ambush_exterior.ncs",
        "d1a96f3c4e6b50b31c1580f7378d36c67f2e7dd90b0102328af0b31f46f38e0f",
        "52b834491358aae73605c867e29adc200fb9ba50ea471bf66e6b1e123e464fdb",
        nullptr, nullptr},
    {L"fen200cr_hadriana.utc",
        "1c09b260696bb20fecd0286bd2a3b2f9a3c083e782cfcff11d9ac8dd077fce9d",
        "c2c4ab33c19ec7edede3f491454f20c09c11a6ea46a55212a05dc4a511d44c62",
        nullptr, nullptr},
};
