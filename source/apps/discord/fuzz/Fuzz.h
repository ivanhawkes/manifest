#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <sodium.h>
#include <unistd.h>

#include <manifest/discord/Http.h>
#include <manifest/discord/Interactions.h>
#include <manifest/remote/Tokens.h>

// What the endpoint's fuzz targets share (docs/build-and-gates.md, "Fuzzing"): an endpoint of a key
// pair the target signs with, as Discord does, so an input reaches the parsing behind the signature;
// and the accounts each input starts from, an operator's, a linked player's, a locked one's and a
// banned Discord ID, written again before each input. Each answer is checked: its body printable
// ASCII, and a token it hands over never in the log.
namespace Manifest::Discord::Fuzz
{
inline constexpr std::string_view kGuild = "290926798626357999";
inline constexpr std::string_view kRole = "539082325061836999";
inline constexpr std::string_view kProxy = "10.0.0.1";

class Harness
{
  public:
	Harness()
	    : m_directory{
	          (std::filesystem::is_directory(kMemory) ? std::filesystem::path{kMemory}
	                                                  : std::filesystem::temp_directory_path()) /
	          ("manifest-fuzz-discord-" + std::to_string(getpid()))}
	{
		if (sodium_init() < 0)
			std::abort();
		std::array<unsigned char, crypto_sign_SEEDBYTES> seed{};
		for (std::size_t index = 0; index < seed.size(); ++index)
			seed[index] = static_cast<unsigned char>(index + 1);
		std::array<unsigned char, crypto_sign_PUBLICKEYBYTES> publicKey{};
		crypto_sign_seed_keypair(publicKey.data(), m_secretKey.data(), seed.data());
		std::array<char, (crypto_sign_PUBLICKEYBYTES * 2) + 1> hex{};
		sodium_bin2hex(hex.data(), hex.size(), publicKey.data(), publicKey.size());

		std::filesystem::remove_all(m_directory);
		std::filesystem::create_directories(m_directory);
		m_tokens = m_directory / "tokens";
		Join(m_accounts, "100", "root", "root@example.org");
		Remote::SetRole(m_accounts, "root", Remote::Role::Admin);
		Join(m_accounts, "200", "ada.l", "ada@example.org");
		Join(m_accounts, "300", "bo", "bo@example.org");
		Remote::Lock(m_accounts, "bo", true);
		Join(m_accounts, "400", "cy", "cy@example.org");
		Remote::Delete(m_accounts, "cy", true);
		Remote::WriteTokens(m_tokens, m_accounts);

		Settings settings;
		settings.publicKey = hex.data();
		settings.guild = kGuild;
		settings.role = kRole;
		settings.proxy = kProxy;
		settings.welcome = "Welcome.";
		m_endpoint = std::make_unique<Endpoint>(
		    settings, m_tokens, [this](std::string_view line) { m_log.emplace_back(line); });
	}

	~Harness()
	{
		std::error_code error;
		std::filesystem::remove_all(m_directory, error);
	}

	Harness(const Harness &) = delete;
	Harness &operator=(const Harness &) = delete;

	// The clock of the next input: past each limit's window and every timestamp answered, so no input
	// is refused for those before it. The accounts are written again once an input has changed them.
	std::int64_t Next()
	{
		if (std::ranges::any_of(
		        m_log, [](const std::string &line) { return line.starts_with("issued"); }))
			Remote::WriteTokens(m_tokens, m_accounts);
		m_log.clear();
		m_now += kStep;
		return m_now;
	}

	// The head as Discord signs the body, at the time given.
	RequestHead Signed(RequestHead head, std::string_view body, std::int64_t when) const
	{
		head.timestamp = std::to_string(when);
		const std::string message = head.timestamp + std::string{body};
		std::array<unsigned char, crypto_sign_BYTES> signature{};
		crypto_sign_detached(
		    signature.data(), nullptr, reinterpret_cast<const unsigned char *>(message.data()),
		    message.size(), m_secretKey.data());
		std::array<char, (crypto_sign_BYTES * 2) + 1> hex{};
		sodium_bin2hex(hex.data(), hex.size(), signature.data(), signature.size());
		head.signature = hex.data();
		return head;
	}

	// Aborts, for libFuzzer to report, on an answer not printable ASCII, or a log line holding the
	// token the answer hands over.
	void Check(const Response &response) const
	{
		if (!IsPrintableAscii(response.body))
			std::abort();
		const std::size_t open = response.body.find('`');
		if (open == std::string::npos)
			return;
		const std::size_t close = response.body.find('`', open + 1);
		const std::string token = response.body.substr(open + 1, close - open - 1);
		for (const std::string &line : m_log)
			if (!token.empty() && line.find(token) != std::string::npos)
				std::abort();
	}

	Endpoint &Get()
	{
		return *m_endpoint;
	}

  private:
	static constexpr std::int64_t kStep = 3'600;
	// Memory, where it is mounted: each token file written is flushed to its disk.
	static constexpr std::string_view kMemory = "/dev/shm";

	std::filesystem::path m_directory;
	std::filesystem::path m_tokens;
	std::array<unsigned char, crypto_sign_SECRETKEYBYTES> m_secretKey{};
	Remote::TokenFile m_accounts;
	std::vector<std::string> m_log;
	std::unique_ptr<Endpoint> m_endpoint;
	std::int64_t m_now{1'800'000'000};
};
} // namespace Manifest::Discord::Fuzz
