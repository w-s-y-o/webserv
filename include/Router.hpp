#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "Socket.hpp"
#include <dirent.h>
#include <iterator>
#include <sys/stat.h>

class Router
{
	public:
		static const locationCfg*	find_location(const serverCfg& server, const std::string& target);
		static int	get_url_path(const std::string& target, std::string& path);
		static int	serve_static_file(const serverCfg& server, const locationCfg& location,
									const std::string& path, HTTPResponse& response,
									const std::string& target);
		static bool	is_method_allowed(const locationCfg& location, const std::string& method);
		static int	save_upload_file(const locationCfg& location, const std::string& url,
									const std::string& body);
		static int	delete_upload_file(const locationCfg& location, const std::string& url);

	private:
		static int	convert_hex(char c);
		static std::string	escape_html(const std::string& value);
		static std::string	encode_url(const std::string& value, bool keep_slash);
		static int	serve_directory_listing(const std::string& directory, const std::string& url,
										HTTPResponse& response);
		static bool	has_symlink(const std::string& root, const std::string& rel);
		static bool	upload_file_path(const locationCfg& location, const std::string& url,
									std::string& result);
		static bool	valid_upload_directory(const std::string& dir);
		static int	resolve_directory(const locationCfg& location, const std::string& root_dir,
									std::string& file_path, const std::string& path,
									HTTPResponse& response, const std::string& target);
		static int	read_static_file(const std::string& file_path, HTTPResponse& response);
};

#endif
