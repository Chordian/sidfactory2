#pragma once

#include <cstdarg>
#include <cstdio>

// Stand-in for the test: logs to the console, without SDL
namespace Utility
{
	class Logging
	{
	public:
		static Logging& instance()
		{
			static Logging instance;
			return instance;
		}

		void Info(const char* inFormat, ...)
		{
			va_list arguments;
			va_start(arguments, inFormat);
			Print(inFormat, arguments);
			va_end(arguments);
		}

		void Warning(const char* inFormat, ...)
		{
			va_list arguments;
			va_start(arguments, inFormat);
			Print(inFormat, arguments);
			va_end(arguments);
		}

	private:
		void Print(const char* inFormat, va_list inArguments)
		{
			std::printf("      ");
			std::vprintf(inFormat, inArguments);
			std::printf("\n");
		}
	};
}
