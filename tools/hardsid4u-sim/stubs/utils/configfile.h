#pragma once

#include <string>

// Stand-in for the test: every configuration value has its default
namespace Utility
{
	class ConfigFile {};

	namespace Config
	{
		struct ConfigValueInt { using DATATYPE = int; };
		struct ConfigValueString { using DATATYPE = std::string; };
	}

	template <typename T, typename RT = typename T::DATATYPE>
	RT GetSingleConfigurationValue(const ConfigFile&, const std::string&, RT inDefault)
	{
		return inDefault;
	}
}
