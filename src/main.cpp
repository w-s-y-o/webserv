#include "Webserv.hpp"
#include <csignal>

int main(int ac, char **av)
{
	if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR)
		return 1;
	if (ac != 2)
	{
		std::cerr << "Usage: ./webserv [configuration file]" << std::endl;
		return 1;
	}
	try
	{
		Webserv server(Config::lexer(av[1]));
		return server.run();
	}
	catch (const std::exception &e)
	{
		std::cerr << e.what() << std::endl;
		return 1;
	}
}
