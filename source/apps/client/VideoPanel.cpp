#include "VideoPanel.h"
#include "src/ClientLog.h"

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

#include <jettison/app/DisplaySettings.h>
#include <jettison/core/Config.h>
#include <jettison/core/Log.h>
#include <jettison/core/Text.h>

namespace Manifest::Client
{
namespace
{
namespace App = Jettison::App;
using Settings = std::vector<App::DisplaySetting>;

constexpr std::string_view kOn = "true";
constexpr std::string_view kOff = "false";

// What ray tracing draws, which the engine leaves off on a processor unless a setting asks for it.
constexpr std::array kRayParts{App::kRayShadowsKey, App::kRayOcclusionKey, App::kRayReflectionsKey};

// Why a run on a processor has no rays: the client's own reason, beside the engine's.
constexpr std::string_view kWhyProcessor = "manifest.video.why.processor";

// The heading each setting is first under, by its key; one the engine adds goes under the last.
constexpr std::array<std::pair<std::string_view, std::string_view>, 10> kHeadings{
    {{App::kFullscreenKey, "manifest.video.heading.monitor"},
     {App::kVsyncKey, "manifest.video.heading.monitor"},
     {App::kFrameLimitKey, "manifest.video.heading.monitor"},
     {App::kRayTracingKey, "manifest.video.heading.rays"},
     {App::kRayShadowsKey, "manifest.video.heading.rays"},
     {App::kRayOcclusionKey, "manifest.video.heading.rays"},
     {App::kRayReflectionsKey, "manifest.video.heading.rays"},
     {App::kMeshletsKey, "manifest.video.heading.detail"},
     {App::kGeometryBudgetKey, "manifest.video.heading.detail"},
     {App::kTextureBudgetKey, "manifest.video.heading.detail"}}};

// The presets, each in the order its settings are set: ray tracing before what is drawn by it, and
// shadows before reflections. High is the engine's own defaults on a graphics card. The memory is a
// best guess.
struct Wanted
{
	std::string_view key;
	std::string_view value;

	bool operator==(const Wanted &) const = default;
};

constexpr std::array kLow{Wanted{App::kRayTracingKey, kOff}, Wanted{App::kTextureBudgetKey, "1024"}};
constexpr std::array kMedium{
    Wanted{App::kRayTracingKey, kOn}, Wanted{App::kRayShadowsKey, kOn},
    Wanted{App::kRayOcclusionKey, kOn}, Wanted{App::kRayReflectionsKey, kOff},
    Wanted{App::kTextureBudgetKey, "2048"}};
constexpr std::array kHigh{
    Wanted{App::kRayTracingKey, kOn}, Wanted{App::kRayShadowsKey, kOn},
    Wanted{App::kRayOcclusionKey, kOn}, Wanted{App::kRayReflectionsKey, kOn},
    Wanted{App::kTextureBudgetKey, "2048"}};

struct Preset
{
	std::string_view name;
	std::span<const Wanted> wanted;
};

constexpr std::array kPresets{Preset{"low", kLow}, Preset{"medium", kMedium}, Preset{"high", kHigh}};


template <typename List> auto *Find(List &settings, std::string_view key)
{
	const auto found = std::ranges::find(settings, key, &App::DisplaySetting::key);
	return found != settings.end() ? &*found : nullptr;
}


const App::DisplayChoice *ChoiceOf(const App::DisplaySetting &setting, std::string_view value)
{
	const auto found = std::ranges::find(setting.choices, value, &App::DisplayChoice::value);
	return found != setting.choices.end() ? &*found : nullptr;
}


// Whether the device is a processor, which the shell does not say: ray tracing is on, and every part
// of it that nothing asked for is off, as it is on no graphics card.
bool DrawsOnProcessor(const Settings &settings, const Jettison::Core::Config &kept)
{
	const App::DisplaySetting *pRays = Find(settings, App::kRayTracingKey);
	if (pRays == nullptr || pRays->value != kOn || pRays->current != kOn)
		return false;
	bool off = false;

	// Not reflections, which are off with the shadows too.
	for (const std::string_view key : {App::kRayShadowsKey, App::kRayOcclusionKey})
		if (const App::DisplaySetting *pPart = Find(settings, key);
		    pPart != nullptr && !kept.GetString(key))
		{
			if (pPart->value != kOff)
				return false;
			off = true;
		}
	return off;
}


// What the shell lists, and on a processor no rays: the engine would trace there at a player's word,
// at seconds a frame.
Settings Listed(App::Shell &shell)
{
	Settings settings = shell.DisplaySettings();
	if (!DrawsOnProcessor(settings, shell.UserSettings()))
		return settings;
	const auto refuse = [&settings](std::string_view key)
	{
		if (App::DisplaySetting *pSetting = Find(settings, key))
		{
			pSetting->value = pSetting->current = kOff;
			pSetting->why.clear();
			pSetting->restart = false;
			for (App::DisplayChoice &choice : pSetting->choices)
				if (choice.value == kOn)
					choice.why = kWhyProcessor;
		}
	};
	refuse(App::kRayTracingKey);
	std::ranges::for_each(kRayParts, refuse);
	return settings;
}


// Whether this run can never have a choice, rather than not as the other settings stand.
bool Never(const App::DisplayChoice &choice)
{
	return choice.why == App::kWhyDevice || choice.why == App::kWhyMemory ||
	       choice.why == kWhyProcessor;
}


// The preset's settings this machine has a choice in.
std::vector<Wanted> Within(const Preset &preset, const Settings &settings)
{
	std::vector<Wanted> within;
	for (const Wanted &wanted : preset.wanted)
	{
		const App::DisplaySetting *pSetting = Find(settings, wanted.key);
		if (pSetting == nullptr)
			continue;
		const App::DisplayChoice *pOn = ChoiceOf(*pSetting, kOn);
		const App::DisplayChoice *pChoice = pOn != nullptr ? pOn : ChoiceOf(*pSetting, wanted.value);
		if (pChoice != nullptr && !Never(*pChoice))
			within.push_back(wanted);
	}
	return within;
}


bool TrySet(App::Shell &shell, std::string_view key, std::string_view value)
{
	try
	{
		shell.SetDisplaySetting(key, value);
		return true;
	}
	catch (const std::invalid_argument &error)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Info, kClient, "{}", error.what());
		return false;
	}
}


// The player's file as it was before the shell kept a value on trial.
void Restore(
    Jettison::Core::Config &config, const std::string &key, const std::optional<std::string> &kept)
{
	if (kept)
		config.Set(key, *kept);
	else
		config.Unset(key);
}


// The last part of a key, which names the elements and the words of its row.
std::string NameOf(std::string_view key)
{
	return std::string{key.substr(key.rfind('.') + 1)};
}


std::string TextOf(const Jettison::Ui::StringTable &strings, const App::DisplayChoice &choice)
{
	return strings.Format(choice.text, choice.value);
}


VideoRow RowOf(const App::DisplaySetting &setting, const Jettison::Ui::StringTable &strings)
{
	VideoRow row{
	    .key = setting.key,
	    .name = NameOf(setting.key),
	    .heading = {},
	    .title = std::string{strings.Text(setting.name)},
	    .about = {},
	    .note = {},
	    .restart = setting.restart,
	    .choices = {}};
	if (const auto about = strings.Find("manifest.video.about." + row.name))
		row.about = *about;
	std::map<std::string, std::string> refused;
	for (const App::DisplayChoice &choice : setting.choices)
	{
		const std::string text = TextOf(strings, choice);
		row.choices.push_back(
		    {.value = choice.value,
		     .text = text,
		     .chosen = choice.value == setting.value,
		     .refused = !choice.why.empty()});
		if (!choice.why.empty() && choice.why != setting.why)
		{
			std::string &texts = refused[choice.why];
			texts += (texts.empty() ? "" : ", ") + text;
		}
	}
	if (!setting.why.empty())
	{
		const App::DisplayChoice *pNow = ChoiceOf(setting, setting.current);
		row.note = strings.Format(
		    "display.now", pNow != nullptr ? TextOf(strings, *pNow) : setting.current,
		    strings.Text(setting.why));
	}
	for (const auto &[why, texts] : refused)
		row.note += (row.note.empty() ? "" : ". ") +
		            strings.Format("display.refused", texts, strings.Text(why));
	return row;
}
} // namespace


void VideoPanel::Bind(Jettison::Ui::DataModel &data, std::function<void()> save)
{
	m_pData = &data;
	m_save = std::move(save);
	data.Bind("video", &m_screen);
}


void VideoPanel::DefineInput(Jettison::Input::InputSystem &input)
{
	const std::string context{kContext};
	input.DefineContext(context);
	m_padKeys.Define(input, context);
}


void VideoPanel::Present(
    App::Shell &shell, const Jettison::Ui::StringTable &strings, Rml::ElementDocument *pDocument,
    bool large, Clock::time_point now)
{
	// A part of ray tracing on is what a graphics card has with nothing kept, and on a processor the
	// engine takes it as asked for: so only off is ever kept, whoever set it.
	Jettison::Core::Config &kept = shell.UserSettings();
	bool dropped = false;
	for (const std::string_view key : kRayParts)
		if (const auto text = kept.GetString(key); text && Jettison::Core::ParseSwitch(*text) == true)
		{
			kept.Unset(key);
			dropped = true;
		}
	if (dropped)
		m_save();

	if (m_trial && (pDocument == nullptr || now >= m_trial->until))
		PutBack(shell);
	if (pDocument == nullptr)
		return;

	const Settings settings = Listed(shell);
	VideoScreen screen;
	screen.large = large;
	std::string_view heading;
	std::string said;
	for (const App::DisplaySetting &setting : settings)
	{
		VideoRow &row = screen.rows.emplace_back(RowOf(setting, strings));
		screen.pending |= setting.why == App::kWhyRestart;

		// Said once for the rows it is true of in turn, as every part of ray tracing on no graphics
		// card.
		if (setting.why.empty() && row.note == said)
			row.note.clear();
		else
			said = row.note;
		const auto under = std::ranges::find(
		    kHeadings, setting.key, &std::pair<std::string_view, std::string_view>::first);
		if (under != kHeadings.end() && under->second != heading)
		{
			heading = under->second;
			row.heading = strings.Text(heading);
		}
		if (m_trial && setting.key == m_trial->key)
			if (const App::DisplayChoice *pTried = ChoiceOf(setting, m_trial->value))
				screen.trial = strings.Format(
				    "manifest.video.trial", row.title, TextOf(strings, *pTried),
				    std::chrono::ceil<std::chrono::seconds>(m_trial->until - now).count());
	}

	// Of two presets this machine draws alike, the later.
	for (auto preset = kPresets.begin(); preset != kPresets.end(); ++preset)
	{
		const std::vector<Wanted> wanted = Within(*preset, settings);
		if (std::any_of(
		        preset + 1, kPresets.end(),
		        [&](const Preset &later) { return Within(later, settings) == wanted; }))
			continue;
		screen.presets.push_back(
		    {.value = std::string{preset->name},
		     .text = std::string{strings.Text(std::format("manifest.video.preset.{}", preset->name))},
		     .chosen = std::ranges::all_of(
		         wanted, [&settings](const Wanted &each)
		         { return Find(settings, each.key)->value == each.value; }),
		     .refused = false});
	}
	screen.custom = std::ranges::none_of(screen.presets, &VideoChoice::chosen);
	if (screen != m_screen)
	{
		m_screen = std::move(screen);
		m_pData->Changed("video");
	}
	Focus(*pDocument);
}


void VideoPanel::Focus(Rml::ElementDocument &document)
{
	constexpr bool kSeen = true;
	const auto focus = [&document](const std::string &id)
	{
		Rml::Element *pElement = document.GetElementById(id);
		return pElement != nullptr && pElement->IsVisible(kSeen) && pElement->Focus(kSeen);
	};
	if (!m_focus.empty())
	{
		if (focus(m_focus))
			m_focus.clear();
		return;
	}
	const Rml::Element *pFocus = document.GetContext()->GetFocusElement();
	if (pFocus != nullptr && pFocus != &document && pFocus->IsVisible(kSeen) &&
	    pFocus != document.GetContext()->GetRootElement())
		return;
	for (const VideoRow &row : m_screen.rows)
		for (const VideoChoice &choice : row.choices)
			if (choice.chosen && focus(std::format("video-{}-{}", row.name, choice.value)))
				return;
}


void VideoPanel::Set(
    App::Shell &shell, std::string_view key, std::string_view value, Clock::time_point now)
{
	const Settings settings = Listed(shell);
	const App::DisplaySetting *pSetting = Find(settings, key);
	const App::DisplayChoice *pChoice = pSetting != nullptr ? ChoiceOf(*pSetting, value) : nullptr;
	if (pChoice == nullptr || !pChoice->why.empty() || pSetting->value == value)
		return;
	if (m_trial && m_trial->key == key && m_trial->before == value)
	{
		PutBack(shell);
		return;
	}

	// One change is on trial at a time: a player who goes on to another sees the picture.
	Keep(shell);
	Jettison::Core::Config &config = shell.UserSettings();
	const std::string name{key};
	std::optional<std::string> kept = config.GetString(key);
	if (!TrySet(shell, key, value) || (key != App::kFullscreenKey && key != App::kVsyncKey))
		return;
	Restore(config, name, kept);
	m_save();
	m_trial = Trial{
	    .key = name,
	    .value = std::string{value},
	    .before = pSetting->current,
	    .kept = std::move(kept),
	    .until = now + kTrialTime};
	m_focus = "video-keep";
}


void VideoPanel::SetPreset(App::Shell &shell, std::string_view preset)
{
	const auto chosen = std::ranges::find(kPresets, preset, &Preset::name);
	if (chosen == kPresets.end())
		return;
	for (const Wanted &wanted : Within(*chosen, Listed(shell)))
	{
		// Read again, since one set changes what another is.
		const Settings settings = Listed(shell);
		if (Find(settings, wanted.key)->value != wanted.value)
			(void)TrySet(shell, wanted.key, wanted.value);
	}
}


void VideoPanel::Keep(App::Shell &shell)
{
	if (!m_trial)
		return;
	shell.UserSettings().Set(m_trial->key, m_trial->value);
	m_save();
	m_focus = std::format("video-{}-{}", NameOf(m_trial->key), m_trial->value);
	m_trial.reset();
}


void VideoPanel::PutBack(App::Shell &shell)
{
	if (!m_trial)
		return;
	const Trial trial = *std::exchange(m_trial, std::nullopt);
	(void)TrySet(shell, trial.key, trial.before);
	Restore(shell.UserSettings(), trial.key, trial.kept);
	m_save();
	m_focus = std::format("video-{}-{}", NameOf(trial.key), trial.before);
}


bool VideoPanel::Poll(const Jettison::Input::InputSystem &input, Rml::Context &context) const
{
	return m_padKeys.Press(input, context);
}
} // namespace Manifest::Client
