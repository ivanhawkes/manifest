#include <manifest/client/ShipCameras.h>

#include <algorithm>
#include <format>
#include <set>
#include <stdexcept>

#include "HullFile.h"

namespace Manifest::Client
{
namespace
{
constexpr Jettison::Serialise::FormatVersion kCamerasVersion{1};
} // namespace


ShipCameras ReadShipCameras(const Jettison::Vfs::FileSystem &files, std::string_view hull)
{
	auto [cameras, path] = ReadHullFile<ShipCameras>(files, "cameras", hull, kCamerasVersion);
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
