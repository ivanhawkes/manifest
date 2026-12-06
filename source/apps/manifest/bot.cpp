// manifest-bot <options> --server <address>:<port> --key <public key> --tokens <file>
// [--seconds <n>] [--interval-ms <n>]: plays a scripted trading loop as each token's player, a session
// a token, for the server's capacity profile and soak (L01). Each player provisions its company if the
// server has not, then buys a tote of the cheapest good where its ship is docked, loads it, flies it to
// the next of its destinations, unloads it and sells it: one request at a time, at most one an
// interval. A lost connection is dialled again and what was not heard complete is sent again, as the
// graphical client's model does (Manifest::Client::ClientModel, D-125). After the seconds it sends
// nothing more and waits, up to kSettleWait, for every request it sent to be answered, then prints a
// line a player: the requests sent, how the server answered them, those refused before sending, the
// reconnections, and any unanswered. The token file holds a token a line, as manifest-token issue
// prints them; blank lines and those starting with # are skipped. Exits 0 when every request was
// answered, 1 when one was not or the run could not start, 2 for a bad command line.
#include <manifest/client/ClientModel.h>
#include <manifest/host/Start.h>
#include <manifest/remote/Client.h>
#include <manifest/remote/Protocol.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <entt/meta/meta.hpp>

#include <jettison/core/Log.h>
#include <jettison/host/WorldContent.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/vfs/FileSystem.h>

namespace
{
using Manifest::Client::ClientModel;
using Manifest::Command::Receipt;
using Manifest::Command::Result;

constexpr Jettison::Core::Category kBot{"bot"};

// How often the players' connections are polled: well inside a step's 17 ms.
constexpr std::chrono::milliseconds kTick{5};

// How long the players wait at the end for what they sent to be answered: past a reconnect's dial
// and a flush's 30 s, which a server's crash could make them wait.
constexpr std::chrono::seconds kSettleWait{45};

constexpr std::uint32_t kDefaultSeconds = 60;
constexpr std::uint32_t kDefaultIntervalMs = 2'000;
constexpr std::uint16_t kLowestPort = 1;


int Usage()
{
	const std::string_view options = Manifest::Host::kOptionsUsage;
	std::fputs(
	    std::format(
	        "usage: manifest-bot {} --server <address>:<port> --key <public key> --tokens <file> "
	        "[--seconds <n>] [--interval-ms <n>]\n",
	        options)
	        .c_str(),
	    stderr);
	return 2;
}


struct Arguments
{
	std::string address;
	std::uint16_t port{0};
	std::string key;
	std::filesystem::path tokens;
	std::uint32_t seconds{kDefaultSeconds};
	std::uint32_t intervalMs{kDefaultIntervalMs};
};


template <typename T> bool ReadNumber(std::string_view text, T &number)
{
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
	return error == std::errc{} && end == text.data() + text.size();
}


// None unless the rest is the server, the key and the tokens, then the optional seconds and interval,
// each once; the seconds and the interval at least 1.
std::optional<Arguments> ParseArguments(const std::vector<std::string_view> &rest)
{
	if (rest.size() % 2 != 0)
		return std::nullopt;
	Arguments arguments;
	std::map<std::string_view, std::string_view> given;
	for (std::size_t index = 0; index < rest.size(); index += 2)
		if (!given.emplace(rest[index], rest[index + 1]).second)
			return std::nullopt;
	const auto take = [&](std::string_view name) -> std::optional<std::string_view>
	{
		const auto found = given.find(name);
		if (found == given.end())
			return std::nullopt;
		const std::string_view value = found->second;
		given.erase(found);
		return value;
	};
	const std::optional<std::string_view> server = take("--server");
	const std::optional<std::string_view> key = take("--key");
	const std::optional<std::string_view> tokens = take("--tokens");
	if (!server || !key || !tokens)
		return std::nullopt;
	const std::size_t colon = server->rfind(':');
	if (colon == std::string_view::npos || colon == 0 ||
	    !ReadNumber(server->substr(colon + 1), arguments.port) || arguments.port < kLowestPort)
		return std::nullopt;
	arguments.address = server->substr(0, colon);
	arguments.key = *key;
	arguments.tokens = *tokens;
	if (const std::optional<std::string_view> seconds = take("--seconds"))
		if (!ReadNumber(*seconds, arguments.seconds) || arguments.seconds == 0)
			return std::nullopt;
	if (const std::optional<std::string_view> interval = take("--interval-ms"))
		if (!ReadNumber(*interval, arguments.intervalMs) || arguments.intervalMs == 0)
			return std::nullopt;
	if (!given.empty())
		return std::nullopt;
	return arguments;
}


// Throws std::runtime_error naming the file when it cannot be read or holds no token.
std::vector<std::string> ReadTokens(const std::filesystem::path &path)
{
	std::ifstream file{path};
	if (!file)
		throw std::runtime_error{std::format("the token file {} cannot be read", path.string())};
	std::vector<std::string> tokens;
	for (std::string line; std::getline(file, line);)
		if (!line.empty() && line.front() != '#')
			tokens.push_back(std::move(line));
	if (tokens.empty())
		throw std::runtime_error{std::format("the token file {} holds no token", path.string())};
	return tokens;
}


enum class Phase : std::uint8_t
{
	Buy,
	Load,
	Travel,
	Unload,
	Sell
};


// One token's player: its connection's model, where it is in the loop, and its tally.
struct Player
{
	std::size_t number{0};
	std::unique_ptr<Manifest::Remote::Client> pFirst;
	std::unique_ptr<ClientModel> pModel;
	Phase phase{Phase::Buy};
	std::string item;
	std::size_t journeys{0};
	std::chrono::steady_clock::time_point next;

	// A request sent whose answer is still to come, and the newest snapshot's step when the last
	// answer came: the next request waits for a snapshot after it, which shows what the answer did.
	bool waiting{false};
	std::uint64_t answeredAt{0};
	bool reconnecting{false};
	std::uint64_t sent{0};
	std::uint64_t reconnections{0};
	std::map<Result, std::uint64_t> answered;
	std::map<Result, std::uint64_t> refusedHere;
};


std::string_view ResultName(Result result)
{
	return Jettison::Reflect::EnumName(entt::meta_any{result});
}


void Count(Player &player, const Receipt &receipt)
{
	if (receipt.status == Receipt::Status::Refused)
		++player.refusedHere[receipt.result];
	else
	{
		++player.sent;
		player.waiting = true;
	}
}


// The player's next request in the loop, once its connection has a snapshot and its ship is docked.
void Act(Player &player)
{
	ClientModel &model = *player.pModel;
	const Manifest::Client::Screen &screen = model.View();
	if (!screen.provisioned)
		return Count(
		    player, model.Provision(
		                {}, std::format("Bot Company {}", player.number),
		                std::format("Bot Ship {}", player.number)));
	if (model.UnderWay() || screen.venueId.empty())
		return;

	// What the good is here: a step with nothing to move or sell goes back to buying.
	const auto good = std::ranges::find(screen.goods, player.item, &Manifest::Client::GoodRow::itemId);
	const std::uint64_t held = good == screen.goods.end() ? 0 : good->held;
	const std::uint64_t aboard = good == screen.goods.end() ? 0 : good->aboard;
	if ((player.phase == Phase::Load && held == 0) || (player.phase == Phase::Unload && aboard == 0) ||
	    (player.phase == Phase::Sell && held == 0))
		player.phase = Phase::Buy;
	switch (player.phase)
	{
		case Phase::Buy:
		{
			const auto cheapest = std::ranges::min_element(
			    screen.goods, {},
			    [](const Manifest::Client::GoodRow &good)
			    {
				    return good.askTotes == 0 ? std::numeric_limits<std::int64_t>::max() : good.askRaw;
			    });
			if (cheapest == screen.goods.end() || cheapest->askTotes == 0)
				return;
			player.item = cheapest->itemId;
			Count(player, model.Buy(player.item));
			player.phase = Phase::Load;
			return;
		}
		case Phase::Load:
			Count(player, model.Load(player.item));
			player.phase = Phase::Travel;
			return;
		case Phase::Travel:
			player.phase = Phase::Unload;
			if (!screen.destinations.empty())
				Count(
				    player,
				    model.Travel(screen.destinations[player.journeys++ % screen.destinations.size()]));
			return;
		case Phase::Unload:
			Count(player, model.Unload(player.item));
			player.phase = Phase::Sell;
			return;
		case Phase::Sell:
			Count(player, model.Sell(player.item));
			player.phase = Phase::Buy;
			return;
	}
}


// Polls the player's connection, takes the answer it waited on, and counts a reconnection begun.
void Refresh(Player &player)
{
	ClientModel &model = *player.pModel;
	model.Refresh();
	if (player.waiting && !model.Waiting())
	{
		player.waiting = false;
		player.answeredAt = model.Snapshot().step;
		++player.answered[model.LastResult().value_or(Result::NotAuthorised)];
	}
	if (model.Reconnecting() && !player.reconnecting)
		++player.reconnections;
	player.reconnecting = model.Reconnecting();
}


std::string Tally(const std::map<Result, std::uint64_t> &counts)
{
	std::string text;
	for (const auto &[result, count] : counts)
		text += std::format("{}{} {}", text.empty() ? "" : ", ", ResultName(result), count);
	return text.empty() ? "none" : text;
}


int Run(const Manifest::Host::Options &options, const Arguments &arguments)
{
	Manifest::Remote::RegisterTypes();
	Manifest::Client::RegisterTypes();

	// What the server's world content is checked against, as the console mounts it.
	Jettison::Vfs::FileSystem files;
	for (const Jettison::Vfs::Mount &mount : Manifest::Host::Mounts(options))
		files.AddMount(mount);
	const Jettison::Host::WorldContent content = Jettison::Host::DescribeWorldContent(files);

	const std::vector<std::string> tokens = ReadTokens(arguments.tokens);
	std::vector<Player> players(tokens.size());
	const auto start = std::chrono::steady_clock::now();
	const std::chrono::milliseconds interval{arguments.intervalMs};
	for (std::size_t index = 0; index < players.size(); ++index)
	{
		Player &player = players[index];
		const std::string &token = tokens[index];
		const auto dial = [&arguments, &content, token]
		{
			auto pRemote = std::make_unique<Manifest::Remote::Client>(
			    arguments.address, arguments.port, arguments.key, token);
			pRemote->Hold(content);
			return pRemote;
		};
		player.number = index + 1;
		player.pFirst = dial();
		player.pModel = std::make_unique<ClientModel>(*player.pFirst, dial);

		// Spread over the interval, so the players do not all send at once.
		player.next = start + interval * index / players.size();
	}

	const auto stopAt = start + std::chrono::seconds{arguments.seconds};
	for (auto now = start; now < stopAt; now = std::chrono::steady_clock::now())
	{
		for (Player &player : players)
		{
			Refresh(player);
			const Manifest::Remote::Client *pConnection = player.pModel->Connection();
			if (player.waiting || now < player.next || !pConnection->Welcomed() ||
			    !pConnection->Latest() || pConnection->Latest()->step <= player.answeredAt)
				continue;
			Act(player);
			player.next = now + interval;
		}
		std::this_thread::sleep_for(kTick);
	}

	// Nothing more is sent; what was is waited for.
	const auto settleBy = std::chrono::steady_clock::now() + kSettleWait;
	const auto unsettled = [&]
	{ return std::ranges::any_of(players, [](const Player &player) { return player.waiting; }); };
	while (unsettled() && std::chrono::steady_clock::now() < settleBy)
	{
		for (Player &player : players)
			Refresh(player);
		std::this_thread::sleep_for(kTick);
	}

	bool settled = true;
	for (Player &player : players)
	{
		const std::size_t kept = player.pModel->Kept().size();
		settled = settled && kept == 0 && !player.waiting;
		const std::optional<Jettison::Net::Reason> closed = player.pModel->Closed();
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kBot,
		    "player {} ({}): {} sent, answered: {}; refused before sending: {}; {} reconnections, {} "
		    "unanswered{}",
		    player.number, player.pModel->Principal(), player.sent, Tally(player.answered),
		    Tally(player.refusedHere), player.reconnections, kept,
		    closed ? std::format(", closed: {}", Jettison::Net::ReasonName(*closed)) : "");
		player.pModel->Connection()->Disconnect();
		player.pModel->Connection()->Poll();
	}
	Jettison::Core::Log(
	    settled ? Jettison::Core::Severity::Info : Jettison::Core::Severity::Error, kBot,
	    "{} players: {}", players.size(),
	    settled ? "every request answered" : "a request went unanswered");
	return settled ? 0 : 1;
}
} // namespace


int main(int argc, char **argv)
{
	try
	{
		const std::vector<std::string_view> arguments(argv + 1, argv + argc);
		std::vector<std::string_view> rest;
		const std::optional<Manifest::Host::Options> options =
		    Manifest::Host::ParseOptions(arguments, rest);
		const std::optional<Arguments> bot = options ? ParseArguments(rest) : std::nullopt;
		if (!bot)
			return Usage();
		return Run(*options, *bot);
	}
	catch (const std::exception &error)
	{
		// The content that cannot be mounted, the token file, or an address that does not resolve.
		Jettison::Core::Log(Jettison::Core::Severity::Error, kBot, "{}", error.what());
		return 1;
	}
}
