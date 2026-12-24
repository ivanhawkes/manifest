#include <manifest/client/VideoScreen.h>

#include <jettison/reflect/Reflect.h>

namespace Manifest::Client
{
void RegisterVideoTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterType<VideoChoice>("Manifest.Client.VideoChoice")
	    .Field<&VideoChoice::value>("value", kSaved)
	    .Field<&VideoChoice::text>("text", kSaved)
	    .Field<&VideoChoice::chosen>("chosen", kSaved)
	    .Field<&VideoChoice::refused>("refused", kSaved);
	RegisterType<VideoRow>("Manifest.Client.VideoRow")
	    .Field<&VideoRow::key>("key", kSaved)
	    .Field<&VideoRow::name>("name", kSaved)
	    .Field<&VideoRow::heading>("heading", kSaved)
	    .Field<&VideoRow::title>("title", kSaved)
	    .Field<&VideoRow::about>("about", kSaved)
	    .Field<&VideoRow::note>("note", kSaved)
	    .Field<&VideoRow::restart>("restart", kSaved)
	    .Field<&VideoRow::choices>("choices", kSaved);
	RegisterType<VideoScreen>("Manifest.Client.VideoScreen")
	    .Field<&VideoScreen::presets>("presets", kSaved)
	    .Field<&VideoScreen::custom>("custom", kSaved)
	    .Field<&VideoScreen::rows>("rows", kSaved)
	    .Field<&VideoScreen::pending>("pending", kSaved)
	    .Field<&VideoScreen::trial>("trial", kSaved)
	    .Field<&VideoScreen::large>("large", kSaved);
}
} // namespace Manifest::Client
