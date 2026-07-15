#include "Application.h"
#include "IO.h"

namespace mmw = MikuMikuWorld;
mmw::Application app;

#ifdef _WIN32
int main()
{
	int argc;
	const auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!args)
	{
		IO::messageBox(APP_NAME,
					   "CommandLineToArgvW failed...",
					   IO::MessageBoxButtons::Ok,
		               IO::MessageBoxIcon::Error);
		return 1;
	}
#else
int main(int argc, char** argv)
{
#endif
#ifndef DEBUG
	try
	{
#endif
#ifdef _WIN32
		std::string dir = IO::File::getFilepath(IO::wideStringToMb(args[0]));
#else
		std::string dir = IO::File::getFilepath(argv[0]);
#endif
		mmw::Result result = app.initialize(dir);

		if (!result.isOk())
			throw(std::exception(result.getMessage().c_str()));

#ifdef _WIN32
		for (int i = 1; i < argc; ++i)
			app.appendOpenFile(IO::wideStringToMb(args[i]));
#else
		for (int i = 1; i < argc; ++i)
			app.appendOpenFile(argv[i]);
#endif

		app.handlePendingOpenFiles();
		app.run();
#ifndef DEBUG
	}
	catch (const std::exception& ex)
	{
		const std::string msg =
		    std::string(
		        "An unhandled exception has occurred and the application will now close.\n\n")
		        .append(ex.what())
		        .append("\n\nApplication Version: ")
		        .append(mmw::Application::getAppVersion());

		IO::messageBox(APP_NAME, msg, IO::MessageBoxButtons::Ok, IO::MessageBoxIcon::Error);
	}
#endif

	app.dispose();
	return 0;
}
