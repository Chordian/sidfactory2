#pragma once

#include "utils/configfile.h"

// Stand-in for the test, without a platform and without SDL
namespace Utility
{
	class Global
	{
	public:
		static Global& instance()
		{
			static Global instance;
			return instance;
		}

		ConfigFile& GetConfig() { return m_Config; }

	private:
		ConfigFile m_Config;
	};
}
