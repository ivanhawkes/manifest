#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <manifest/command/Request.h>

namespace Manifest::Remote
{
// A player account's role (L01, D-148): an admin's powers are the server's account commands, which
// an admin account itself is changed by only on the server; a moderator's are not yet known; a
// player has none.
enum class Role
{
	Player,
	Moderator,
	Admin
};

// Each enumeration's count, raised with each enumerator added: its registration refuses fewer names
// (Reflect's ExpectCount).
inline constexpr std::size_t kRoleCount = 3;

// An account the server's operator made: the actor it names, its token's digest
// (Jettison::Net::DigestToken), never the token, and for a player its email, its role and whether it
// is locked out. One per actor: issuing again replaces its token. A revoked token leaves the digest
// empty, which no token matches, until one is issued again.
struct Credential
{
	std::string digest;
	Command::ActorKind kind{Command::ActorKind::Principal};
	std::string id;
	std::string email{};
	Role role{Role::Player};
	bool locked{false};

	// The Discord ID of the member a player's account was made for by /join (D-151), or empty.
	std::string discord{};
};

// The server's accounts, as the token CLI writes them: a YAML file of accounts; the digests of the
// emails and usernames banned, which outlive the accounts deleted; the random secret
// they are digested with, made with the first ban; and the players deleted whose companies the
// server hands to the AI (Policy::Retire).
struct TokenFile
{
	std::vector<Credential> tokens;
	std::string secret{};
	std::vector<std::string> banned{};
	std::vector<std::string> retired{};
};

// How long a tool's edit of the token file waits for another's lock on it: long enough for another
// tool's durable write.
inline constexpr std::chrono::milliseconds kTokenLockWait{2'000};

// Throws std::runtime_error naming the file when it cannot be read or is not a token file.
TokenFile ReadTokens(const std::filesystem::path &path);

// Replaces the file whole and durably (Jettison::Core::WriteFileDurably), so a server reading it, or a
// power cut, never leaves half of one. Throws std::runtime_error naming the file when it cannot.
void WriteTokens(const std::filesystem::path &path, const TokenFile &file);

// The file read, changed and written again while its lock file, the path with ".lock" added, is held
// (Jettison::Core::FileLock), so the CLI, the console and the server never write over each other's
// change; a file not there is changed from empty. Waits for the lock up to wait: the server's loop,
// which steps the world, waits for none. Throws what the change throws, writing nothing, and
// std::runtime_error naming the file when the lock is not had or the file cannot be read or written.
void EditTokens(
    const std::filesystem::path &path, const std::function<void(TokenFile &)> &change,
    std::chrono::milliseconds wait = kTokenLockWait);

// The credential the token matches, compared in constant time; none for a token issued to nobody.
std::optional<Credential> Resolve(const TokenFile &file, std::string_view token);

// Whether the email or username is banned.
bool Banned(const TokenFile &file, std::string_view value);

// The actor's account, or null for none.
Credential *Find(TokenFile &file, Command::ActorKind kind, std::string_view id);

// The account commands (L01, D-148), each refusing with std::invalid_argument, its message the reason,
// and writing nothing to the file when it does.

// Issues the actor a new token, returned to be handed over once: the actor's account with its token
// replaced, its email and role kept but for those given, or a new account, a player's of the email,
// a player unless the role is given. Refused for a player's new account with no email, an email that
// is not one (empty, over 254 bytes, with no @ or with spaces or control characters) or that another
// account has, a banned username or email, and a deleted player's (TokenFile::retired); and a role or
// email given to an administrator.
std::string Issue(
    TokenFile &file, Command::ActorKind kind, const std::string &id,
    const std::optional<std::string> &email = std::nullopt,
    const std::optional<Role> &role = std::nullopt);

// The actor's token taken away, its account kept. Refused for no account or no token.
void Revoke(TokenFile &file, Command::ActorKind kind, std::string_view id);

// A player locked out, keeping their account and token, or let back in. Refused for no such player.
void Lock(TokenFile &file, std::string_view id, bool locked);

// A player's role. Refused for no such player.
void SetRole(TokenFile &file, std::string_view id, Role role);

// A player's account deleted: their email and token gone, their ID kept among the retired for the
// server to hand their company to the AI, and with ban their username, email and Discord ID banned.
// Refused for no such player.
void Delete(TokenFile &file, std::string_view id, bool ban);

// An account command as manifest-token and the console take it: its verb (issue, revoke, lock,
// unlock, role, delete or list), its actor's kind and ID, and what it gives.
struct AccountCommand
{
	std::string verb;
	Command::ActorKind kind{Command::ActorKind::Principal};
	std::string id;
	std::optional<std::string> email;
	std::optional<Role> role;
	bool ban{false};
};

// The words' command: issue principal <id> [--email <email>] [--role player|moderator|admin], issue
// administrator <id>, revoke principal|administrator <id>, lock <id>, unlock <id>, role <id>
// player|moderator|admin, delete <id> [--ban] or list; none for words that are not one.
std::optional<AccountCommand> ParseAccountCommand(std::span<const std::string_view> words);

// The usage of the words ParseAccountCommand takes, a line for each form.
inline constexpr std::string_view kAccountUsage =
    "issue principal <id> [--email <email>] [--role player|moderator|admin]\n"
    "issue|revoke principal|administrator <id>\n"
    "lock|unlock <id>\n"
    "role <id> player|moderator|admin\n"
    "delete <id> [--ban]\n"
    "list\n";

// Runs the command on the token file at the path, through EditTokens but for list: what it prints,
// the token issued or a line for each account (its kind, ID, role, email, and whether it has no token
// or is locked, and its Discord ID), or nothing. Throws as the command and EditTokens do.
std::string RunAccountCommand(const std::filesystem::path &path, const AccountCommand &command);

// The same on the file in hand, but for list, which it refuses: the token issued, or nothing.
std::string RunAccountCommand(TokenFile &file, const AccountCommand &command);

// What a role is called on a command line: player, moderator or admin.
std::string_view RoleName(Role role);
} // namespace Manifest::Remote
