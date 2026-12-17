#ifndef CONFIG_HPP
# define CONFIG_HPP

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <sstream>
#include <algorithm>
#include <stdexcept>
#include <map>

struct locationCfg
{
	std::vector<std::string>	methods;
	std::vector<std::pair<int, std::string> >	redirect;
	std::map<std::string, std::string>	cgi_store;
	std::string	path;
	std::string	root;
	std::string	index;
	bool		directory_listing;
	bool		upload;
	std::string	upload_store;
	std::string	max_body;
	bool		cgi_post_only;

	locationCfg() : directory_listing(false), upload(false), cgi_post_only(false)
	{
	}
};

struct listenCfg
{
	std::string	host;
	std::string	port;
};

struct serverCfg
{
	std::vector<listenCfg>		listen;
	std::vector<std::string>	server_names;
	std::vector<locationCfg>	locations;

	std::vector<std::pair<int, std::string> >	error_pages;
	std::string	max_body;
	std::string	root;
};

struct serverCon
{
	int	listener;
	int	server;
	std::vector<int>	servers;
	std::string	host;
	std::string	port;
	std::vector<int>	clients;
};

class Config
{
	public:
		static std::vector<serverCfg>	lexer(std::string cfg);

	private:
		static void	parse_server_name(const std::vector<std::string> &tokens, size_t &i, serverCfg &server);
		static void	check_shared_listeners(const std::vector<serverCfg> &servers);
		static bool	share_listener(const serverCfg &a, const serverCfg &b);
		static bool	is_digit(unsigned char c);
		static bool	valid_listen(std::string listen, listenCfg &lisStruct);
		static bool	valid_bsize(std::string bsize);
		static void	valid_cfg(const serverCfg &server);
		static void	valid_location(const locationCfg &location);
		static int	parse_status_code(const std::string &value, int minimum, int maximum);
		static locationCfg	parse_location(const std::vector<std::string> &tokens, size_t &i);
		static serverCfg	parse_server(const std::vector<std::string> &tokens, size_t &i);
		static void	parse_methods(const std::vector<std::string> &tokens, size_t &i,
								locationCfg &location);
		static void	parse_redirect(const std::vector<std::string> &tokens, size_t &i,
								locationCfg &location);
		static void	parse_root(const std::vector<std::string> &tokens, size_t &i,
							locationCfg &location);
		static void	parse_directory_listing(const std::vector<std::string> &tokens, size_t &i,
											locationCfg &location);
		static void	parse_index(const std::vector<std::string> &tokens, size_t &i,
								locationCfg &location);
		static void	parse_upload(const std::vector<std::string> &tokens, size_t &i,
								locationCfg &location);
		static void	parse_cgi(const std::vector<std::string> &tokens, size_t &i, locationCfg &location);
		static void	parse_upload_store(const std::vector<std::string> &tokens, size_t &i,
									locationCfg &location);
		static void	parse_client_max_body_size(const std::vector<std::string> &tokens, size_t &i,
											locationCfg &location);
		static void	parse_cgi_post_only(const std::vector<std::string> &tokens, size_t &i,
										locationCfg &location);
		static void	parse_server_listen(const std::vector<std::string> &tokens, size_t &i,
										serverCfg &server);
		static void	parse_server_error_page(const std::vector<std::string> &tokens, size_t &i,
											serverCfg &server);
		static std::vector<std::string>	tokenize(const std::string &cfg);
};

#endif
