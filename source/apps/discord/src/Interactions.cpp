#include <manifest/discord/Interactions.h>

#include <algorithm>
#include <array>
#include <format>
#include <regex>
#include <stdexcept>
#include <utility>

#include <arpa/inet.h>
#include <sodium.h>
#include <yaml-cpp/yaml.h>

#include <jettison/core/Bytes.h>
#include <jettison/core/File.h>
#include <jettison/core/Text.h>
#include <jettison/net/Token.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>

namespace Manifest::Discord
{
namespace
{
using Manifest::Command::ActorKind;

constexpr Jettison::Serialise::FormatVersion kSettingsVersion{1};

// The interactions and the answers the endpoint knows, by Discord's numbers, and the flag that shows a
// reply to its member alone.
constexpr int kPing = 1;
constexpr int kApplicationCommand = 2;
constexpr int kPong = 1;
constexpr int kMessage = 4;
constexpr int kEphemeral = 64;

// The most a member's roles and a command's options can be, as Discord bounds them.
constexpr std::size_t kMaxRoles = 250;
constexpr std::size_t kMaxOptions = 25;

// The longest text the patterns are matched against: each field is cut off at its own bound first.
constexpr std::size_t kMaxSnowflakeBytes = 20;
constexpr std::size_t kMaxUsernameBytes = 32;
constexpr std::size_t kMaxNameBytes = 32;
constexpr std::size_t kMaxEmailBytes = 254;
constexpr std::size_t kMaxAddressBytes = 45;
constexpr std::size_t kMaxPathBytes = 64;
constexpr std::size_t kSignatureHexBytes = 128;
constexpr std::size_t kMaxTimestampBytes = 12;

// A client's requests a minute, and a member's joins in ten minutes, each limit tracking at most
// kTrackedKeys; requests answered are kept for the signature's age, at most kMaxAnswered of them.
constexpr std::size_t kRequestsPerMinute = 30;
constexpr std::int64_t kMinuteSeconds = 60;
constexpr std::size_t kJoinsPerWindow = 3;
constexpr std::int64_t kJoinWindowSeconds = 600;
constexpr std::size_t kTrackedKeys = 4'096;
constexpr std::size_t kMaxAnswered = 8'192;


bool Matches(std::string_view text, std::size_t most, const std::regex &pattern)
{
	return text.size() <= most && std::regex_match(text.begin(), text.end(), pattern);
}


// A Discord ID: a snowflake's decimal digits.
bool IsSnowflake(std::string_view text)
{
	static const std::regex pattern{"[1-9][0-9]{0,19}"};
	return Matches(text, kMaxSnowflakeBytes, pattern);
}


// A Discord username as Discord makes them: lower-case ASCII letters, digits, underscores and periods.
bool IsUsername(std::string_view text)
{
	static const std::regex pattern{"[a-z0-9_.]{2,32}"};
	return Matches(text, kMaxUsernameBytes, pattern);
}


// How inet_ntop writes an IPv4 address mapped into IPv6, as an IPv6 socket has its IPv4 clients.
constexpr std::string_view kMappedPrefix = "::ffff:";


// A numeric IPv4 or IPv6 address, written as inet_ntop writes it, a mapped IPv4 one as itself, or none:
// the one form the settings, a socket's peers and the proxy's clients are compared in.
std::optional<std::string> Address(std::string_view text)
{
	static const std::regex pattern{"[0-9A-Fa-f:.]{2,45}"};
	if (!Matches(text, kMaxAddressBytes, pattern))
		return std::nullopt;
	const std::string written{text};
	std::array<unsigned char, sizeof(in6_addr)> bytes{};
	std::array<char, INET6_ADDRSTRLEN> canonical{};
	for (const int family : {AF_INET, AF_INET6})
		if (inet_pton(family, written.c_str(), bytes.data()) == 1 &&
		    inet_ntop(family, bytes.data(), canonical.data(), canonical.size()) != nullptr)
		{
			std::string address{canonical.data()};
			if (address.starts_with(kMappedPrefix) && address.find('.') != std::string::npos)
				address.erase(0, kMappedPrefix.size());
			return address;
		}
	return std::nullopt;
}


// The node's text, if it is a scalar of at most the bytes given that matches the pattern.
std::optional<std::string> Text(const YAML::Node &node, std::size_t most, const std::regex &pattern)
{
	if (!node.IsScalar() || node.Scalar().size() > most || !Matches(node.Scalar(), most, pattern))
		return std::nullopt;
	return node.Scalar();
}


void RegisterSettings()
{
	static const bool registered = []
	{
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Settings>("Manifest.Discord.Settings")
		    .Field<&Settings::address>("address", kSaved)
		    .Field<&Settings::port>("port", kSaved)
		    .Field<&Settings::path>("path", kSaved)
		    .Field<&Settings::publicKey>("publicKey", kSaved)
		    .Field<&Settings::guild>("guild", kSaved)
		    .Field<&Settings::role>("role", kSaved)
		    .Field<&Settings::proxy>("proxy", kSaved)
		    .Field<&Settings::welcome>("welcome", kSaved);
		return true;
	}();
	static_cast<void>(registered);
}
} // namespace


Response Reply(std::string_view content)
{
	return {
	    kOk, std::format(
	             R"({{"type":{},"data":{{"flags":{},"content":{}}}}})", kMessage, kEphemeral,
	             Jettison::Core::JsonQuote(content))};
}


void CheckSettings(const Settings &settings)
{
	static const std::regex path{"/[A-Za-z0-9/_-]{0,63}"};
	const auto refuse = [](std::string_view what)
	{ throw std::invalid_argument{std::format("the setting {} is not of its form", what)}; };
	if (!Address(settings.address))
		refuse("address");
	if (!Matches(settings.path, kMaxPathBytes, path))
		refuse("path");
	if (!Jettison::Vfs::ParsePackKey(settings.publicKey))
		refuse("publicKey");
	if (!IsSnowflake(settings.guild))
		refuse("guild");
	if (!IsSnowflake(settings.role))
		refuse("role");
	if (!settings.proxy.empty() && !Address(settings.proxy))
		refuse("proxy");
	if (settings.welcome.size() > kMaxWelcomeBytes ||
	    !std::ranges::all_of(
	        settings.welcome, [](char c) { return c == '\n' || IsPrintableAscii({&c, 1}); }))
		refuse("welcome");
}


Settings ReadSettings(const std::filesystem::path &path)
{
	RegisterSettings();
	const std::optional<std::vector<std::byte>> bytes = Jettison::Core::TryReadFile(path);
	if (!bytes)
		throw std::runtime_error{
		    std::format("the Discord settings file {} cannot be read", path.string())};
	try
	{
		auto settings = Jettison::Serialise::YamlArchive::Read<Settings>(
		    Jettison::Core::AsText(*bytes), kSettingsVersion);
		CheckSettings(settings);
		return settings;
	}
	catch (const std::exception &error)
	{
		throw std::runtime_error{
		    std::format("the Discord settings file {} is not one: {}", path.string(), error.what())};
	}
}


RateLimit::RateLimit(std::size_t most, std::int64_t windowSeconds, std::size_t keys)
    : m_most{most}, m_windowSeconds{windowSeconds}, m_keys{keys}
{
}


bool RateLimit::Allow(const std::string &key, std::int64_t now)
{
	auto found = m_windows.find(key);
	if (found == m_windows.end())
	{
		if (m_windows.size() >= m_keys)
			std::erase_if(
			    m_windows,
			    [&](const auto &entry) { return now - entry.second.start >= m_windowSeconds; });
		if (m_windows.size() >= m_keys)
			return false;
		found = m_windows.emplace(key, Window{.start = now, .count = 0}).first;
	}
	else if (now - found->second.start >= m_windowSeconds)
		found->second = Window{.start = now, .count = 0};
	if (found->second.count >= m_most)
		return false;
	++found->second.count;
	return true;
}


std::string Join(
    Remote::TokenFile &file, const std::string &user, const std::string &username,
    const std::optional<std::string> &email)
{
	if (Remote::Banned(file, user))
		throw std::invalid_argument{"You cannot join this server."};
	const auto linked = std::ranges::find_if(
	    file.tokens, [&](const Remote::Credential &account)
	    { return account.kind == ActorKind::Principal && account.discord == user; });
	if (linked != file.tokens.end())
	{
		if (linked->role != Remote::Role::Player)
			throw std::invalid_argument{
			    "Your account's token is issued by the server's operator alone."};
		if (linked->locked)
			throw std::invalid_argument{"Your account is locked out: ask the server's operator."};
		try
		{
			return Remote::Issue(file, ActorKind::Principal, linked->id);
		}
		catch (const std::invalid_argument &)
		{
			throw std::invalid_argument{"You cannot join this server."};
		}
	}

	if (Remote::Find(file, ActorKind::Principal, username) != nullptr ||
	    std::ranges::find(file.retired, username) != file.retired.end())
		throw std::invalid_argument{
		    std::format("The name {} is taken on this server: ask its operator.", username)};
	if (!email)
		throw std::invalid_argument{"Your first /join needs your email: /join email:you@example.org"};
	std::string token;
	try
	{
		token = Remote::Issue(file, ActorKind::Principal, username, email);
	}
	catch (const std::invalid_argument &)
	{
		throw std::invalid_argument{
		    "That email cannot be used here: check it, or ask the server's operator."};
	}
	Remote::Find(file, ActorKind::Principal, username)->discord = user;
	return token;
}


Endpoint::Endpoint(
    Settings settings, std::filesystem::path tokens, std::function<void(std::string_view)> log)
    : m_settings{std::move(settings)}, m_tokens{std::move(tokens)}, m_log{std::move(log)},
      m_requests{kRequestsPerMinute, kMinuteSeconds, kTrackedKeys},
      m_joins{kJoinsPerWindow, kJoinWindowSeconds, kTrackedKeys}
{
	CheckSettings(m_settings);
	if (sodium_init() < 0)
		throw std::runtime_error{"libsodium cannot start"};
	if (!m_settings.proxy.empty())
		m_settings.proxy = *Address(m_settings.proxy);
	// CheckSettings refused any other.
	m_publicKey = *Jettison::Vfs::ParsePackKey(m_settings.publicKey);
}


std::optional<Response> Endpoint::Screen(
    const RequestHead &head, std::string_view peer, std::int64_t now)
{
	if (head.target != m_settings.path)
		return Response{kNotFound};
	std::string client = Address(peer).value_or(std::string{peer});
	if (!m_settings.proxy.empty() && client == m_settings.proxy && !head.forwardedFor.empty())
	{
		// The proxy adds the address it was reached from last.
		const std::size_t comma = head.forwardedFor.rfind(',');
		std::string_view last{head.forwardedFor};
		if (comma != std::string::npos)
			last.remove_prefix(comma + 1);
		while (!last.empty() && last.front() == ' ')
			last.remove_prefix(1);
		const std::optional<std::string> forwarded = Address(last);
		if (!forwarded)
			return Response{kBadRequest};
		client = *forwarded;
	}
	const std::scoped_lock lock{m_mutex};
	if (!m_requests.Allow(client, now))
		return Response{kTooManyRequests};
	return std::nullopt;
}


bool Endpoint::Verify(const RequestHead &head, std::string_view body, std::int64_t now)
{
	static const std::regex signature{"[0-9A-Fa-f]{128}"};
	static const std::regex timestamp{"[0-9]{1,12}"};
	if (!Matches(head.signature, kSignatureHexBytes, signature) ||
	    !Matches(head.timestamp, kMaxTimestampBytes, timestamp))
		return false;
	const std::int64_t when = Jettison::Core::ParseNumber<std::int64_t>(head.timestamp).value_or(0);
	if (when < now - kSignatureAgeSeconds || when > now + kSignatureAgeSeconds)
		return false;

	std::array<unsigned char, crypto_sign_BYTES> bytes{};
	std::size_t length = 0;
	if (sodium_hex2bin(
	        bytes.data(), bytes.size(), head.signature.data(), head.signature.size(), nullptr, &length,
	        nullptr) != 0 ||
	    length != bytes.size())
		return false;
	std::string message;
	message.reserve(head.timestamp.size() + body.size());
	message += head.timestamp;
	message += body;
	if (crypto_sign_verify_detached(
	        bytes.data(), reinterpret_cast<const unsigned char *>(message.data()), message.size(),
	        reinterpret_cast<const unsigned char *>(m_publicKey.data())) != 0)
		return false;

	// A request answered once is not answered again while its timestamp would pass.
	const std::string digest = Jettison::Net::DigestToken(message);
	const std::scoped_lock lock{m_mutex};
	std::erase_if(m_answered, [&](const auto &entry) { return entry.second < now; });
	if (m_answered.contains(digest) || m_answered.size() >= kMaxAnswered)
		return false;
	m_answered.emplace(digest, when + kSignatureAgeSeconds);
	return true;
}


Response Endpoint::Handle(
    const RequestHead &head, std::string_view body, std::int64_t now,
    std::chrono::steady_clock::time_point issueBy)
{
	if (!Verify(head, body, now))
	{
		m_log("refused a request whose signature is not the application's, or was answered before");
		return Response{kUnauthorized};
	}
	try
	{
		const YAML::Node interaction = YAML::Load(std::string{body});
		if (!interaction.IsMap())
			return Response{kBadRequest};
		const int type = interaction["type"].as<int>();
		if (type == kPing)
			return Response{kOk, std::format(R"({{"type":{}}})", kPong)};
		if (type == kApplicationCommand)
			return Answer(interaction, now, issueBy);
	}
	catch (const YAML::Exception &)
	{
		m_log("refused a signed request that is not an interaction");
	}
	return Response{kBadRequest};
}


Response Endpoint::Answer(
    const YAML::Node &interaction, std::int64_t now, std::chrono::steady_clock::time_point issueBy)
{
	static const std::regex name{"[a-z_]{1,32}"};
	static const std::regex email{"[!-~]{1,254}"};
	static const std::regex snowflake{"[1-9][0-9]{0,19}"};
	const YAML::Node data = interaction["data"];
	const YAML::Node member = interaction["member"];
	if (!data.IsMap() || Text(data["name"], kMaxNameBytes, name) != "join")
		return Reply("Manifest knows /join alone.");
	if (!member.IsMap() ||
	    Text(interaction["guild_id"], kMaxSnowflakeBytes, snowflake) != m_settings.guild)
		return Reply("Use /join in the game's Discord server.");

	const YAML::Node user = member["user"];
	const std::optional<std::string> id =
	    user.IsMap() ? Text(user["id"], kMaxSnowflakeBytes, snowflake) : std::nullopt;
	if (!id)
		return Response{kBadRequest};
	const YAML::Node username = user["username"];
	if (!username.IsScalar() || !IsUsername(username.Scalar()))
		return Reply("Your Discord username must be a new one, of lower-case letters, digits, _ and .");
	if (member["pending"].IsDefined() && member["pending"].as<bool>())
		return Reply("Finish the server's membership screening first.");

	const YAML::Node roles = member["roles"];
	if (!roles.IsSequence() || roles.size() > kMaxRoles)
		return Response{kBadRequest};
	const bool invited = std::ranges::any_of(
	    roles, [&](const YAML::Node &role)
	    { return Text(role, kMaxSnowflakeBytes, snowflake) == m_settings.role; });
	if (!invited)
		return Reply("You need the server's player role to join: ask a moderator.");

	std::optional<std::string> given;
	const YAML::Node options = data["options"];
	if (options.IsDefined())
	{
		if (!options.IsSequence() || options.size() > kMaxOptions)
			return Response{kBadRequest};
		for (const YAML::Node &option : options)
			if (option.IsMap() && Text(option["name"], kMaxNameBytes, name) == "email")
			{
				given = Text(option["value"], kMaxEmailBytes, email);
				if (!given)
					return Reply(
					    "That email cannot be used here: check it, or ask the server's operator.");
			}
	}

	{
		const std::scoped_lock lock{m_mutex};
		if (!m_joins.Allow(*id, now))
			return Reply("You have asked to join often lately: try again in ten minutes.");
	}
	const std::string who = std::format("{} ({})", username.Scalar(), *id);
	try
	{
		// The file's lock holds off this process's other joins as it does the operator's tools.
		std::string token;
		Remote::EditTokens(
		    m_tokens,
		    [&](Remote::TokenFile &file)
		    {
			    if (std::chrono::steady_clock::now() >= issueBy)
				    throw std::runtime_error{"no time is left to reply"};
			    token = Join(file, *id, username.Scalar(), given);
		    },
		    std::chrono::duration_cast<std::chrono::milliseconds>(
		        issueBy - std::chrono::steady_clock::now()));
		m_log(std::format("issued a token to {}", who));
		std::string content = std::format(
		    "Your Manifest token, which you alone see here: keep it secret.\n`{}`\nIt replaces any "
		    "token you had.",
		    token);
		if (!m_settings.welcome.empty())
			content += std::format("\n\n{}", m_settings.welcome);
		return Reply(content);
	}
	catch (const std::invalid_argument &refusal)
	{
		m_log(std::format("refused {}: {}", who, refusal.what()));
		return Reply(refusal.what());
	}
	catch (const std::runtime_error &error)
	{
		m_log(std::format("could not issue {} a token: {}", who, error.what()));
		return Reply("The server cannot make your account just now: try again later.");
	}
}
} // namespace Manifest::Discord
