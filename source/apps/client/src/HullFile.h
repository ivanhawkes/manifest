#pragma once

#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <jettison/core/Text.h>
#include <jettison/serialise/Archive.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>

namespace Manifest::Client
{
// What is authored for a dock hull in the folder, <folder>/<hull>.yaml, or <folder>/default.yaml where
// it has none of its own, with the path it was read from. Throws std::runtime_error naming the file
// when it is missing or does not read.
template <typename T>
std::pair<T, std::string> ReadHullFile(
    const Jettison::Vfs::FileSystem &files, std::string_view folder, std::string_view hull,
    Jettison::Serialise::FormatVersion version)
{
	RegisterTypes();
	std::string path = std::format("{}/{}.yaml", folder, hull);
	if (!files.Exists(path))
		path = std::format("{}/default.yaml", folder);
	const auto bytes = files.Read(path);
	if (!bytes)
		throw std::runtime_error{std::format("{} is missing", path)};
	auto read =
	    Jettison::Serialise::YamlArchive::ReadNamed<T>(Jettison::Core::AsText(*bytes), version, path);
	return {std::move(read), std::move(path)};
}
} // namespace Manifest::Client
