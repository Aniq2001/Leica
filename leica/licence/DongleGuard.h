// DongleGuard: checks that a Feitian ROCKEY4ND dongle carries a valid DongleSetup license (DLIC v1)
// for this product. C++17, Windows only, no Qt and no third-party libraries: it uses Windows CNG
// (bcrypt.dll) for SHA-256 / ECDSA P-256, and loads Feitian's Rockey4ND_X64.dll at run time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace DongleGuard
{
	enum class Status
	{
		Valid,
		BadMagic,
		UnknownVersion,
		BadLength,
		UnknownKey,
		BadSignature,
		Malformed,
		HardwareMismatch,
		ProductNotFound,
		Expired,
		LibraryMissing,
		NoDongle,
		ReadFailed,
	};

	struct PublicKey
	{
		uint8_t keyId;
		uint8_t xy[64];
	};

	struct PasswordPair
	{
		uint16_t p1;
		uint16_t p2;
	};

	struct Result
	{
		Status      status = Status::NoDongle;
		uint32_t    hardwareId = 0;
		uint32_t    expiresAt = 0;
		std::string customerName;
	};

	using RockeyFn = uint16_t (*)(uint16_t function, uint16_t* handle, uint32_t* lp1, uint32_t* lp2,
	                              uint16_t* p1, uint16_t* p2, uint16_t* p3, uint16_t* p4, uint8_t* buffer);

	Result CheckProduct(const std::vector<PublicKey>& keys, uint32_t dongleHardwareId, const uint8_t* memory,
	                    size_t length, uint16_t productCode, int64_t nowUnixUtc);

	Result CheckDongles(const std::vector<PublicKey>& keys, const std::vector<PasswordPair>& passwords,
	                    uint16_t productCode, int64_t nowUnixUtc, RockeyFn rockey = nullptr);

	const char* Describe(Status status);
	const char* Name(Status status);
}