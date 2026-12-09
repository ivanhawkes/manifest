// manifest-token [--tokens <file>] issue principal <id> [--email <email>] [--role
// player|moderator|admin], or issue administrator <id>: issues the actor a new bearer token, printed
// once on stdout, and keeps only its digest in the file: a new player's account needs their email; a
// player's role is a player's unless given. Issuing again replaces the token, keeping the account (L01,
// D-148). manifest-token [--tokens <file>] revoke principal|administrator <id>: takes the actor's token
// away, keeping their account. lock <id> and unlock <id> lock a player out and let them back in; role
// <id> player|moderator|admin sets their role; delete <id> [--ban] deletes their account, their company
// passing to the AI, and with --ban bans their username and email; list prints every account. A
// running server reads the file again and closes the sessions of a token revoked or replaced and of
// an account locked or deleted. Only here, on the server, is an admin's account made or changed.
// manifest-token [--key <file>] key [--replace]: makes the server's key pair, keeps the secret in the
// file, its owner's alone, and prints the public half once on stdout, for every client to pin. It
// refuses to replace a key there unless told to, since every client would need the new one.
// The files default to Manifest::Host::DefaultTokens and DefaultServerKey, their directory made private
// when it is first written to. A command refused (an actor with no account or token, a banned name, a
// key already there) or a file that cannot be found, read or written, exits 1; a bad command line 2.
#include <manifest/command/Request.h>
#include <manifest/host/Locations.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Tokens.h>

#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/net/Key.h>

namespace
{
using Manifest::Command::ActorKind;


int Usage()
{
	std::fputs(
	    "usage: manifest-token [--tokens <file>] issue principal <id> [--email <email>] "
	    "[--role player|moderator|admin]\n"
	    "       manifest-token [--tokens <file>] issue|revoke principal|administrator <id>\n"
	    "       manifest-token [--tokens <file>] lock|unlock <id>\n"
	    "       manifest-token [--tokens <file>] role <id> player|moderator|admin\n"
	    "       manifest-token [--tokens <file>] delete <id> [--ban]\n"
	    "       manifest-token [--tokens <file>] list\n"
	    "       manifest-token [--key <file>] key [--replace]\n",
	    stderr);
	return 2;
}


// The path named, or the default, whose directory is made private to its owner.
std::filesystem::path Place(
    const std::optional<std::string_view> &named, std::filesystem::path (*fallback)())
{
	if (named)
		return *named;
	std::filesystem::path path = fallback();
	Manifest::Host::MakePrivateDirectories(path.parent_path());
	return path;
}


int MakeKey(const std::optional<std::string_view> &named, bool replace)
{
	const std::filesystem::path path = Place(named, Manifest::Host::DefaultServerKey);
	if (!replace && std::filesystem::exists(path))
	{
		std::fputs(
		    std::format(
		        "{} already holds a key: --replace makes a new one, which every client must then pin\n",
		        path.string())
		        .c_str(),
		    stderr);
		return 1;
	}
	const Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	Manifest::Remote::WriteServerKey(path, key.secretKey);
	std::puts(key.publicKey.c_str());
	return 0;
}

// A command line's account command: its verb, its actor's kind and ID, and what it gives.
struct AccountCommand
{
	std::string_view verb;
	ActorKind kind{ActorKind::Principal};
	std::string id;
	std::optional<std::string> email;
	std::optional<Manifest::Remote::Role> role;
	bool ban{false};
};


std::optional<Manifest::Remote::Role> RoleNamed(std::string_view name)
{
	using Manifest::Remote::Role;
	if (name == "player")
		return Role::Player;
	if (name == "moderator")
		return Role::Moderator;
	if (name == "admin")
		return Role::Admin;
	return std::nullopt;
}


std::string_view RoleName(Manifest::Remote::Role role)
{
	using Manifest::Remote::Role;
	return role == Role::Admin ? "admin" : role == Role::Moderator ? "moderator" : "player";
}


bool IsId(std::string_view id)
{
	return !id.empty() && id.size() <= Manifest::Command::kMaxActorIdBytes;
}


// The command the arguments after --tokens make, or none for a bad command line.
std::optional<AccountCommand> Parse(std::span<const std::string_view> arguments)
{
	if (arguments.empty())
		return std::nullopt;
	AccountCommand command{
	    .verb = arguments[0],
	    .kind = ActorKind::Principal,
	    .id = {},
	    .email = {},
	    .role = {},
	    .ban = false};
	const std::string_view verb = command.verb;
	if (verb == "list")
		return arguments.size() == 1 ? std::optional{command} : std::nullopt;
	if (verb == "issue" || verb == "revoke")
	{
		if (arguments.size() < 3 || (arguments[1] != "principal" && arguments[1] != "administrator") ||
		    !IsId(arguments[2]))
			return std::nullopt;
		command.kind = arguments[1] == "principal" ? ActorKind::Principal : ActorKind::Administrator;
		command.id = arguments[2];
		std::span<const std::string_view> rest = arguments.subspan(3);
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
	if (arguments.size() < 2 || !IsId(arguments[1]))
		return std::nullopt;
	command.id = arguments[1];
	if ((verb == "lock" || verb == "unlock") && arguments.size() == 2)
		return command;
	if (verb == "role" && arguments.size() == 3 && RoleNamed(arguments[2]))
	{
		command.role = RoleNamed(arguments[2]);
		return command;
	}
	if (verb == "delete" &&
	    (arguments.size() == 2 || (arguments.size() == 3 && arguments[2] == "--ban")))
	{
		command.ban = arguments.size() == 3;
		return command;
	}
	return std::nullopt;
}


// Runs the command on the file: the token issued, or nothing.
std::string Run(Manifest::Remote::TokenFile &file, const AccountCommand &command)
{
	namespace Remote = Manifest::Remote;
	if (command.verb == "issue")
		return Remote::Issue(file, command.kind, command.id, command.email, command.role);
	if (command.verb == "revoke")
		Remote::Revoke(file, command.kind, command.id);
	else if (command.verb == "lock" || command.verb == "unlock")
		Remote::Lock(file, command.id, command.verb == "lock");
	else if (command.verb == "role")
		Remote::SetRole(file, command.id, *command.role);
	else
		Remote::Delete(file, command.id, command.ban);
	return {};
}


// Every account, a line each: its kind and ID, role, email, and whether it has a token or is locked.
void List(const Manifest::Remote::TokenFile &file)
{
	for (const Manifest::Remote::Credential &account : file.tokens)
	{
		const bool player = account.kind == ActorKind::Principal;
		std::puts(
		    std::format(
		        "{} {}{}{}{}{}", player ? "principal" : "administrator", account.id,
		        player ? std::format(" {}", RoleName(account.role)) : std::string{},
		        account.email.empty() ? std::string{} : std::format(" {}", account.email),
		        account.digest.empty() ? " (no token)" : "", account.locked ? " (locked)" : "")
		        .c_str());
	}
}
} // namespace


int main(int argc, char **argv)
{
	const std::vector<std::string_view> all(argv + 1, argv + argc);
	const bool keyNamed = all.size() >= 2 && all[0] == "--key";

	// key, then --replace or nothing.
	const std::span<const std::string_view> keyArguments = std::span{all}.subspan(keyNamed ? 2 : 0);
	if (!keyArguments.empty() && keyArguments[0] == "key")
	{
		if (keyArguments.size() > 2 || (keyArguments.size() == 2 && keyArguments[1] != "--replace"))
			return Usage();
		try
		{
			return MakeKey(keyNamed ? std::optional{all[1]} : std::nullopt, keyArguments.size() == 2);
		}
		catch (const std::exception &error)
		{
			std::fputs(std::format("{}\n", error.what()).c_str(), stderr);
			return 1;
		}
	}

	const bool named = all.size() >= 2 && all[0] == "--tokens";
	const std::span<const std::string_view> arguments = std::span{all}.subspan(named ? 2 : 0);
	const std::optional<AccountCommand> command = Parse(arguments);
	if (!command)
		return Usage();
	try
	{
		const std::filesystem::path path =
		    Place(named ? std::optional{all[1]} : std::nullopt, Manifest::Host::DefaultTokens);
		if (command->verb == "list")
		{
			if (std::filesystem::exists(path))
				List(Manifest::Remote::ReadTokens(path));
			return 0;
		}
		std::string token;
		Manifest::Remote::EditTokens(
		    path, [&](Manifest::Remote::TokenFile &file) { token = Run(file, *command); });
		if (!token.empty())
			std::puts(token.c_str());
	}
	catch (const std::exception &error)
	{
		std::fputs(std::format("{}\n", error.what()).c_str(), stderr);
		return 1;
	}
	return 0;
}
