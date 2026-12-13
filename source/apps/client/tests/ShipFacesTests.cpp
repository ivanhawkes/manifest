#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string_view>

#include <doctest/doctest.h>
#include <fastgltf/core.hpp>
#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <jettison/geometry/GltfFile.h>
#include <jettison/vfs/FileSystem.h>

TEST_CASE(
    "The starter's dash has a face for each screen, its picture the right way up, of one material")
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const auto bytes = files.Read("models/ships/starter-a/starter-a.glb");
	REQUIRE(bytes.has_value());
	const auto pModel = Jettison::Geometry::GltfFile::Parse(*bytes, "starter-a.glb");
	const fastgltf::Asset &asset = pModel->Asset();
	for (const std::string_view place : {"left", "centre", "right"})
	{
		CAPTURE(place);
		const auto mesh = std::ranges::find(
		    asset.meshes, std::format("starter-a-screen-{}", place), &fastgltf::Mesh::name);
		REQUIRE(mesh != asset.meshes.end());
		REQUIRE(mesh->primitives.size() == 1);
		const fastgltf::Primitive &face = mesh->primitives.front();
		REQUIRE(face.materialIndex.has_value());
		CHECK(
		    pModel->LibraryMaterial(*face.materialIndex) ==
		    std::format("materials/ships/ship-screen-{}.material.yaml", place));
		const auto places = face.findAttribute("POSITION");
		const auto pictures = face.findAttribute("TEXCOORD_0");
		REQUIRE(pictures != face.attributes.end());

		// Its corners: the picture's left is the ship's port side, and its top row the higher.
		const fastgltf::Accessor &at = asset.accessors[places->accessorIndex];
		const fastgltf::Accessor &uv = asset.accessors[pictures->accessorIndex];
		REQUIRE(at.count == 4);
		const auto &set =
		    pModel->Sets(static_cast<std::size_t>(mesh - asset.meshes.begin())).texCoords.front();
		std::array<glm::vec3, 4> corners{};
		std::array<glm::vec2, 4> ends{};
		fastgltf::copyFromAccessor<glm::vec3>(asset, at, corners.data());
		fastgltf::copyFromAccessor<glm::vec2>(asset, uv, ends.data());
		glm::vec3 middle{0.0f};
		for (const glm::vec3 &corner : corners)
			middle += corner / 4.0f;
		for (std::size_t corner = 0; corner < corners.size(); ++corner)
		{
			const glm::vec2 end{
			    set.offset[0] + set.scale[0] * ends[corner].x,
			    set.offset[1] + set.scale[1] * ends[corner].y};
			CHECK(end.x == doctest::Approx(corners[corner].x < middle.x ? 0.0 : 1.0).epsilon(0.001));
			CHECK(end.y == doctest::Approx(corners[corner].y > middle.y ? 0.0 : 1.0).epsilon(0.001));
		}
	}
}
