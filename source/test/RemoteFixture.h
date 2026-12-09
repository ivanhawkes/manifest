#pragma once

#include "TestHelpers.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/serialise/Archive.h>

#include <manifest/command/Request.h>
#include <manifest/company/Company.h>
#include <manifest/host/Journal.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Client.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>

// What the suites of the server's frontends share (MANIFEST_MOD_DIRECTORY, which each defines): a
// world served on loopback, the content its slice runs on, and the request that provisions a player.
namespace Manifest::Test
{
// The staged content with the Manifest mode's cruise taken out, so the ship cruises by the power law
// (D-088): Phestos to Briseis in minutes of simulation rather than days, as the console's slice does.
class CompressedContent
{
  public:
	CompressedContent()
	{
		std::filesystem::remove_all(m_directory);
		std::filesystem::copy(
		    MANIFEST_MOD_DIRECTORY, m_directory, std::filesystem::copy_options::recursive);
		const std::filesystem::path mode = m_directory / "defs" / "game-modes" / "manifest.yaml";
		std::ifstream in{mode};
		std::string kept;
		bool cruise = false;
		for (std::string line; std::getline(in, line);)
		{
			cruise = line.starts_with("cruise:") || (cruise && line.starts_with(' '));
			if (!cruise)
				kept += line + "\n";
		}
		in.close();
		std::ofstream{mode} << kept;
	}


	~CompressedContent()
	{
		std::error_code ignored;
		std::filesystem::remove_all(m_directory, ignored);
	}


	CompressedContent(const CompressedContent &) = delete;


	CompressedContent &operator=(const CompressedContent &) = delete;


	std::filesystem::path Path() const
	{
		return m_directory;
	}

  private:
	TempFile m_marker{""};
	std::filesystem::path m_directory{m_marker.Path() + "-content"};
};


// The administrator's provisioning of the principal's company, as a request's payload.
inline std::vector<std::byte> Provision(const std::string &principal)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    Company::Provision{principal, principal, principal + " Freight", "Kestrel"},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
}


// A hosted world, with a home region for each of two players, served on an ephemeral loopback port with
// the key its clients pin, its operator having issued a token to Ada, to Bea and to an administrator.
struct Served
{
	explicit Served(const std::string &scenario = "governance")
	    : pSession{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, scenario})},
	      content{Jettison::Host::DescribeWorldContent(pSession->Files())}
	{
		Write();
		Remote::WriteServerKey(keyFile.Path(), key.secretKey);
		pServer = std::make_unique<Remote::Server>(*pSession, tokens.Path(), keyFile.Path());
	}


	void Write()
	{
		Remote::WriteTokens(
		    tokens.Path(),
		    {{{Jettison::Net::DigestToken(ada), Command::ActorKind::Principal, "Ada"},
		      {Jettison::Net::DigestToken(bea), Command::ActorKind::Principal, "Bea"},
		      {Jettison::Net::DigestToken(admin), Command::ActorKind::Administrator, "Operator"}}});
	}


	Remote::Client Connect(const std::string &token) const
	{
		return {"127.0.0.1", pServer->Port(), key.publicKey, token};
	}


	// The same, owned and holding the world's content, for a frontend that dials its own.
	std::unique_ptr<Remote::Client> Dial(const std::string &token) const
	{
		auto pClient =
		    std::make_unique<Remote::Client>("127.0.0.1", pServer->Port(), key.publicKey, token);
		pClient->Hold(content);
		return pClient;
	}


	// host:port, as a server list names it.
	std::string Endpoint() const
	{
		return std::format("127.0.0.1:{}", pServer->Port());
	}


	// Both ends polled until done holds, for at most two seconds, the client holding the server's own
	// world content; the client's replies kept.
	bool Pump(Remote::Client &client, const std::function<bool()> &done)
	{
		client.Hold(content);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
		while (!done())
		{
			if (std::chrono::steady_clock::now() > deadline)
				return false;
			pServer->Poll(std::chrono::milliseconds{1});
			for (Remote::Reply &reply : client.Poll())
				replies[&client].push_back(reply);
		}
		return true;
	}


	bool Welcome(Remote::Client &client)
	{
		return Pump(client, [&] { return client.Welcomed().has_value() || client.Closed(); }) &&
		       client.Welcomed().has_value();
	}


	// The reply to the sequence with the status, once it arrives.
	std::optional<Command::Receipt> Await(
	    Remote::Client &client, std::uint64_t sequence, Command::Receipt::Status status)
	{
		std::optional<Command::Receipt> found;
		Pump(
		    client,
		    [&]
		    {
			    for (const Remote::Reply &reply : replies[&client])
				    if (reply.sequence == sequence && reply.receipt.status == status)
					    found = reply.receipt;
			    return found.has_value();
		    });
		return found;
	}


	void Step()
	{
		if (pJournal)
			pJournal->Advance(pSession->World(), 1);
		else
			pSession->World().Step();
		pServer->Publish();
	}


	// Serves the world in the directory through its journal, as the dedicated server does: made there,
	// or recovered from what the journal holds. What served before goes as a crash leaves it, nothing
	// flushed or stopped, and the replies its clients heard with it.
	void Serve(const std::filesystem::path &root)
	{
		pServer.reset();
		pJournal.reset();
		directory.reset();
		replies.clear();
		pSession = Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
		directory.emplace(Manifest::Host::OpenWorldDirectory(root));
		pJournal = std::make_unique<Manifest::Host::Journal>(
		    *directory, Manifest::Host::RunningIdentity(*pSession));
		pJournal->Recover(pSession->World());
		pServer = std::make_unique<Remote::Server>(*pSession, tokens.Path(), keyFile.Path());
	}


	// The client's snapshot of the world as it now is, once it arrives.
	const Manifest::Query::Snapshot *Current(Remote::Client &client)
	{
		const std::uint64_t step = pSession->World().Clock().Step();
		const bool arrived =
		    Pump(client, [&] { return client.Latest().has_value() && client.Latest()->step == step; });
		return arrived ? &*client.Latest() : nullptr;
	}


	// The administrator provisions Ada's and Bea's companies.
	void ProvisionPlayers()
	{
		Remote::Client operatorClient = Connect(admin);
		REQUIRE(Welcome(operatorClient));
		const std::uint64_t forAda =
		    operatorClient.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
		const std::uint64_t forBea =
		    operatorClient.Submit(Company::kProvision, Company::kVersion, Provision("Bea")).value();
		REQUIRE(Await(operatorClient, forBea, Command::Receipt::Status::Queued));
		Step();
		REQUIRE(Await(operatorClient, forAda, Command::Receipt::Status::Completed));
		REQUIRE(Await(operatorClient, forBea, Command::Receipt::Status::Completed));
		replies.clear();
	}

	std::string ada = Jettison::Net::GenerateToken();
	std::string bea = Jettison::Net::GenerateToken();
	std::string admin = Jettison::Net::GenerateToken();
	TempFile tokens{"", ".tokens.yaml"};
	Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	TempFile keyFile{"", ".key"};
	std::unique_ptr<Jettison::Host::Session> pSession;
	Jettison::Host::WorldContent content;
	std::optional<Manifest::Host::WorldDirectory> directory;
	std::unique_ptr<Manifest::Host::Journal> pJournal;
	std::unique_ptr<Remote::Server> pServer;

	// Each client's, as they arrived.
	std::map<const Remote::Client *, std::vector<Remote::Reply>> replies;
};
} // namespace Manifest::Test
