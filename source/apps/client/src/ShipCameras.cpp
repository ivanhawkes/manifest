#include <manifest/client/ShipCameras.h>

#include <algorithm>
#include <format>
#include <set>
#include <stdexcept>

#include <jettison/core/Text.h>
#include <jettison/serialise/Archive.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>

namespace Manifest::Client
{
namespace
{
constexpr Jettison::Serialise::FormatVersion kCamerasVersion{1};

std::string FileOf(std::string_view name)
{
	return std::format("cameras/{}.yaml", name);
}
} // namespace


ShipCameras ReadShipCameras(const Jettison::Vfs::FileSystem &files, std::string_view hull)
{
	RegisterTypes();
	const std::string path = files.Exists(FileOf(hull)) ? FileOf(hull) : FileOf("default");
	const auto bytes = files.Read(path);
	if (!bytes)
		throw std::runtime_error{std::format("{} is missing", path)};
	auto cameras = Jettison::Serialise::YamlArchive::ReadNamed<ShipCameras>(
	    Jettison::Core::AsText(*bytes), kCamerasVersion, path);
	std::set<std::string_view> names{kFollowView, kCockpitView};
	for (const FixedView &view : cameras.views)
	{
		if (view.name.empty() || !names.insert(view.name).second)
			throw std::runtime_error{
			    std::format("{}: a view is named '{}', no name or another view's", path, view.name)};
		if (view.eye == view.focus)
			throw std::runtime_error{
			    std::format("{}: the view '{}' is where it looks", path, view.name)};
	}
	return cameras;
}


const FixedView *FindView(const ShipCameras &cameras, std::string_view name)
{
	const auto view = std::ranges::find(cameras.views, name, &FixedView::name);
	return view == cameras.views.end() ? nullptr : &*view;
}


std::string NextView(const ShipCameras &cameras, std::string_view name)
{
	std::vector<std::string_view> turn{kFollowView, kCockpitView};
	for (const FixedView &view : cameras.views)
		if (view.cycle)
			turn.push_back(view.name);
	const auto at = std::ranges::find(turn, name);
	return std::string{at == turn.end() || at + 1 == turn.end() ? kFollowView : *(at + 1)};
}
} // namespace Manifest::Client
