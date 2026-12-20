#include "TestHelpers.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include <doctest/doctest.h>
#include <sodium.h>
#include <sys/socket.h>

#include <jettison/core/Descriptor.h>
#include <jettison/core/FileLock.h>

#include <manifest/discord/Http.h>
#include <manifest/discord/Interactions.h>
#include <manifest/remote/Tokens.h>

using namespace Manifest::Discord;
using Manifest::Command::ActorKind;

namespace
{
constexpr std::int64_t kNow = 1'800'000'000;
constexpr std::string_view kGuild = "290926798626357999";
constexpr std::string_view kRole = "539082325061836999";

// An application's key pair, signing as Discord does: the timestamp, then the body.
struct Signer
{
	std::array<unsigned char, crypto_sign_PUBLICKEYBYTES> publicKey{};
	std::array<unsigned char, crypto_sign_SECRETKEYBYTES> secretKey{};

	Signer()
	{
		REQUIRE(sodium_init() >= 0);
		crypto_sign_keypair(publicKey.data(), secretKey.data());
	}

	std::string PublicHex() const
	{
		std::array<char, (crypto_sign_PUBLICKEYBYTES * 2) + 1> hex{};
		sodium_bin2hex(hex.data(), hex.size(), publicKey.data(), publicKey.size());
		return hex.data();
	}

	RequestHead Head(std::string_view body, std::int64_t when = kNow) const
	{
		const std::string timestamp = std::to_string(when);
		const std::string message = timestamp + std::string{body};
		std::array<unsigned char, crypto_sign_BYTES> signature{};
		crypto_sign_detached(
		    signature.data(), nullptr, reinterpret_cast<const unsigned char *>(message.data()),
		    message.size(), secretKey.data());
		std::array<char, (crypto_sign_BYTES * 2) + 1> hex{};
		sodium_bin2hex(hex.data(), hex.size(), signature.data(), signature.size());
		return {
		    .method = "POST",
		    .target = "/interactions",
		    .signature = hex.data(),
		    .timestamp = timestamp,
		    .forwardedFor = {},
		    .contentLength = body.size()};
	}
};


Settings SettingsOf(const Signer &signer, std::string welcome = {})
{
	return {
	    .address = "127.0.0.1",
	    .port = 0,
	    .path = "/interactions",
	    .publicKey = signer.PublicHex(),
	    .guild = std::string{kGuild},
	    .role = std::string{kRole},
	    .proxy = "10.0.0.1",
	    .welcome = std::move(welcome)};
}


// A /join as Discord posts it, by the member given, with their roles and the options given.
std::string JoinBody(
    std::string_view user, std::string_view username, std::string_view roles,
    std::string_view options = "", std::string_view guild = kGuild)
{
	return std::format(
	    R"({{"type":2,"token":"A_UNIQUE_TOKEN","id":"786008729715212338","guild_id":"{}",)"
	    R"("member":{{"user":{{"id":"{}","username":"{}","global_name":"Zoë 🚀","discriminator":"0"}},)"
	    R"("roles":[{}],"pending":false,"nick":null}},)"
	    R"("data":{{"type":1,"name":"join","id":"771825006014889984"{}}}}})",
	    guild, user, username, roles,
	    options.empty() ? "" : std::format(R"(,"options":[{}])", options));
}


std::string EmailOption(std::string_view email)
{
	return std::format(R"({{"type":3,"name":"email","value":"{}"}})", email);
}


// The reply's content, or none for a response that is not one.
std::optional<std::string> Content(const Response &response)
{
	const std::string_view start = R"("content":")";
	const std::size_t at = response.body.find(start);
	if (response.status != kOk || at == std::string::npos)
		return std::nullopt;
	std::string content = response.body.substr(at + start.size());
	content.resize(content.size() - 3);
	return content;
}


// The token in a reply, between its backquotes, or none.
std::optional<std::string> TokenIn(const Response &response)
{
	const std::optional<std::string> content = Content(response);
	if (!content)
		return std::nullopt;
	const std::size_t open = content->find('`');
	const std::size_t close = content->find('`', open + 1);
	if (open == std::string::npos || close == std::string::npos)
		return std::nullopt;
	return content->substr(open + 1, close - open - 1);
}


// The request answered as one that has just come.
Response Ask(Endpoint &endpoint, const RequestHead &head, std::string_view body, std::int64_t now)
{
	return endpoint.Handle(head, body, now, std::chrono::steady_clock::now() + kIssueWithin);
}


std::string Quoted(std::string_view role)
{
	return std::format(R"("{}")", role);
}
} // namespace


TEST_CASE("a request's head is read within its bounds, and refused unless it is printable ASCII")
{
	const auto status = [](std::string_view head)
	{
		const std::variant<RequestHead, Refusal> parsed = ParseHead(head);
		return std::holds_alternative<Refusal>(parsed) ? std::get<Refusal>(parsed).status : kOk;
	};
	const std::string good =
	    "POST /interactions HTTP/1.1\r\nHost: example.org\r\nContent-Length: 12\r\n"
	    "X-Signature-Ed25519: ab\r\nX-Signature-Timestamp: 17\r\n"
	    "X-Forwarded-For: 192.0.2.7";
	const std::variant<RequestHead, Refusal> parsed = ParseHead(good);
	REQUIRE(std::holds_alternative<RequestHead>(parsed));
	const auto &head = std::get<RequestHead>(parsed);
	CHECK(head.target == "/interactions");
	CHECK(head.contentLength == 12);
	CHECK(head.signature == "ab");
	CHECK(head.timestamp == "17");
	CHECK(head.forwardedFor == "192.0.2.7");

	CHECK(status("GET / HTTP/1.1\r\nContent-Length: 0") == kMethodNotAllowed);
	CHECK(status("POST / HTTP/1.1") == kLengthRequired);
	CHECK(status("POST / HTTP/2\r\nContent-Length: 0") == kBadRequest);
	CHECK(status("POST /a b HTTP/1.1\r\nContent-Length: 0") == kBadRequest);
	CHECK(status("post / HTTP/1.1\r\nContent-Length: 0") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 32769") == kContentTooLarge);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1234567") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: -1") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nContent-Length: 1") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nTransfer-Encoding: chunked") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nX-Name: caf\xc3\xa9") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nX-Nam\xd0\xb5: 1") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nX-Name: a\tb") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\n folded: 1") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\r\nContent-Length: 1\r\nNo colon") == kBadRequest);
	CHECK(status("POST / HTTP/1.1\nContent-Length: 1") == kBadRequest);
	CHECK(
	    status(
	        "POST / HTTP/1.1\r\nContent-Length: 1\r\nX-Signature-Ed25519: a\r\nX-Signature-Ed25519: "
	        "b") == kBadRequest);

	std::string many = "POST / HTTP/1.1\r\nContent-Length: 1";
	for (std::size_t header = 0; header < kMaxHeaders; ++header)
		many += "\r\nX-A: 1";
	CHECK(status(many) == kHeadersTooLarge);
	CHECK(
	    status(
	        "POST / HTTP/1.1\r\nContent-Length: 1\r\nX-A: " + std::string(kMaxHeaderLineBytes, 'a')) ==
	    kHeadersTooLarge);
	CHECK(status(std::string(kMaxHeadBytes + 1, 'P')) == kHeadersTooLarge);
	CHECK(status("POST /" + std::string(300, 'a') + " HTTP/1.1\r\nContent-Length: 1") == kBadRequest);

	const std::string response = FormatResponse({kOk, R"({"type":1})"});
	CHECK(response.starts_with("HTTP/1.1 200 OK\r\n"));
	CHECK(response.find("Content-Length: 10\r\n") != std::string::npos);
	CHECK(response.ends_with("\r\n\r\n{\"type\":1}"));
}


TEST_CASE("the settings are each of their form, and a file of them is read so")
{
	const Signer signer;
	CHECK_NOTHROW(CheckSettings(SettingsOf(signer)));
	const auto refused = [&](auto change)
	{
		Settings settings = SettingsOf(signer);
		change(settings);
		try
		{
			CheckSettings(settings);
			return false;
		}
		catch (const std::invalid_argument &)
		{
			return true;
		}
	};
	CHECK(refused([](Settings &s) { s.address = "localhost"; }));
	CHECK(refused([](Settings &s) { s.address = "１２７.0.0.1"; }));
	CHECK(refused([](Settings &s) { s.path = "interactions"; }));
	CHECK(refused([](Settings &s) { s.path = "/a b"; }));
	CHECK(refused([](Settings &s) { s.publicKey.pop_back(); }));
	CHECK(refused([](Settings &s) { s.publicKey.back() = 'g'; }));
	CHECK(refused([](Settings &s) { s.guild = "0123"; }));
	CHECK(refused([](Settings &s) { s.role = "123456789012345678901"; }));
	CHECK(refused([](Settings &s) { s.proxy = "10.0.0.256"; }));
	CHECK(refused([](Settings &s) { s.welcome = "caf\xc3\xa9"; }));
	CHECK(refused([](Settings &s) { s.welcome = std::string(kMaxWelcomeBytes + 1, 'a'); }));
	CHECK_FALSE(refused([](Settings &s) { s.address = "::1"; }));
	CHECK_FALSE(refused([](Settings &s) { s.welcome = "Server: 192.0.2.7:47720\nKey: 3c0f"; }));

	const Manifest::Test::TempFile file{std::format(
	    "version: 1\npublicKey: {}\nguild: \"{}\"\nrole: \"{}\"\nport: 47722\n", signer.PublicHex(),
	    kGuild, kRole)};
	const Settings read = ReadSettings(file.Path());
	CHECK(read.port == 47722);
	CHECK(read.address == "127.0.0.1");
	CHECK(read.guild == kGuild);
	const Manifest::Test::TempFile broken{"version: 1\npublicKey: none\n"};
	CHECK_THROWS_AS(ReadSettings(broken.Path()), std::runtime_error);
}


TEST_CASE("a limit allows its number in each window, and a flood of keys cannot grow it")
{
	RateLimit limit{2, 60, 3};
	CHECK(limit.Allow("a", 0));
	CHECK(limit.Allow("a", 1));
	CHECK_FALSE(limit.Allow("a", 2));
	CHECK(limit.Allow("a", 60));
	CHECK(limit.Allow("b", 2));
	CHECK(limit.Allow("c", 2));
	// Full, every window current: a new key is refused until one passes.
	CHECK_FALSE(limit.Allow("d", 3));
	CHECK(limit.Allow("d", 62));
}


TEST_CASE("only a request the application signed, lately and once, is answered")
{
	const Signer signer;
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(tokens.Path(), {});
	std::vector<std::string> log;
	Endpoint endpoint{
	    SettingsOf(signer), tokens.Path(), [&](std::string_view line) { log.emplace_back(line); }};

	const std::string ping = R"({"type":1})";
	const Response pong = Ask(endpoint, signer.Head(ping), ping, kNow);
	CHECK(pong.status == kOk);
	CHECK(pong.body == R"({"type":1})");
	// The same request again is a replay.
	CHECK(Ask(endpoint, signer.Head(ping), ping, kNow).status == kUnauthorized);

	const std::string other = R"({"type": 1, "id": "2"})";
	CHECK(Ask(endpoint, signer.Head(other), other + " ", kNow).status == kUnauthorized);
	CHECK(Ask(endpoint, signer.Head(other, kNow - 301), other, kNow).status == kUnauthorized);
	CHECK(Ask(endpoint, signer.Head(other, kNow + 301), other, kNow).status == kUnauthorized);
	RequestHead bad = signer.Head(other);
	bad.signature[0] = bad.signature[0] == 'a' ? 'b' : 'a';
	CHECK(Ask(endpoint, bad, other, kNow).status == kUnauthorized);
	bad = signer.Head(other);
	bad.signature += "00";
	CHECK(Ask(endpoint, bad, other, kNow).status == kUnauthorized);
	bad = signer.Head(other);
	bad.timestamp = "+" + bad.timestamp;
	CHECK(Ask(endpoint, bad, other, kNow).status == kUnauthorized);
	// Another application's signature.
	const Signer stranger;
	CHECK(Ask(endpoint, stranger.Head(other), other, kNow).status == kUnauthorized);
	CHECK(Ask(endpoint, signer.Head(other, kNow + 1), other, kNow).status == kOk);

	// Signed, but no interaction the endpoint knows.
	for (const std::string body : {R"([1, 2])", R"({"type": 3})", R"({"type": "two"})", "{"})
		CHECK(Ask(endpoint, signer.Head(body), body, kNow).status == kBadRequest);
}


TEST_CASE("the requests a client sends are limited, the proxy's by the address it names")
{
	const Signer signer;
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(tokens.Path(), {});
	Endpoint endpoint{SettingsOf(signer), tokens.Path(), [](std::string_view) {}};
	RequestHead head = signer.Head("{}");
	CHECK(endpoint.Screen(head, "192.0.2.1", kNow) == std::nullopt);

	head.target = "/other";
	REQUIRE(endpoint.Screen(head, "192.0.2.1", kNow).has_value());
	CHECK(endpoint.Screen(head, "192.0.2.1", kNow)->status == kNotFound);
	head.target = "/interactions";

	for (int request = 0; request < 29; ++request)
		CHECK(endpoint.Screen(head, "192.0.2.1", kNow) == std::nullopt);
	CHECK(endpoint.Screen(head, "192.0.2.1", kNow)->status == kTooManyRequests);
	CHECK(endpoint.Screen(head, "192.0.2.1", kNow + 60) == std::nullopt);

	// Through the proxy each client is counted for itself, by the last address the proxy added.
	head.forwardedFor = "198.51.100.1, 192.0.2.9";
	for (int request = 0; request < 30; ++request)
		CHECK(endpoint.Screen(head, "10.0.0.1", kNow) == std::nullopt);
	CHECK(endpoint.Screen(head, "10.0.0.1", kNow)->status == kTooManyRequests);
	head.forwardedFor = "192.0.2.10";
	CHECK(endpoint.Screen(head, "10.0.0.1", kNow) == std::nullopt);
	// Another than the proxy is counted for its own address, whatever it names.
	head.forwardedFor = "192.0.2.11";
	CHECK(endpoint.Screen(head, "192.0.2.12", kNow) == std::nullopt);
	head.forwardedFor = "192.0.2.9 x";
	CHECK(endpoint.Screen(head, "10.0.0.1", kNow)->status == kBadRequest);
	head.forwardedFor = "１９２.0.2.9";
	CHECK(endpoint.Screen(head, "10.0.0.1", kNow)->status == kBadRequest);

	// The proxy, its socket's peer and a client it names are the same written as IPv4 or mapped into
	// IPv6: each client still has its own allowance, and one client one.
	Settings settings = SettingsOf(signer);
	settings.proxy = "::ffff:192.0.2.1";
	Endpoint mapped{settings, tokens.Path(), [](std::string_view) {}};
	head.forwardedFor = "198.51.100.1";
	for (int request = 0; request < 30; ++request)
		CHECK(mapped.Screen(head, "192.0.2.1", kNow) == std::nullopt);
	head.forwardedFor = "::ffff:198.51.100.1";
	REQUIRE(mapped.Screen(head, "::ffff:192.0.2.1", kNow).has_value());
	CHECK(mapped.Screen(head, "::ffff:192.0.2.1", kNow)->status == kTooManyRequests);
	head.forwardedFor = "198.51.100.2";
	CHECK(mapped.Screen(head, "192.0.2.1", kNow) == std::nullopt);
}


TEST_CASE("a member with the role joins with their email, and is issued a new token on their next join")
{
	const Signer signer;
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(tokens.Path(), {});
	std::vector<std::string> log;
	Endpoint endpoint{
	    SettingsOf(signer, "Server: 192.0.2.7:47720 \"home\""), tokens.Path(),
	    [&](std::string_view line) { log.emplace_back(line); }};
	std::int64_t now = kNow;
	const auto send = [&](const std::string &body)
	{
		const std::int64_t at = now++;
		return Ask(endpoint, signer.Head(body, at), body, at);
	};

	const std::string ada = "53908232506183680";
	const Response first = send(JoinBody(ada, "ada.l", Quoted(kRole), EmailOption("ada@example.org")));
	CHECK(first.body.find(R"("flags":64)") != std::string::npos);
	CHECK(first.body.find(R"(\"home\")") != std::string::npos);
	const std::optional<std::string> token = TokenIn(first);
	REQUIRE(token.has_value());
	const Manifest::Remote::TokenFile file = Manifest::Remote::ReadTokens(tokens.Path());
	const std::optional<Manifest::Remote::Credential> account = Manifest::Remote::Resolve(file, *token);
	REQUIRE(account.has_value());
	CHECK(account->id == "ada.l");
	CHECK(account->email == "ada@example.org");
	CHECK(account->discord == ada);
	CHECK(account->role == Manifest::Remote::Role::Player);
	for (const std::string &line : log)
		CHECK(line.find(*token) == std::string::npos);

	// Again, with no email: a new token, the old one gone.
	const std::optional<std::string> second = TokenIn(send(JoinBody(ada, "ada.l", Quoted(kRole))));
	REQUIRE(second.has_value());
	const Manifest::Remote::TokenFile again = Manifest::Remote::ReadTokens(tokens.Path());
	CHECK(again.tokens.size() == 1);
	CHECK_FALSE(Manifest::Remote::Resolve(again, *token).has_value());
	CHECK(Manifest::Remote::Resolve(again, *second).has_value());

	// A fourth join in ten minutes is refused (three are allowed); after them, one is allowed again.
	CHECK(TokenIn(send(JoinBody(ada, "ada.l", Quoted(kRole)))).has_value());
	CHECK(Content(send(JoinBody(ada, "ada.l", Quoted(kRole))))
	          ->starts_with("You have asked to join often"));
	now += 600;
	CHECK(TokenIn(send(JoinBody(ada, "ada.l", Quoted(kRole)))).has_value());

	// Renamed since, the member is still the account of their Discord ID, and another member who has
	// taken the old name is not.
	const std::optional<std::string> renamed = TokenIn(send(JoinBody(ada, "ada.new", Quoted(kRole))));
	REQUIRE(renamed.has_value());
	const auto resolved = [&]
	{ return Manifest::Remote::Resolve(Manifest::Remote::ReadTokens(tokens.Path()), *renamed); };
	REQUIRE(resolved().has_value());
	CHECK(resolved()->id == "ada.l");
	CHECK(resolved()->email == "ada@example.org");
	const Response other =
	    send(JoinBody("53908232506183681", "ada.l", Quoted(kRole), EmailOption("eve@example.org")));
	CHECK_FALSE(TokenIn(other).has_value());
	CHECK(Content(other)->starts_with("The name ada.l is taken"));
	CHECK(resolved().has_value());
}


TEST_CASE("a join that cannot be answered in Discord's time issues nothing, and the old token stays")
{
	const Signer signer;
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::TokenFile file;
	const std::array<std::string, 2> old{
	    Join(file, "1", "ada", "ada@example.org"), Join(file, "2", "bea", "bea@example.org")};
	Manifest::Remote::WriteTokens(tokens.Path(), file);
	Endpoint endpoint{SettingsOf(signer), tokens.Path(), [](std::string_view) {}};
	const auto join = [&](std::string_view user, std::chrono::milliseconds within)
	{
		const std::string body = JoinBody(user, "renamed", Quoted(kRole));
		return Content(endpoint.Handle(
		                   signer.Head(body), body, kNow, std::chrono::steady_clock::now() + within))
		    .value_or("(none)");
	};
	const auto kept = [&]
	{
		const Manifest::Remote::TokenFile now = Manifest::Remote::ReadTokens(tokens.Path());
		for (const std::string &token : old)
			CHECK(Manifest::Remote::Resolve(now, token).has_value());
	};
	constexpr std::string_view kBusy = "The server cannot make your account just now";

	// Two at once while the operator's tool holds the file: both give up in their own time, the second
	// not waiting the first's out before its own.
	std::filesystem::path lockPath = tokens.Path();
	lockPath += ".lock";
	{
		const auto lock = Jettison::Core::FileLock::TryAcquire(lockPath);
		REQUIRE(lock.has_value());
		std::array<std::string, 2> replies;
		{
			const std::jthread first{[&] { replies[0] = join("1", std::chrono::milliseconds{100}); }};
			const std::jthread second{[&] { replies[1] = join("2", std::chrono::milliseconds{100}); }};
		}
		for (const std::string &reply : replies)
			CHECK(reply.starts_with(kBusy));
		kept();
	}

	// The file free again, but the time gone.
	const std::string late = JoinBody("1", "ada.late", Quoted(kRole));
	CHECK(Content(endpoint.Handle(signer.Head(late), late, kNow, std::chrono::steady_clock::now()))
	          .value_or("(none)")
	          .starts_with(kBusy));
	kept();
}


TEST_CASE("a reply its client is no longer there for is logged once, with its status and not its text")
{
	std::array<int, 2> ends{};
	REQUIRE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends.data()) == 0);
	const Jettison::Core::UniqueDescriptor ours{ends[0]};
	{
		const Jettison::Core::UniqueDescriptor gone{ends[1]};
	}
	std::vector<std::string> log;
	SendResponse(
	    ours.Get(), Reply("a token: secret"), [&](std::string_view line) { log.emplace_back(line); });
	REQUIRE(log.size() == 1);
	CHECK(log.front().starts_with("a reply of status 200 was not sent: "));
	CHECK(log.front().find("secret") == std::string::npos);
}


TEST_CASE("a reply's text reaches Discord as it is, French, German and Japanese alike")
{
	for (const std::string_view text :
	     {"Votre jeton, à garder secret : il remplace l'ancien.", "Ihr Schlüssel ersetzt den früheren.",
	      "あなたのトークンです。秘密にしてください。"})
	{
		CAPTURE(text);
		CHECK(Content(Reply(text)) == std::string{text});
	}
	CHECK(Content(Reply("a \"token\"\n\\")) == R"(a \"token\"\u000a\\)");
}


TEST_CASE(
    "a join is refused without the role, the server, a username of Discord's form or a good email")
{
	const Signer signer;
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(tokens.Path(), {});
	Endpoint endpoint{SettingsOf(signer), tokens.Path(), [](std::string_view) {}};
	std::int64_t now = kNow;
	// Each from a member of their own, so that no member's limit on joins is reached.
	const auto reply = [&](const std::string &body)
	{
		const std::int64_t at = now++;
		return Content(Ask(endpoint, signer.Head(body, at), body, at)).value_or("(none)");
	};
	std::int64_t members = 0;
	const auto member = [&] { return std::format("1000000000000{:05}", ++members); };
	const std::string email = EmailOption("bea@example.org");

	CHECK(reply(JoinBody(member(), "bea", R"("1")", email))
	          .starts_with("You need the server's player role"));
	CHECK(reply(JoinBody(member(), "bea", "", email)).starts_with("You need the server's player role"));
	CHECK(reply(JoinBody(member(), "bea", Quoted(kRole), email, "1")).starts_with("Use /join in"));
	CHECK(reply(JoinBody(member(), "Bea", Quoted(kRole), email)).starts_with("Your Discord username"));
	CHECK(reply(JoinBody(member(), "bеa", Quoted(kRole), email)).starts_with("Your Discord username"));
	CHECK(reply(JoinBody(member(), "b", Quoted(kRole), email)).starts_with("Your Discord username"));
	CHECK(reply(JoinBody(member(), "bea", Quoted(kRole))).starts_with("Your first /join needs"));
	for (const std::string_view bad :
	     {"bea@exámple.org", "bеa@example.org", "bea@example", "bea example.org", "bea@@example.org",
	      "bea@example.org\\n"})
		CHECK(reply(JoinBody(member(), "bea", Quoted(kRole), EmailOption(bad)))
		          .starts_with("That email cannot be used"));
	CHECK(reply(JoinBody(member(), "bea", Quoted(kRole), EmailOption(std::string(250, 'a') + "@b.c")))
	          .starts_with("That email cannot be used"));
	const std::string unknown =
	    R"({"type":2,"guild_id":"290926798626357999","member":{},"data":{"name":"leave"}})";
	CHECK(reply(unknown) == "Manifest knows /join alone.");
	// A member's ID not of its form is no interaction of Discord's.
	const std::string body = JoinBody("12ab", "bea", Quoted(kRole), email);
	CHECK(Ask(endpoint, signer.Head(body, now), body, now).status == kBadRequest);
	CHECK(Manifest::Remote::ReadTokens(tokens.Path()).tokens.empty());
}


TEST_CASE("an account the operator keeps is not handed over by a join")
{
	Manifest::Remote::TokenFile file;
	Manifest::Remote::Issue(file, ActorKind::Principal, "cyd", "cyd@example.org");
	CHECK(Join(file, "1", "dee", "dee@example.org").size() == 64);
	CHECK_THROWS_WITH_AS(
	    Join(file, "2", "cyd", "x@example.org"), doctest::Contains("is taken"), std::invalid_argument);
	CHECK_THROWS_WITH_AS(
	    Join(file, "2", "eve", "cyd@example.org"), doctest::Contains("email cannot be used"),
	    std::invalid_argument);

	Manifest::Remote::SetRole(file, "dee", Manifest::Remote::Role::Admin);
	CHECK_THROWS_WITH_AS(
	    Join(file, "1", "dee", std::nullopt), doctest::Contains("operator alone"),
	    std::invalid_argument);
	Manifest::Remote::SetRole(file, "dee", Manifest::Remote::Role::Player);
	Manifest::Remote::Lock(file, "dee", true);
	CHECK_THROWS_WITH_AS(
	    Join(file, "1", "dee", std::nullopt), doctest::Contains("locked out"), std::invalid_argument);

	// Deleted and banned: their Discord ID with their name and email, so a new name is no way back.
	Manifest::Remote::Delete(file, "dee", true);
	CHECK_THROWS_WITH_AS(
	    Join(file, "1", "dee2", "dee2@example.org"), doctest::Contains("cannot join"),
	    std::invalid_argument);
	CHECK_THROWS_WITH_AS(
	    Join(file, "3", "dee", "fay@example.org"), doctest::Contains("is taken"),
	    std::invalid_argument);
	CHECK_THROWS_WITH_AS(
	    Join(file, "3", "fay", "dee@example.org"), doctest::Contains("email cannot be used"),
	    std::invalid_argument);
}
