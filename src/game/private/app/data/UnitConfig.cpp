#include "app/data/UnitConfig.h"

#include "app/data/UnitConfigEmit.h"
#include "app/data/UnitConfigParse.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "units/UnitTypeInfo.h"
#include "app/data/UnitConfigDefaults.h"
#include <algorithm>
#include <expected>
#include <utility>
#include <vector>
#include "raylib.h"

const char *UnitConfigFilename(UnitType type)
{
	return InfoOf(type).fileStem;
}

std::expected<UnitConfig, ConfigError> LoadUnitConfig(const std::string &path)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
	{
		return std::unexpected(ConfigError::FileUnreadable);
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	const std::string stem = std::filesystem::path(path).stem().string();
	return ParseUnitConfigJson(ss.str(), stem);
}

std::expected<void, ConfigError> SaveUnitConfig(const std::string &path,
                                               const UnitConfig &config)
{
	const std::string json = UnitConfigToJson(config);
	if (json.empty())
	{
		return std::unexpected(ConfigError::InvalidData);
	}
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out)
	{
		return std::unexpected(ConfigError::FileUnwritable);
	}
	out << json;
	if (!out)
	{
		return std::unexpected(ConfigError::FileUnwritable);
	}
	return {};
}

namespace
{

std::vector<UnitConfig> gActiveConfigs;

void EnsureActiveDefaults()
{
	if (!gActiveConfigs.empty())
	{
		return;
	}
	for (int i = 0; i < static_cast<int>(UnitType::Count); ++i)
	{
		gActiveConfigs.push_back(DefaultUnitConfig(static_cast<UnitType>(i)));
	}
}

} // namespace

std::vector<UnitConfig> LoadAllUnitConfigs(const std::string &dir)
{
	std::vector<UnitConfig> configs;
	std::error_code ec;
	std::filesystem::directory_iterator it(dir, ec);
	if (ec)
	{
		return configs;
	}
	const std::filesystem::directory_iterator end;
	for (; it != end; it.increment(ec))
	{
		if (ec || !it->is_regular_file(ec) || it->path().extension() != ".json")
		{
			continue;
		}
		const std::string path = it->path().string();
		const std::string stem = it->path().stem().string();
		const std::expected<UnitConfig, ConfigError> loaded = LoadUnitConfig(path);
		if (!loaded)
		{
			if (IsUnitConfigStem(stem))
			{
				TraceLog(LOG_WARNING, "config %s rejected: %s", path.c_str(),
						 Describe(loaded.error()));
			}
			continue;
		}
		configs.push_back(std::move(*loaded));
	}
	std::sort(configs.begin(), configs.end(),
			  [](const UnitConfig &a, const UnitConfig &b) { return a.type < b.type; });
	return configs;
}

const UnitConfig &ActiveUnitConfig(UnitType type)
{
	EnsureActiveDefaults();
	const int index = static_cast<int>(type);
	if (index < 0 || index >= static_cast<int>(gActiveConfigs.size()))
	{
		EnsureActiveDefaults();
		return gActiveConfigs.front();
	}
	// gActiveConfigs holds one entry per UnitType in enum order (see SetActiveUnitConfigs).
	return gActiveConfigs[static_cast<std::size_t>(index)];
}

void SetActiveUnitConfigs(const std::vector<UnitConfig> &configs)
{
	gActiveConfigs.clear();
	for (int i = 0; i < static_cast<int>(UnitType::Count); ++i)
	{
		const UnitType type = static_cast<UnitType>(i);
		bool found = false;
		for (const UnitConfig &config : configs)
		{
			const std::expected<UnitType, ConfigError> parsed =
				ParseUnitTypeName(config.type);
			if (parsed && *parsed == type)
			{
				gActiveConfigs.push_back(config);
				found = true;
				break;
			}
		}
		if (!found)
		{
			gActiveConfigs.push_back(DefaultUnitConfig(type));
		}
	}
}

void ResetActiveUnitConfigs()
{
	gActiveConfigs.clear();
	EnsureActiveDefaults();
}

bool RefreshActiveUnitConfigs(const std::string &dir)
{
	const std::vector<UnitConfig> loaded = LoadAllUnitConfigs(dir);
	if (loaded.empty())
	{
		return false;
	}
	SetActiveUnitConfigs(loaded);
	return true;
}

bool RefreshActiveUnitConfigsFromSearch()
{
	static const char *kDirs[] = { "data/configs", "../../data/configs",
								   "../../../data/configs" };
	for (const char *dir : kDirs)
	{
		if (RefreshActiveUnitConfigs(dir))
		{
			return true;
		}
	}
	return false;
}
