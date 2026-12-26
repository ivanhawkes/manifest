#include <manifest/remote/Protocol.h>

#include <jettison/reflect/Reflect.h>

#include <manifest/company/Company.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Tokens.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

namespace Manifest::Remote
{
void RegisterTypes()
{
	static const bool registered = []
	{
		World::RegisterTypes();
		Company::RegisterTypes();

		// The engine's movement and docking types a Flight carries.
		Travel::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Query::ShipView>("Manifest.Query.ShipView")
		    .Field<&Query::ShipView::shipId>("shipId", kSaved)
		    .Field<&Query::ShipView::displayName>("displayName", kSaved)
		    .Field<&Query::ShipView::hullId>("hullId", kSaved)
		    .Field<&Query::ShipView::dockedAt>("dockedAt", kSaved)
		    .Field<&Query::ShipView::cargo>("cargo", kSaved)
		    .Field<&Query::ShipView::journey>("journey", kSaved)
		    .Field<&Query::ShipView::opened>("opened", kSaved)
		    .Field<&Query::ShipView::lifeSupport>("lifeSupport", kSaved)
		    .Field<&Query::ShipView::hold>("hold", kSaved)
		    .Field<&Query::ShipView::systems>("systems", kSaved)
		    .Field<&Query::ShipView::policy>("policy", kSaved)
		    .Field<&Query::ShipView::job>("job", kSaved)
		    .Field<&Query::ShipView::fuel>("fuel", kSaved)
		    .Field<&Query::ShipView::fuelTanks>("fuelTanks", kSaved)
		    .Field<&Query::ShipView::booking>("booking", kSaved)
		    .Field<&Query::ShipView::repairs>("repairs", kSaved)
		    .Field<&Query::ShipView::owed>("owed", kSaved)
		    .Field<&Query::ShipView::contact>("contact", kSaved)
		    .Field<&Query::ShipView::insurance>("insurance", kSaved)
		    .Field<&Query::ShipView::nameLocked>("nameLocked", kSaved)
		    .Field<&Query::ShipView::legEnds>("legEnds", kSaved)
		    .Field<&Query::ShipView::route>("route", kSaved)
		    .Field<&Query::ShipView::passengers>("passengers", kSaved);
		RegisterType<Query::OrderView>("Manifest.Query.OrderView")
		    .Field<&Query::OrderView::orderId>("orderId", kSaved)
		    .Field<&Query::OrderView::order>("order", kSaved);
		RegisterType<Query::BidView>("Manifest.Query.BidView")
		    .Field<&Query::BidView::bidId>("bidId", kSaved)
		    .Field<&Query::BidView::bid>("bid", kSaved);
		RegisterType<Query::TenderView>("Manifest.Query.TenderView")
		    .Field<&Query::TenderView::tenderId>("tenderId", kSaved)
		    .Field<&Query::TenderView::tender>("tender", kSaved);
		RegisterType<Query::FreightView>("Manifest.Query.FreightView")
		    .Field<&Query::FreightView::freightId>("freightId", kSaved)
		    .Field<&Query::FreightView::freight>("freight", kSaved);
		RegisterType<Query::WarrantView>("Manifest.Query.WarrantView")
		    .Field<&Query::WarrantView::warrantId>("warrantId", kSaved)
		    .Field<&Query::WarrantView::warrant>("warrant", kSaved);
		RegisterType<Query::ForwardView>("Manifest.Query.ForwardView")
		    .Field<&Query::ForwardView::forwardId>("forwardId", kSaved)
		    .Field<&Query::ForwardView::forward>("forward", kSaved);
		RegisterType<Query::AuctionView>("Manifest.Query.AuctionView")
		    .Field<&Query::AuctionView::auctionId>("auctionId", kSaved)
		    .Field<&Query::AuctionView::auction>("auction", kSaved);
		RegisterType<Query::LoanView>("Manifest.Query.LoanView")
		    .Field<&Query::LoanView::loanId>("loanId", kSaved)
		    .Field<&Query::LoanView::loan>("loan", kSaved)
		    .Field<&Query::LoanView::warrant>("warrant", kSaved);
		RegisterType<Query::CompanyView>("Manifest.Query.CompanyView")
		    .Field<&Query::CompanyView::companyId>("companyId", kSaved)
		    .Field<&Query::CompanyView::displayName>("displayName", kSaved)
		    .Field<&Query::CompanyView::credits>("credits", kSaved)
		    .Field<&Query::CompanyView::holdings>("holdings", kSaved)
		    .Field<&Query::CompanyView::ships>("ships", kSaved)
		    .Field<&Query::CompanyView::orders>("orders", kSaved)
		    .Field<&Query::CompanyView::bids>("bids", kSaved)
		    .Field<&Query::CompanyView::licences>("licences", kSaved)
		    .Field<&Query::CompanyView::claims>("claims", kSaved)
		    .Field<&Query::CompanyView::loose>("loose", kSaved)
		    .Field<&Query::CompanyView::marks>("marks", kSaved);
		RegisterType<Query::MarketView>("Manifest.Query.MarketView")
		    .Field<&Query::MarketView::report>("report", kSaved)
		    .Field<&Query::MarketView::live>("live", kSaved)
		    .Field<&Query::MarketView::fees>("fees", kSaved)
		    .Field<&Query::MarketView::terms>("terms", kSaved)
		    .Field<&Query::MarketView::haulage>("haulage", kSaved);
		RegisterType<Query::ProjectView>("Manifest.Query.ProjectView")
		    .Field<&Query::ProjectView::project>("project", kSaved)
		    .Field<&Query::ProjectView::stock>("stock", kSaved);
		RegisterType<Query::FineOwed>("Manifest.Query.FineOwed")
		    .Field<&Query::FineOwed::companyId>("companyId", kSaved)
		    .Field<&Query::FineOwed::credits>("credits", kSaved);
		RegisterType<Query::RegionView>("Manifest.Query.RegionView")
		    .Field<&Query::RegionView::regionId>("regionId", kSaved)
		    .Field<&Query::RegionView::planetId>("planetId", kSaved)
		    .Field<&Query::RegionView::governorId>("governorId", kSaved)
		    .Field<&Query::RegionView::governorName>("governorName", kSaved)
		    .Field<&Query::RegionView::playerGoverned>("playerGoverned", kSaved)
		    .Field<&Query::RegionView::population>("population", kSaved)
		    .Field<&Query::RegionView::health>("health", kSaved)
		    .Field<&Query::RegionView::happiness>("happiness", kSaved)
		    .Field<&Query::RegionView::wageTaxBps>("wageTaxBps", kSaved)
		    .Field<&Query::RegionView::wageBps>("wageBps", kSaved)
		    .Field<&Query::RegionView::minimumWageBps>("minimumWageBps", kSaved)
		    .Field<&Query::RegionView::strikeEndsStep>("strikeEndsStep", kSaved)
		    .Field<&Query::RegionView::quotaBps>("quotaBps", kSaved)
		    .Field<&Query::RegionView::fatigue>("fatigue", kSaved)
		    .Field<&Query::RegionView::grid>("grid", kSaved)
		    .Field<&Query::RegionView::compute>("compute", kSaved)
		    .Field<&Query::RegionView::corruption>("corruption", kSaved)
		    .Field<&Query::RegionView::basicIncomeOn>("basicIncomeOn", kSaved)
		    .Field<&Query::RegionView::basicIncome>("basicIncome", kSaved)
		    .Field<&Query::RegionView::overrideFineBps>("overrideFineBps", kSaved)
		    .Field<&Query::RegionView::pardons>("pardons", kSaved)
		    .Field<&Query::RegionView::owed>("owed", kSaved)
		    .Field<&Query::RegionView::bans>("bans", kSaved)
		    .Field<&Query::RegionView::credit>("credit", kSaved)
		    .Field<&Query::RegionView::restorable>("restorable", kSaved)
		    .Field<&Query::RegionView::price>("price", kSaved)
		    .Field<&Query::RegionView::treasury>("treasury", kSaved)
		    .Field<&Query::RegionView::knowledge>("knowledge", kSaved)
		    .Field<&Query::RegionView::facilities>("facilities", kSaved)
		    .Field<&Query::RegionView::queue>("queue", kSaved)
		    .Field<&Query::RegionView::development>("development", kSaved);
		RegisterType<Query::PortView>("Manifest.Query.PortView")
		    .Field<&Query::PortView::venueId>("venueId", kSaved)
		    .Field<&Query::PortView::construction>("construction", kSaved)
		    .Field<&Query::PortView::delivered>("delivered", kSaved);
		RegisterType<Query::OperationView>("Manifest.Query.OperationView")
		    .Field<&Query::OperationView::venueId>("venueId", kSaved)
		    .Field<&Query::OperationView::operation>("operation", kSaved);
		RegisterType<Query::StationView>("Manifest.Query.StationView")
		    .Field<&Query::StationView::venueId>("venueId", kSaved)
		    .Field<&Query::StationView::upgrades>("upgrades", kSaved);
		RegisterType<Query::BookingView>("Manifest.Query.BookingView")
		    .Field<&Query::BookingView::shipId>("shipId", kSaved)
		    .Field<&Query::BookingView::booking>("booking", kSaved);
		RegisterType<Query::DepositsView>("Manifest.Query.DepositsView")
		    .Field<&Query::DepositsView::regionId>("regionId", kSaved)
		    .Field<&Query::DepositsView::deposits>("deposits", kSaved)
		    .Field<&Query::DepositsView::concession>("concession", kSaved);
		RegisterType<Query::ExtractionView>("Manifest.Query.ExtractionView")
		    .Field<&Query::ExtractionView::extractionId>("extractionId", kSaved)
		    .Field<&Query::ExtractionView::extraction>("extraction", kSaved)
		    .Field<&Query::ExtractionView::delivered>("delivered", kSaved);
		RegisterType<Query::ColonyView>("Manifest.Query.ColonyView")
		    .Field<&Query::ColonyView::colonyId>("colonyId", kSaved)
		    .Field<&Query::ColonyView::colony>("colony", kSaved)
		    .Field<&Query::ColonyView::delivered>("delivered", kSaved);
		RegisterType<Query::ExpeditionView>("Manifest.Query.ExpeditionView")
		    .Field<&Query::ExpeditionView::expeditionId>("expeditionId", kSaved)
		    .Field<&Query::ExpeditionView::expedition>("expedition", kSaved)
		    .Field<&Query::ExpeditionView::delivered>("delivered", kSaved);
		RegisterEnum<Travel::Reach>("Manifest.Travel.Reach")
		    .Value<Travel::Reach::Planet>("Planet")
		    .Value<Travel::Reach::System>("System")
		    .Value<Travel::Reach::Beyond>("Beyond")
		    .ExpectCount(Travel::kReachCount);
		RegisterType<Travel::CustomsRisk>("Manifest.Travel.CustomsRisk")
		    .Field<&Travel::CustomsRisk::contraband>("contraband", kSaved)
		    .Field<&Travel::CustomsRisk::searchBps>("searchBps", kSaved)
		    .Field<&Travel::CustomsRisk::fine>("fine", kSaved)
		    .Field<&Travel::CustomsRisk::banned>("banned", kSaved);
		RegisterType<Travel::Trip>("Manifest.Travel.Trip")
		    .Field<&Travel::Trip::venueId>("venueId", kSaved)
		    .Field<&Travel::Trip::systemId>("systemId", kSaved)
		    .Field<&Travel::Trip::planetId>("planetId", kSaved)
		    .Field<&Travel::Trip::reach>("reach", kSaved)
		    .Field<&Travel::Trip::result>("result", kSaved)
		    .Field<&Travel::Trip::jumps>("jumps", kSaved)
		    .Field<&Travel::Trip::gates>("gates", kSaved)
		    .Field<&Travel::Trip::charges>("charges", kSaved)
		    .Field<&Travel::Trip::needed>("needed", kSaved)
		    .Field<&Travel::Trip::left>("left", kSaved)
		    .Field<&Travel::Trip::seconds>("seconds", kSaved)
		    .Field<&Travel::Trip::raidBps>("raidBps", kSaved)
		    .Field<&Travel::Trip::premium>("premium", kSaved)
		    .Field<&Travel::Trip::insured>("insured", kSaved)
		    .Field<&Travel::Trip::customs>("customs", kSaved);
		RegisterType<Query::Burn>("Manifest.Query.Burn")
		    .Field<&Query::Burn::thrustBps>("thrustBps", kSaved)
		    .Field<&Query::Burn::accelerationMilliG>("accelerationMilliG", kSaved)
		    .Field<&Query::Burn::shipId>("shipId", kSaved);
		RegisterType<Query::NameView>("Manifest.Query.NameView")
		    .Field<&Query::NameView::id>("id", kSaved)
		    .Field<&Query::NameView::displayName>("displayName", kSaved)
		    .Field<&Query::NameView::score>("score", kSaved);
		RegisterType<Query::Snapshot>("Manifest.Query.Snapshot")
		    .Field<&Query::Snapshot::step>("step", kSaved)
		    .Field<&Query::Snapshot::companies>("companies", kSaved)
		    .Field<&Query::Snapshot::markets>("markets", kSaved)
		    .Field<&Query::Snapshot::tenders>("tenders", kSaved)
		    .Field<&Query::Snapshot::tendersAt>("tendersAt", kSaved)
		    .Field<&Query::Snapshot::freight>("freight", kSaved)
		    .Field<&Query::Snapshot::warrants>("warrants", kSaved)
		    .Field<&Query::Snapshot::forwards>("forwards", kSaved)
		    .Field<&Query::Snapshot::auctions>("auctions", kSaved)
		    .Field<&Query::Snapshot::loans>("loans", kSaved)
		    .Field<&Query::Snapshot::passengers>("passengers", kSaved)
		    .Field<&Query::Snapshot::regions>("regions", kSaved)
		    .Field<&Query::Snapshot::gates>("gates", kSaved)
		    .Field<&Query::Snapshot::operated>("operated", kSaved)
		    .Field<&Query::Snapshot::ports>("ports", kSaved)
		    .Field<&Query::Snapshot::operations>("operations", kSaved)
		    .Field<&Query::Snapshot::bookings>("bookings", kSaved)
		    .Field<&Query::Snapshot::stations>("stations", kSaved)
		    .Field<&Query::Snapshot::running>("running", kSaved)
		    .Field<&Query::Snapshot::deposits>("deposits", kSaved)
		    .Field<&Query::Snapshot::extractions>("extractions", kSaved)
		    .Field<&Query::Snapshot::colonies>("colonies", kSaved)
		    .Field<&Query::Snapshot::expeditions>("expeditions", kSaved)
		    .Field<&Query::Snapshot::trips>("trips", kSaved)
		    .Field<&Query::Snapshot::tripsOf>("tripsOf", kSaved)
		    .Field<&Query::Snapshot::names>("names", kSaved);
		RegisterEnum<Role>("Manifest.Remote.Role")
		    .Value<Role::Player>("Player")
		    .Value<Role::Moderator>("Moderator")
		    .Value<Role::Admin>("Admin")
		    .ExpectCount(kRoleCount);
		RegisterType<Welcome>("Manifest.Remote.Welcome")
		    .Field<&Welcome::actorKind>("actorKind", kSaved)
		    .Field<&Welcome::actorId>("actorId", kSaved)
		    .Field<&Welcome::nextSequence>("nextSequence", kSaved)
		    .Field<&Welcome::content>("content", kSaved)
		    .Field<&Welcome::role>("role", kSaved)
		    .Field<&Welcome::scenario>("scenario", kSaved);
		RegisterType<ShipMotion>("Manifest.Remote.ShipMotion")
		    .Field<&ShipMotion::shipId>("shipId", kSaved)
		    .Field<&ShipMotion::hull>("hull", kSaved)
		    .Field<&ShipMotion::transform>("transform", kSaved)
		    .Field<&ShipMotion::velocity>("velocity", kSaved)
		    .Field<&ShipMotion::thrust>("thrust", kSaved)
		    .Field<&ShipMotion::turn>("turn", kSaved)
		    .Field<&ShipMotion::gear>("gear", kSaved)
		    .Field<&ShipMotion::gearOut>("gearOut", kSaved);
		RegisterType<FlightDocking>("Manifest.Remote.FlightDocking")
		    .Field<&FlightDocking::stage>("stage", kSaved)
		    .Field<&FlightDocking::berth>("berth", kSaved)
		    .Field<&FlightDocking::fly>("fly", kSaved)
		    .Field<&FlightDocking::feature>("feature", kSaved)
		    .Field<&FlightDocking::state>("state", kSaved)
		    .Field<&FlightDocking::lapses>("lapses", kSaved)
		    .Field<&FlightDocking::nearest>("nearest", kSaved);
		RegisterType<Flight>("Manifest.Remote.Flight")
		    .Field<&Flight::step>("step", kSaved)
		    .Field<&Flight::ship>("ship", kSaved)
		    .Field<&Flight::frame>("frame", kSaved)
		    .Field<&Flight::linear>("linear", kSaved)
		    .Field<&Flight::angular>("angular", kSaved)
		    .Field<&Flight::assist>("assist", kSaved)
		    .Field<&Flight::referenceVenueId>("referenceVenueId", kSaved)
		    .Field<&Flight::docking>("docking", kSaved)
		    .Field<&Flight::berths>("berths", kSaved)
		    .Field<&Flight::near>("near", kSaved)
		    .Field<&Flight::steers>("steers", kSaved);
		RegisterType<AccountRequest>("Manifest.Remote.AccountRequest")
		    .Field<&AccountRequest::id>("id", kSaved)
		    .Field<&AccountRequest::verb>("verb", kSaved)
		    .Field<&AccountRequest::accountId>("accountId", kSaved)
		    .Field<&AccountRequest::email>("email", kSaved)
		    .Field<&AccountRequest::role>("role", kSaved)
		    .Field<&AccountRequest::ban>("ban", kSaved);
		RegisterType<AccountView>("Manifest.Remote.AccountView")
		    .Field<&AccountView::id>("id", kSaved)
		    .Field<&AccountView::email>("email", kSaved)
		    .Field<&AccountView::role>("role", kSaved)
		    .Field<&AccountView::locked>("locked", kSaved)
		    .Field<&AccountView::token>("token", kSaved);
		RegisterType<AccountReply>("Manifest.Remote.AccountReply")
		    .Field<&AccountReply::id>("id", kSaved)
		    .Field<&AccountReply::refusal>("refusal", kSaved)
		    .Field<&AccountReply::token>("token", kSaved)
		    .Field<&AccountReply::accounts>("accounts", kSaved);
		RegisterType<Submit>("Manifest.Remote.Submit")
		    .Field<&Submit::sequence>("sequence", kSaved)
		    .Field<&Submit::command>("command", kSaved)
		    .Field<&Submit::version>("version", kSaved)
		    .Field<&Submit::payload>("payload", kSaved);
		RegisterType<Reply>("Manifest.Remote.Reply")
		    .Field<&Reply::sequence>("sequence", kSaved)
		    .Field<&Reply::receipt>("receipt", kSaved)
		    .Field<&Reply::nextSequence>("nextSequence", kSaved);
		RegisterType<Watch>("Manifest.Remote.Watch")
		    .Field<&Watch::venueId>("venueId", kSaved)
		    .Field<&Watch::trips>("trips", kSaved);
		RegisterType<Credential>("Manifest.Remote.Credential")
		    .Field<&Credential::digest>("digest", kSaved)
		    .Field<&Credential::kind>("kind", kSaved)
		    .Field<&Credential::id>("id", kSaved)
		    .Field<&Credential::email>("email", kSaved)
		    .Field<&Credential::role>("role", kSaved)
		    .Field<&Credential::locked>("locked", kSaved)
		    .Field<&Credential::discord>("discord", kSaved);
		RegisterType<TokenFile>("Manifest.Remote.TokenFile")
		    .Field<&TokenFile::tokens>("tokens", kSaved)
		    .Field<&TokenFile::secret>("secret", kSaved)
		    .Field<&TokenFile::banned>("banned", kSaved)
		    .Field<&TokenFile::retired>("retired", kSaved);
		RegisterType<PinnedServer>("Manifest.Remote.PinnedServer")
		    .Field<&PinnedServer::endpoint>("endpoint", kSaved)
		    .Field<&PinnedServer::key>("key", kSaved)
		    .Field<&PinnedServer::name>("name", kSaved)
		    .Field<&PinnedServer::token>("token", kSaved);
		RegisterType<ServerList>("Manifest.Remote.ServerList")
		    .Field<&ServerList::servers>("servers", kSaved);
		RegisterType<ServerSettings>("Manifest.Remote.ServerSettings")
		    .Field<&ServerSettings::address>("address", kSaved)
		    .Field<&ServerSettings::port>("port", kSaved)
		    .Field<&ServerSettings::sessions>("sessions", kSaved)
		    .Field<&ServerSettings::waiting>("waiting", kSaved)
		    .Field<&ServerSettings::connectionsPerAddress>("connectionsPerAddress", kSaved)
		    .Field<&ServerSettings::failedAttemptsPerMinute>("failedAttemptsPerMinute", kSaved)
		    .Field<&ServerSettings::launchRegions>("launchRegions", kSaved);
		return true;
	}();
	(void)registered;
}
} // namespace Manifest::Remote
