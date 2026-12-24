#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Manifest::Client
{
// The video screen's rows (docs/client.md, "The video screen"), in the player's language, made by
// VideoPanel from what the shell lists.

// A button of a row: refused, one this run cannot have.
struct VideoChoice
{
	std::string value;
	std::string text;
	bool chosen{false};
	bool refused{false};

	bool operator==(const VideoChoice &) const = default;
};

// A setting by the shell's key, its name in the elements' IDs, the heading over it where it is the
// first of its kind, what it gives and costs, and what this run has or cannot have, and why.
struct VideoRow
{
	std::string key;
	std::string name;
	std::string heading;
	std::string title;
	std::string about;
	std::string note;
	bool restart{false};
	std::vector<VideoChoice> choices;

	bool operator==(const VideoRow &) const = default;
};

struct VideoScreen
{
	std::vector<VideoChoice> presets;

	// No preset is what the settings are.
	bool custom{false};
	std::vector<VideoRow> rows;

	// A change waits for the next start.
	bool pending{false};

	// The change to be kept or put back, in words, empty for none.
	std::string trial;

	// Whether the frame has room for larger words.
	bool large{false};

	bool operator==(const VideoScreen &) const = default;
};

// Their registration (RegisterTypes).
void RegisterVideoTypes();
} // namespace Manifest::Client
