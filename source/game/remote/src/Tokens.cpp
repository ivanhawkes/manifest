#include <manifest/remote/Tokens.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <regex>
#include <stdexcept>
#include <thread>

#include <jettison/core/Bytes.h>
#include <jettison/core/File.h>
#include <jettison/core/FileLock.h>
#include <jettison/core/Text.h>
#include <jettison/net/Token.h>
#include <jettison/serialise/Archive.h>

#include <manifest/remote/Protocol.h>

namespace Manifest::Remote
{
namespace
{
constexpr Jettison::Serialise::FormatVersion kTokenFileVersion{1};

// An email's most bytes, as the mail standards bound an address.
constexpr std::size_t kMaxEmailBytes = 254;

// How long and how often an edit waits for another's lock on the file.
constexpr std::chrono::milliseconds kLockWait{2'000};
constexpr std::chrono::milliseconds kLockRetry{20};


// What std::isspace takes for white space: a ban's value is trimmed of it.
constexpr std::string_view kWhiteSpace = " \t\n\v\f\r";


// Trimmed and in lower case, as a ban compares it.
std::string Normalised(std::string_view value)
{
	return Jettison::Core::ToLowerAscii(Jettison::Core::Trim(value, kWhiteSpace));
}


// ASCII alone, in the common form: a local part of letters, digits and ._%+- and a domain of two
// labels or more, so no letter of another script that looks like a Latin one passes. Bounded before the
// pattern runs.
bool IsEmail(std::string_view email)
{
	static const std::regex form{
	    R"([A-Za-z0-9._%+-]{1,64}@[A-Za-z0-9-]{1,63}(\.[A-Za-z0-9-]{1,63}){1,8})"};
	return email.size() <= kMaxEmailBytes && std::regex_match(email.begin(), email.end(), form);
}


Credential &Player(TokenFile &file, std::string_view id)
{
	Credential *pAccount = Find(file, Command::ActorKind::Principal, id);
	if (pAccount == nullptr)
		throw std::invalid_argument{std::format("no player {} has an account", id)};
	return *pAccount;
}


// What a banned email or username is kept as: BLAKE2b of the file's secret and the value, trimmed and
// in lower case, so the file gives neither away to one who guesses addresses without the secret.
// Throws std::logic_error for a file with no secret.
std::string BanDigest(const TokenFile &file, std::string_view value)
{
	if (file.secret.empty())
		throw std::logic_error{"a token file with no secret has no bans"};
	return Jettison::Net::DigestToken(std::format("{}:{}", file.secret, Normalised(value)));
}
} // namespace


TokenFile ReadTokens(const std::filesystem::path &path)
{
	RegisterTypes();
	const std::optional<std::vector<std::byte>> bytes = Jettison::Core::TryReadFile(path);
	if (!bytes)
		throw std::runtime_error{std::format("the token file {} cannot be read", path.string())};
	try
	{
		return Jettison::Serialise::YamlArchive::Read<TokenFile>(
		    Jettison::Core::AsText(*bytes), kTokenFileVersion);
	}
	catch (const std::exception &error)
	{
		throw std::runtime_error{
		    std::format("the token file {} is not one: {}", path.string(), error.what())};
	}
}


void WriteTokens(const std::filesystem::path &path, const TokenFile &file)
{
	RegisterTypes();
	Jettison::Core::WriteFileDurably(
	    path, std::string_view{Jettison::Serialise::YamlArchive::Write(file, kTokenFileVersion)});
}


void EditTokens(const std::filesystem::path &path, const std::function<void(TokenFile &)> &change)
{
	std::filesystem::path lockPath = path;
	lockPath += ".lock";
	const auto until = std::chrono::steady_clock::now() + kLockWait;
	std::optional<Jettison::Core::FileLock> lock = Jettison::Core::FileLock::TryAcquire(lockPath);
	while (!lock && std::chrono::steady_clock::now() < until)
	{
		std::this_thread::sleep_for(kLockRetry);
		lock = Jettison::Core::FileLock::TryAcquire(lockPath);
	}
	if (!lock)
		throw std::runtime_error{std::format(
		    "the token file {} is being changed by {}", path.string(),
		    Jettison::Core::FileLock::HolderOf(lockPath))};
	TokenFile file = std::filesystem::exists(path) ? ReadTokens(path) : TokenFile{};
	change(file);
	WriteTokens(path, file);
}


std::optional<Credential> Resolve(const TokenFile &file, std::string_view token)
{
	for (const Credential &credential : file.tokens)
		if (Jettison::Net::TokenMatches(token, credential.digest))
			return credential;
	return std::nullopt;
}


bool Banned(const TokenFile &file, std::string_view value)
{
	return !file.secret.empty() &&
	       std::ranges::find(file.banned, BanDigest(file, value)) != file.banned.end();
}


Credential *Find(TokenFile &file, Command::ActorKind kind, std::string_view id)
{
	const auto found = std::ranges::find_if(
	    file.tokens,
	    [&](const Credential &account) { return account.kind == kind && account.id == id; });
	return found == file.tokens.end() ? nullptr : &*found;
}


std::string Issue(
    TokenFile &file, Command::ActorKind kind, const std::string &id,
    const std::optional<std::string> &email, const std::optional<Role> &role)
{
	const bool player = kind == Command::ActorKind::Principal;
	if (!player && (email || role))
		throw std::invalid_argument{"an administrator has no email or role"};
	if (email && !IsEmail(*email))
		throw std::invalid_argument{std::format("{} is not an email", *email)};
	Credential *pAccount = Find(file, kind, id);
	if (player && pAccount == nullptr && !email)
		throw std::invalid_argument{std::format("a new player, {}, needs an email", id)};
	if (Banned(file, id) || (email && Banned(file, *email)))
		throw std::invalid_argument{std::format("{} or their email is banned", id)};

	// The world has handed a deleted player's company to the AI, and refuses their principal's token.
	if (player && pAccount == nullptr && std::ranges::find(file.retired, id) != file.retired.end())
		throw std::invalid_argument{std::format("{} was deleted, and their company is the AI's", id)};
	if (email && std::ranges::any_of(
	                 file.tokens, [&](const Credential &other)
	                 { return &other != pAccount && Normalised(other.email) == Normalised(*email); }))
		throw std::invalid_argument{std::format("another account has the email {}", *email)};

	std::string token = Jettison::Net::GenerateToken();
	if (pAccount == nullptr)
		pAccount = &file.tokens.emplace_back(Credential{.digest = {}, .kind = kind, .id = id});
	pAccount->digest = Jettison::Net::DigestToken(token);
	if (email)
		pAccount->email = *email;
	if (role)
		pAccount->role = *role;
	return token;
}


void Revoke(TokenFile &file, Command::ActorKind kind, std::string_view id)
{
	Credential *pAccount = Find(file, kind, id);
	if (pAccount == nullptr || pAccount->digest.empty())
		throw std::invalid_argument{std::format("{} has no token", id)};
	pAccount->digest.clear();
}


void Lock(TokenFile &file, std::string_view id, bool locked)
{
	Player(file, id).locked = locked;
}


void SetRole(TokenFile &file, std::string_view id, Role role)
{
	Player(file, id).role = role;
}


void Delete(TokenFile &file, std::string_view id, bool ban)
{
	const Credential account = Player(file, id);
	if (ban)
	{
		if (file.secret.empty())
			file.secret = Jettison::Net::GenerateToken();
		for (const std::string_view value :
		     {std::string_view{account.id}, std::string_view{account.email},
		      std::string_view{account.discord}})
			if (!value.empty() && !Banned(file, value))
				file.banned.push_back(BanDigest(file, value));
	}
	std::erase_if(
	    file.tokens, [&](const Credential &other)
	    { return other.kind == Command::ActorKind::Principal && other.id == id; });
	if (std::ranges::find(file.retired, id) == file.retired.end())
		file.retired.emplace_back(id);
}


namespace
{
std::optional<Role> RoleNamed(std::string_view name)
{
	for (const Role role : {Role::Player, Role::Moderator, Role::Admin})
		if (RoleName(role) == name)
			return role;
	return std::nullopt;
}


bool IsId(std::string_view id)
{
	return !id.empty() && id.size() <= Command::kMaxActorIdBytes;
}
} // namespace


std::string_view RoleName(Role role)
{
	return role == Role::Admin ? "admin" : role == Role::Moderator ? "moderator" : "player";
}


std::optional<AccountCommand> ParseAccountCommand(std::span<const std::string_view> words)
{
	if (words.empty())
		return std::nullopt;
	AccountCommand command{
	    .verb = std::string{words[0]},
	    .kind = Command::ActorKind::Principal,
	    .id = {},
	    .email = {},
	    .role = {},
	    .ban = false};
	const std::string_view verb = words[0];
	if (verb == "list")
		return words.size() == 1 ? std::optional{command} : std::nullopt;
	if (verb == "issue" || verb == "revoke")
	{
		if (words.size() < 3 || (words[1] != "principal" && words[1] != "administrator") ||
		    !IsId(words[2]))
			return std::nullopt;
		command.kind =
		    words[1] == "principal" ? Command::ActorKind::Principal : Command::ActorKind::Administrator;
		command.id = words[2];
		std::span<const std::string_view> rest = words.subspan(3);
		while (verb == "issue" && rest.size() >= 2)
		{
			if (rest[0] == "--email")
				command.email = std::string{rest[1]};
			else if (rest[0] == "--role" && RoleNamed(rest[1]))
				command.role = RoleNamed(rest[1]);
			else
				return std::nullopt;
			rest = rest.subspan(2);
		}
		return rest.empty() ? std::optional{command} : std::nullopt;
	}
	if (words.size() < 2 || !IsId(words[1]))
		return std::nullopt;
	command.id = words[1];
	if ((verb == "lock" || verb == "unlock") && words.size() == 2)
		return command;
	if (verb == "role" && words.size() == 3 && RoleNamed(words[2]))
	{
		command.role = RoleNamed(words[2]);
		return command;
	}
	if (verb == "delete" && (words.size() == 2 || (words.size() == 3 && words[2] == "--ban")))
	{
		command.ban = words.size() == 3;
		return command;
	}
	return std::nullopt;
}


std::string RunAccountCommand(const std::filesystem::path &path, const AccountCommand &command)
{
	if (command.verb == "list")
	{
		std::string listed;
		if (!std::filesystem::exists(path))
			return listed;
		for (const Credential &account : ReadTokens(path).tokens)
		{
			const bool player = account.kind == Command::ActorKind::Principal;
			listed += std::format(
			    "{} {}{}{}{}{}{}\n", player ? "principal" : "administrator", account.id,
			    player ? std::format(" {}", RoleName(account.role)) : std::string{},
			    account.email.empty() ? std::string{} : std::format(" {}", account.email),
			    account.digest.empty() ? " (no token)" : "", account.locked ? " (locked)" : "",
			    account.discord.empty() ? std::string{}
			                            : std::format(" (discord {})", account.discord));
		}
		return listed;
	}
	std::string token;
	EditTokens(path, [&](TokenFile &file) { token = RunAccountCommand(file, command); });
	return token.empty() ? token : token + "\n";
}


std::string RunAccountCommand(TokenFile &file, const AccountCommand &command)
{
	if (command.verb == "issue")
		return Issue(file, command.kind, command.id, command.email, command.role);
	if (command.verb == "revoke")
		Revoke(file, command.kind, command.id);
	else if (command.verb == "lock" || command.verb == "unlock")
		Lock(file, command.id, command.verb == "lock");
	else if (command.verb == "role" && command.role)
		SetRole(file, command.id, *command.role);
	else if (command.verb == "delete")
		Delete(file, command.id, command.ban);
	else
		throw std::invalid_argument{std::format("{} is not an account command", command.verb)};
	return {};
}
} // namespace Manifest::Remote
