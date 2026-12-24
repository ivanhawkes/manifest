#include <manifest/command/Request.h>

#include <manifest/command/Requests.h>

#include <jettison/reflect/Reflect.h>

#include <manifest/world/State.h>

namespace Manifest::Command
{
void RegisterTypes()
{
	static const bool registered = []
	{
		World::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;

		RegisterEnum<Result>("Manifest.Command.Result")
		    .Value<Result::Succeeded>("Succeeded")
		    .Value<Result::NotAuthorised>("NotAuthorised")
		    .Value<Result::UnsupportedCommand>("UnsupportedCommand")
		    .Value<Result::MalformedPayload>("MalformedPayload")
		    .Value<Result::PayloadTooLarge>("PayloadTooLarge")
		    .Value<Result::QueueFull>("QueueFull")
		    .Value<Result::SequenceGap>("SequenceGap")
		    .Value<Result::SequenceExhausted>("SequenceExhausted")
		    .Value<Result::RequestConflict>("RequestConflict")
		    .Value<Result::RequestTooOld>("RequestTooOld")
		    .Value<Result::UnknownTarget>("UnknownTarget")
		    .Value<Result::InsufficientFunds>("InsufficientFunds")
		    .Value<Result::AlreadyProvisioned>("AlreadyProvisioned")
		    .Value<Result::NotDocked>("NotDocked")
		    .Value<Result::WrongVenue>("WrongVenue")
		    .Value<Result::InsufficientStock>("InsufficientStock")
		    .Value<Result::CapacityExceeded>("CapacityExceeded")
		    .Value<Result::InvalidQuantity>("InvalidQuantity")
		    .Value<Result::InvalidPrice>("InvalidPrice")
		    .Value<Result::BookFull>("BookFull")
		    .Value<Result::NoPadFree>("NoPadFree")
		    .Value<Result::Travelling>("Travelling")
		    .Value<Result::AlreadyThere>("AlreadyThere")
		    .Value<Result::NoServiceFree>("NoServiceFree")
		    .Value<Result::AlreadyFitted>("AlreadyFitted")
		    .Value<Result::NotFittable>("NotFittable")
		    .Value<Result::RateTooHigh>("RateTooHigh")
		    .Value<Result::InsufficientFuel>("InsufficientFuel")
		    .Value<Result::Closed>("Closed")
		    .Value<Result::LimitReached>("LimitReached")
		    .Value<Result::StaleRevision>("StaleRevision")
		    .Value<Result::Governed>("Governed")
		    .Value<Result::AlreadyFounded>("AlreadyFounded")
		    .Value<Result::AlreadyQueued>("AlreadyQueued")
		    .Value<Result::InsideRadius>("InsideRadius")
		    .Value<Result::NoCourse>("NoCourse")
		    .Value<Result::NoPadFits>("NoPadFits")
		    .Value<Result::AlreadyLicensed>("AlreadyLicensed")
		    .Value<Result::AlreadyClaimed>("AlreadyClaimed")
		    .Value<Result::NameEmpty>("NameEmpty")
		    .Value<Result::NameTooLong>("NameTooLong")
		    .Value<Result::NameNotPrintable>("NameNotPrintable")
		    .Value<Result::NotForSale>("NotForSale")
		    .Value<Result::AlreadyBooked>("AlreadyBooked")
		    .Value<Result::NotBookable>("NotBookable")
		    .Value<Result::SiteTaken>("SiteTaken")
		    .Value<Result::InService>("InService")
		    .Value<Result::Encumbered>("Encumbered")
		    .Value<Result::NameNotAllowed>("NameNotAllowed")
		    .Value<Result::NameLocked>("NameLocked")
		    .Value<Result::NotBannable>("NotBannable")
		    .Value<Result::OnPolicy>("OnPolicy")
		    .Value<Result::InsufficientAir>("InsufficientAir")
		    .ExpectCount(static_cast<std::size_t>(Result::Count));
		RegisterEnum<ActorKind>("Manifest.Command.ActorKind")
		    .Value<ActorKind::Principal>("Principal")
		    .Value<ActorKind::Administrator>("Administrator")
		    .ExpectCount(static_cast<std::size_t>(ActorKind::Count));
		using Status = Receipt::Status;
		RegisterEnum<Status>("Manifest.Command.ReceiptStatus")
		    .Value<Status::Queued>("Queued")
		    .Value<Status::Completed>("Completed")
		    .Value<Status::Refused>("Refused")
		    .ExpectCount(static_cast<std::size_t>(Status::Count));
		RegisterType<Receipt>("Manifest.Command.Receipt")
		    .Field<&Receipt::status>("status", kSaved)
		    .Field<&Receipt::result>("result", kSaved)
		    .Field<&Receipt::order>("order", kSaved)
		    .Field<&Receipt::step>("step", kSaved);
		RegisterType<Request>("Manifest.Command.Request")
		    .Field<&Request::actorKind>("actorKind", kSaved)
		    .Field<&Request::actorId>("actorId", kSaved)
		    .Field<&Request::sequence>("sequence", kSaved)
		    .Field<&Request::order>("order", kSaved)
		    .Field<&Request::command>("command", kSaved)
		    .Field<&Request::version>("version", kSaved)
		    .Field<&Request::payload>("payload", kSaved);
		RegisterType<Completed>("Manifest.Command.Completed")
		    .Field<&Completed::request>("request", kSaved)
		    .Field<&Completed::step>("step", kSaved)
		    .Field<&Completed::result>("result", kSaved);
		RegisterType<ActorLedger>("Manifest.Command.ActorLedger")
		    .Field<&ActorLedger::kind>("kind", kSaved)
		    .Field<&ActorLedger::id>("id", kSaved)
		    .Field<&ActorLedger::next>("next", kSaved)
		    .Field<&ActorLedger::floor>("floor", kSaved)
		    .Field<&ActorLedger::completed>("completed", kSaved);
		RegisterType<Registered>("Manifest.Command.Registered")
		    .Field<&Registered::name>("name", kSaved)
		    .Field<&Registered::version>("version", kSaved);
		RegisterType<RequestLedger>("Manifest.Command.RequestLedger")
		    .Field<&RequestLedger::order>("order", kSaved)
		    .Field<&RequestLedger::actors>("actors", kSaved);
		return true;
	}();
	(void)registered;
}
} // namespace Manifest::Command
