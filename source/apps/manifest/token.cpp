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

#include <jettison/core/Log.h>
#include <jettison/net/Key.h>

namespace
{
using Manifest::Command::ActorKind;


int Usage()
{
	std::string usage;
	std::string_view lines = Manifest::Remote::kAccountUsage;
	while (!lines.empty())
	{
		const std::size_t end = lines.find('\n');
		usage += std::format(
		    "{} manifest-token [--tokens <file>] {}\n", usage.empty() ? "usage:" : "      ",
		    lines.substr(0, end));
		lines.remove_prefix(end + 1);
	}
	usage += "       manifest-token [--key <file>] key [--replace]\n";
	std::fputs(usage.c_str(), stderr);
	return Jettison::Core::kUsageExitCode;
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
		catch (...)
		{
			std::fputs("an exception of an unknown type\n", stderr);
			return 1;
		}
	}

	const bool named = all.size() >= 2 && all[0] == "--tokens";
	const std::span<const std::string_view> arguments = std::span{all}.subspan(named ? 2 : 0);
	const std::optional<Manifest::Remote::AccountCommand> command =
	    Manifest::Remote::ParseAccountCommand(arguments);
	if (!command)
		return Usage();
	try
	{
		const std::filesystem::path path =
		    Place(named ? std::optional{all[1]} : std::nullopt, Manifest::Host::DefaultTokens);
		std::fputs(Manifest::Remote::RunAccountCommand(path, *command).c_str(), stdout);
	}
	catch (const std::exception &error)
	{
		std::fputs(std::format("{}\n", error.what()).c_str(), stderr);
		return 1;
	}
	catch (...)
	{
		std::fputs("an exception of an unknown type\n", stderr);
		return 1;
	}
	return 0;
}
