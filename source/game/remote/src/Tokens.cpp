#include <manifest/remote/Tokens.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <thread>

#include <jettison/core/File.h>
#include <jettison/core/FileLock.h>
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


// Trimmed and in lower case, as a ban compares it.
std::string Normalised(std::string_view value)
{
	const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
	while (!value.empty() && space(value.front()))
		value.remove_prefix(1);
	while (!value.empty() && space(value.back()))
		value.remove_suffix(1);
	std::string lowered{value};
	std::ranges::transform(
	    lowered, lowered.begin(),
	    [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
	return lowered;
}


bool IsEmail(std::string_view email)
{
	return !email.empty() && email.size() <= kMaxEmailBytes &&
	       email.find('@') != std::string_view::npos &&
	       std::ranges::none_of(
	           email,
	           [](char c)
	           {
		           const auto byte = static_cast<unsigned char>(c);
		           return std::isspace(byte) != 0 || std::iscntrl(byte) != 0;
	           });
}


Credential &Player(TokenFile &file, std::string_view id)
{
	Credential *pAccount = Find(file, Command::ActorKind::Principal, id);
	if (pAccount == nullptr)
		throw std::invalid_argument{std::format("no player {} has an account", id)};
	return *pAccount;
}
} // namespace


TokenFile ReadTokens(const std::filesystem::path &path)
{
	RegisterTypes();
	std::ifstream in{path, std::ios::binary};
	if (!in)
		throw std::runtime_error{std::format("the token file {} cannot be read", path.string())};
	const std::string text{std::istreambuf_iterator<char>{in}, {}};
	try
	{
		return Jettison::Serialise::YamlArchive::Read<TokenFile>(text, kTokenFileVersion);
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


std::string BanDigest(const TokenFile &file, std::string_view value)
{
	if (file.secret.empty())
		throw std::logic_error{"a token file with no secret has no bans"};
	return Jettison::Net::DigestToken(std::format("{}:{}", file.secret, Normalised(value)));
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
		     {std::string_view{account.id}, std::string_view{account.email}})
			if (!value.empty() && !Banned(file, value))
				file.banned.push_back(BanDigest(file, value));
	}
	std::erase_if(
	    file.tokens, [&](const Credential &other)
	    { return other.kind == Command::ActorKind::Principal && other.id == id; });
	if (std::ranges::find(file.retired, id) == file.retired.end())
		file.retired.emplace_back(id);
}
} // namespace Manifest::Remote
