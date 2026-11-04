// DongleGuard: see DongleGuard.h.
#include "DongleGuard.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstring>

#pragma comment(lib, "bcrypt.lib")

namespace DongleGuard
{
	namespace
	{
		constexpr size_t   kHeaderSize      = 8;
		constexpr size_t   kSignatureSize   = 64;
		constexpr uint8_t  kVersion         = 1;
		constexpr size_t   kMinPayload      = 22;
		constexpr size_t   kMaxPayload      = 250;
		constexpr size_t   kMaxNameBytes    = 48;
		constexpr size_t   kMaxProducts     = 16;
		constexpr size_t   kEntrySize       = 12;
		constexpr size_t   kNameStart       = 9;
		constexpr int      kBlockOffset     = 500;
		constexpr int      kLicenseAreaSize = 500;
		constexpr int      kChunkSize       = 250;

		constexpr uint16_t kFind = 1, kFindNext = 2, kOpen = 3, kClose = 4, kRead = 5;
		constexpr uint16_t kSuccess = 0;

		uint16_t ReadU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
		uint32_t ReadU32(const uint8_t* p)
		{
			return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16)
			       | (static_cast<uint32_t>(p[3]) << 24);
		}

		bool IsValidUtf8(const uint8_t* p, size_t n)
		{
			if (n == 0)
				return true;
			return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(p), static_cast<int>(n),
			                           nullptr, 0)
			       > 0;
		}

		bool VerifyEcdsaP256(const uint8_t xy[64], const uint8_t* data, size_t dataLen, const uint8_t* sig)
		{
			bool               ok   = false;
			BCRYPT_ALG_HANDLE  sha  = nullptr;
			BCRYPT_ALG_HANDLE  ecc  = nullptr;
			BCRYPT_KEY_HANDLE  key  = nullptr;
			uint8_t            hash[32];

			if (BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
				goto done;
			if (BCryptHash(sha, nullptr, 0, const_cast<PUCHAR>(data), static_cast<ULONG>(dataLen), hash, sizeof(hash)) != 0)
				goto done;
			if (BCryptOpenAlgorithmProvider(&ecc, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0) != 0)
				goto done;
			{
				uint8_t blob[sizeof(BCRYPT_ECCKEY_BLOB) + 64];
				auto*   header  = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob);
				header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
				header->cbKey   = 32;
				std::memcpy(blob + sizeof(BCRYPT_ECCKEY_BLOB), xy, 64);
				if (BCryptImportKeyPair(ecc, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob, sizeof(blob), 0) != 0)
					goto done;
			}
			ok = BCryptVerifySignature(key, nullptr, hash, sizeof(hash), const_cast<PUCHAR>(sig),
			                           static_cast<ULONG>(kSignatureSize), 0)
			     == 0;
		done:
			if (key)
				BCryptDestroyKey(key);
			if (ecc)
				BCryptCloseAlgorithmProvider(ecc, 0);
			if (sha)
				BCryptCloseAlgorithmProvider(sha, 0);
			return ok;
		}

		int Rank(Status s)
		{
			switch (s)
			{
			case Status::Expired: return 9;
			case Status::ProductNotFound: return 8;
			case Status::HardwareMismatch: return 7;
			case Status::BadSignature: return 6;
			case Status::UnknownKey: return 6;
			case Status::Malformed: return 5;
			case Status::UnknownVersion: return 5;
			case Status::BadLength: return 5;
			case Status::BadMagic: return 4;
			case Status::ReadFailed: return 3;
			case Status::NoDongle: return 2;
			case Status::LibraryMissing: return 1;
			default: return 0;
			}
		}

		RockeyFn LoadRockeyFromProgramFolder()
		{
			static RockeyFn cached = nullptr;
			if (cached)
				return cached;

			wchar_t path[MAX_PATH * 2];
			DWORD   n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
			if (n == 0 || n >= std::size(path))
				return nullptr;
			wchar_t* slash = wcsrchr(path, L'\\');
			if (!slash)
				return nullptr;
			wcscpy_s(slash + 1, std::size(path) - (slash + 1 - path), L"Rockey4ND_X64.dll");

			HMODULE lib = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
			if (!lib)
				return nullptr;
			cached = reinterpret_cast<RockeyFn>(GetProcAddress(lib, "Rockey"));
			return cached;
		}

		std::vector<uint32_t> FindAll(RockeyFn rockey, PasswordPair pw)
		{
			std::vector<uint32_t> ids;
			uint16_t handle = 0, p1 = pw.p1, p2 = pw.p2, p3 = 0, p4 = 0;
			uint32_t lp1 = 0, lp2 = 0;
			uint8_t  buffer[1024] = {};
			uint16_t code = rockey(kFind, &handle, &lp1, &lp2, &p1, &p2, &p3, &p4, buffer);
			while (code == kSuccess && ids.size() < 64)
			{
				if (std::find(ids.begin(), ids.end(), lp1) == ids.end())
					ids.push_back(lp1);
				p1 = pw.p1, p2 = pw.p2, p3 = 0, p4 = 0;
				code = rockey(kFindNext, &handle, &lp1, &lp2, &p1, &p2, &p3, &p4, buffer);
			}
			return ids;
		}

		bool ReadLicenseArea(RockeyFn rockey, PasswordPair pw, uint32_t hardwareId, uint8_t out[kLicenseAreaSize])
		{
			uint16_t handle = 0, p1 = pw.p1, p2 = pw.p2, p3 = 0, p4 = 0;
			uint32_t lp1 = hardwareId, lp2 = 0;
			uint8_t  buffer[1024] = {};
			if (rockey(kOpen, &handle, &lp1, &lp2, &p1, &p2, &p3, &p4, buffer) != kSuccess)
				return false;

			bool ok = true;
			for (int done = 0; done < kLicenseAreaSize && ok; done += kChunkSize)
			{
				const int size = std::min(kChunkSize, kLicenseAreaSize - done);
				uint16_t  h = handle, offset = static_cast<uint16_t>(kBlockOffset + done), len = static_cast<uint16_t>(size);
				uint16_t  r3 = 0, r4 = 0;
				uint32_t  l1 = 0, l2 = 0;
				std::memset(buffer, 0, sizeof(buffer));
				ok = rockey(kRead, &h, &l1, &l2, &offset, &len, &r3, &r4, buffer) == kSuccess;
				if (ok)
					std::memcpy(out + done, buffer, size);
			}

			uint16_t h = handle, c1 = 0, c2 = 0, c3 = 0, c4 = 0;
			uint32_t l1 = 0, l2 = 0;
			rockey(kClose, &h, &l1, &l2, &c1, &c2, &c3, &c4, buffer);
			return ok;
		}
	}

	Result CheckProduct(const std::vector<PublicKey>& keys, uint32_t dongleHardwareId, const uint8_t* m, size_t length,
	                    uint16_t productCode, int64_t nowUnixUtc)
	{
		Result r;
		r.hardwareId = dongleHardwareId;
		auto fail    = [&r](Status s) { r.status = s; return r; };

		if (!m || length < kHeaderSize)
			return fail(Status::BadLength);
		if (std::memcmp(m, "DLIC", 4) != 0)
			return fail(Status::BadMagic);
		if (m[4] != kVersion)
			return fail(Status::UnknownVersion);
		const size_t payloadLen = ReadU16(m + 6);
		if (payloadLen < kMinPayload || payloadLen > kMaxPayload)
			return fail(Status::BadLength);
		const size_t signedLen = kHeaderSize + payloadLen;
		if (length < signedLen + kSignatureSize)
			return fail(Status::BadLength);

		const PublicKey* key = nullptr;
		for (const auto& k : keys)
			if (k.keyId == m[5])
				key = &k;
		if (!key)
			return fail(Status::UnknownKey);
		if (!VerifyEcdsaP256(key->xy, m, signedLen, m + signedLen))
			return fail(Status::BadSignature);

		const uint8_t* p = m + kHeaderSize;
		const size_t   nameLen = p[8];
		if (nameLen > kMaxNameBytes)
			return fail(Status::Malformed);
		const size_t countAt = kNameStart + nameLen;
		if (payloadLen <= countAt)
			return fail(Status::Malformed);
		const size_t count = p[countAt];
		if (count < 1 || count > kMaxProducts)
			return fail(Status::Malformed);
		if (payloadLen != countAt + 1 + count * kEntrySize)
			return fail(Status::Malformed);
		if (!IsValidUtf8(p + kNameStart, nameLen))
			return fail(Status::Malformed);

		if (ReadU32(p) != dongleHardwareId)
			return fail(Status::HardwareMismatch);
		r.customerName.assign(reinterpret_cast<const char*>(p + kNameStart), nameLen);

		for (size_t i = 0; i < count; ++i)
		{
			const uint8_t* e = p + countAt + 1 + i * kEntrySize;
			if (ReadU16(e) != productCode)
				continue;
			r.expiresAt = ReadU32(e + 8);
			if (r.expiresAt != 0 && nowUnixUtc > static_cast<int64_t>(r.expiresAt))
				return fail(Status::Expired);
			return fail(Status::Valid);
		}
		return fail(Status::ProductNotFound);
	}

	Result CheckDongles(const std::vector<PublicKey>& keys, const std::vector<PasswordPair>& passwords, uint16_t productCode,
	                    int64_t nowUnixUtc, RockeyFn rockey)
	{
		Result best;
		best.status = Status::LibraryMissing;
		if (!rockey)
			rockey = LoadRockeyFromProgramFolder();
		if (!rockey)
			return best;

		best.status = Status::NoDongle;
		for (const auto& pw : passwords)
		{
			for (uint32_t hid : FindAll(rockey, pw))
			{
				Result  r;
				uint8_t area[kLicenseAreaSize] = {};
				if (ReadLicenseArea(rockey, pw, hid, area))
					r = CheckProduct(keys, hid, area, sizeof(area), productCode, nowUnixUtc);
				else
					r.status = Status::ReadFailed, r.hardwareId = hid;

				if (r.status == Status::Valid)
					return r;
				if (Rank(r.status) > Rank(best.status))
					best = r;
			}
		}
		return best;
	}

	const char* Describe(Status s)
	{
		switch (s)
		{
		case Status::Valid: return "The dongle license is valid.";
		case Status::LibraryMissing: return "The dongle library (Rockey4ND_X64.dll) is missing from the program folder. Please reinstall the program.";
		case Status::NoDongle: return "Plug in your license dongle, then try again.";
		case Status::ReadFailed: return "The dongle could not be read. Unplug it, plug it back in, and try again.";
		case Status::BadMagic: return "This dongle has no license on it.";
		case Status::ProductNotFound: return "This dongle isn't licensed for this software.";
		case Status::Expired: return "The trial license on this dongle has ended.";
		case Status::HardwareMismatch: return "The license on this dongle was made for a different dongle.";
		case Status::BadSignature:
		case Status::UnknownKey:
		case Status::UnknownVersion:
		case Status::BadLength:
		case Status::Malformed: return "The license on this dongle isn't valid. Please contact your supplier.";
		}
		return "The dongle license check failed.";
	}

	const char* Name(Status s)
	{
		switch (s)
		{
		case Status::Valid: return "Valid";
		case Status::BadMagic: return "BadMagic";
		case Status::UnknownVersion: return "UnknownVersion";
		case Status::BadLength: return "BadLength";
		case Status::UnknownKey: return "UnknownKey";
		case Status::BadSignature: return "BadSignature";
		case Status::Malformed: return "Malformed";
		case Status::HardwareMismatch: return "HardwareMismatch";
		case Status::ProductNotFound: return "ProductNotFound";
		case Status::Expired: return "Expired";
		case Status::LibraryMissing: return "LibraryMissing";
		case Status::NoDongle: return "NoDongle";
		case Status::ReadFailed: return "ReadFailed";
		}
		return "?";
	}
}