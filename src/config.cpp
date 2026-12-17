#include "Config.hpp"

bool Config::is_digit(unsigned char c)
{
	return std::isdigit(c);
}

bool Config::valid_listen(std::string listen, listenCfg& lisStruct)
{
	std::string port;

	size_t portPos = listen.find(':');
	if (portPos != std::string::npos &&
	    (portPos == 0 || listen.find(':', portPos + 1) != std::string::npos))
		return (false);
	if (portPos != std::string::npos)
		port = listen.substr(portPos + 1);
	else
		port = listen;
	if (port.empty())
		return (false);
	for (size_t i = 0; i < port.size(); i++)
	{
		if (!is_digit(static_cast<unsigned char>(port[i])))
			return (false);
	}

	unsigned int check = 0;
	for (size_t i = 0; i < port.size(); ++i)
	{
		check = check * 10 + (port[i] - '0');
		if (check > 65535)
			return (false);
	}
	if (check == 0)
		return (false);
	if (portPos != std::string::npos)
		lisStruct.host = listen.substr(0, portPos);
	else
		lisStruct.host = "0.0.0.0";
	std::ostringstream canonical;
	// Format the port number without leading zeros
	canonical << check;
	lisStruct.port = canonical.str();
	return (true);
}

bool Config::valid_bsize(std::string bsize)
{
	std::string	bytes;
	std::string	suffix;
	size_t i = 0;
	while (i < bsize.size() && is_digit(static_cast<unsigned char>(bsize[i])))
	{
		bytes += bsize[i];
		i++;
	}
	if (bytes.empty())
		return (false);
	suffix = bsize.substr(i);
	if (suffix.empty())
		return (true);
	if (suffix == "K" || suffix == "k" ||
		suffix == "M" || suffix == "m" ||
		suffix == "G" || suffix == "g")
		return (true);
	return (false);
}

void Config::valid_cfg(const serverCfg& server)
{
	size_t lis_size = server.listen.size();
	if (server.listen.empty())
		throw std::invalid_argument("server has no listen directive");
	if (lis_size > 1)
	{
		for (size_t i = 0; i < lis_size; i++)
		{
			for (size_t j = i + 1; j < lis_size; j++)
			{
				if (server.listen[i].port == server.listen[j].port)
				{
					if (server.listen[i].host == server.listen[j].host)
						throw std::invalid_argument("duplicate listen");
				}
			}
		}
	}
	size_t loc_size = server.locations.size();
	if (loc_size > 1)
	{
		for (size_t i = 0; i < loc_size; i++)
		{
			for (size_t j = i + 1; j < loc_size; j++)
			{
				if (server.locations[i].path == server.locations[j].path)
				{
					throw std::invalid_argument("duplicate location path");
				}
			}
		}
	}
}

void Config::valid_location(const locationCfg& location)
{
	size_t met_size = location.methods.size();
	if (location.methods.empty() && location.redirect.empty())
		throw std::invalid_argument("methods empty");
	if (met_size > 1)
	{
		for (size_t i = 0; i < met_size; i++)
		{
			for (size_t j = i + 1; j < met_size; j++)
			{
				if (location.methods[i] == location.methods[j])
				{
					throw std::invalid_argument("duplicate methods");
				}
			}
		}
	}
}

// Parses and validates an HTTP status code
int Config::parse_status_code(const std::string& value, int minimum, int maximum)
{
	if (value.size() != 3)
		throw std::invalid_argument("invalid HTTP status code");
	for (size_t i = 0; i < value.size(); i++)
	{
		if (!is_digit(static_cast<unsigned char>(value[i])))
			throw std::invalid_argument("invalid HTTP status code");
	}

	int code = std::atoi(value.c_str());

	if (code < minimum || code > maximum)
		throw std::invalid_argument("invalid HTTP status code");
	return (code);
}

locationCfg Config::parse_location(const std::vector<std::string>& tokens, size_t& i)
{
	locationCfg location;

	if (i + 2 >= tokens.size())
		throw std::invalid_argument("location incomplete");
	if (tokens[i + 1].empty() || tokens[i + 1][0] != '/')
	{
		throw std::invalid_argument("not valid path");
	}
	location.path = tokens[i + 1];
	if (tokens[i + 2] != "{")
		throw std::invalid_argument("expected '{' after location");
	i += 3;
	while (i < tokens.size() && tokens[i] != "}")
	{
		const std::string	directive = tokens[i];
		if (directive == "methods")
			parse_methods(tokens, i, location);
		else if (directive == "redirect")
			parse_redirect(tokens, i, location);
		else if (directive == "root")
			parse_root(tokens, i, location);
		else if (directive == "directory_listing")
			parse_directory_listing(tokens, i, location);
		else if (directive == "index")
			parse_index(tokens, i, location);
		else if (directive == "upload")
			parse_upload(tokens, i, location);
		else if (directive == "cgi")
			parse_cgi(tokens, i, location);
		else if (directive == "upload_store")
			parse_upload_store(tokens, i, location);
		else if (directive == "client_max_body_size")
			parse_client_max_body_size(tokens, i, location);
		else if (directive == "cgi_post_only")
			parse_cgi_post_only(tokens, i, location);
		else
			throw std::invalid_argument("unknown location directive: " + directive);
	}
	if (i < tokens.size() && tokens[i] == "}")
		++i;
	else
		throw std::invalid_argument("no closing bracket");
	valid_location(location);
	return (location);
}

serverCfg Config::parse_server(const std::vector<std::string>& tokens, size_t& i)
{
	serverCfg server;

	++i;
	if (i >= tokens.size() || tokens[i] != "{")
		throw std::invalid_argument("expected '{' after server");
	++i;
	while (i < tokens.size() && tokens[i] != "}")
	{
		if (tokens[i] == "listen")
			parse_server_listen(tokens, i, server);
		else if (tokens[i] == "server_name")
			parse_server_name(tokens, i, server);
		else if (tokens[i] == "error_page")
			parse_server_error_page(tokens, i, server);
		else if (tokens[i] == "client_max_body_size")
		{
			if (i + 2 >= tokens.size() || tokens[i + 2] != ";")
				throw std::invalid_argument("invalid max body size");

			if (!valid_bsize(tokens[i + 1]))
				throw std::invalid_argument("invalid max body size");

			server.max_body = tokens[i + 1];
			i += 3;
		}
		else if (tokens[i] == "root")
		{
			if (i + 2 >= tokens.size())
				throw std::invalid_argument("invalid root");
			if (tokens[i + 1].empty())
				throw std::invalid_argument("wrong root path");
			server.root = tokens[i + 1];
			if (tokens[i + 2] != ";")
				throw std::invalid_argument("missing ;");

			i += 3;
		}
		else if (tokens[i] == "location")
		{
			locationCfg location = parse_location(tokens, i);
			server.locations.push_back(location);
		}
		else
		{
			throw std::invalid_argument("unknown server directive: " + tokens[i]);
		}
	}
	if (i < tokens.size() && tokens[i] == "}")
		++i;
	else
		throw std::invalid_argument("no closing bracket");

	valid_cfg(server);
	return (server);
}

std::vector<serverCfg> Config::lexer(std::string cfg)
{
	const std::vector<std::string>	tokens = tokenize(cfg);
	std::vector<serverCfg>	servers;

	for (size_t i = 0; i < tokens.size();)
	{
		if (tokens[i] != "server")
			throw std::invalid_argument("unexpected configuration token: " + tokens[i]);
		servers.push_back(parse_server(tokens, i));
	}
	if (servers.empty())
		throw std::invalid_argument("configuration has no server block");

	check_shared_listeners(servers);
	return (servers);
}

void Config::parse_methods(const std::vector<std::string>& tokens, size_t& i,
								 locationCfg& location)
{
	++i;
	while (i < tokens.size() && tokens[i] != ";")
	{
		if (tokens[i] == "POST" || tokens[i] == "GET" || tokens[i] == "DELETE")
			location.methods.push_back(tokens[i]);
		else
			throw std::invalid_argument("wrong method");
		++i;
	}
	if (i >= tokens.size() || tokens[i] != ";")
		throw std::invalid_argument("missing ;");
	++i;
}

void Config::parse_redirect(const std::vector<std::string>& tokens, size_t& i,
								  locationCfg& location)
{
	if (i + 3 >= tokens.size())
		throw std::invalid_argument("invalid redirect");

	int code = parse_status_code(tokens[i + 1], 300, 399);
	if (code != 301 && code != 302 && code != 303 && code != 307 && code != 308)
		throw std::invalid_argument("unsupported redirect status");
	std::string page = tokens[i + 2];
	if (page.empty() || page[0] != '/')
		throw std::invalid_argument("invalid error path");
	if (tokens[i + 3] != ";")
		throw std::invalid_argument("missing ;");
	location.redirect.push_back(std::make_pair(code, page));
	i += 4;
}

void Config::parse_root(const std::vector<std::string>& tokens, size_t& i,
							  locationCfg& location)
{
	if (i + 2 >= tokens.size())
		throw std::invalid_argument("invalid root");
	if (tokens[i + 1].empty())
		throw std::invalid_argument("wrong root path");
	if (tokens[i + 2] != ";")
		throw std::invalid_argument("missing ;");
	location.root = tokens[i + 1];
	i += 3;
}

void Config::parse_directory_listing(const std::vector<std::string>& tokens, size_t& i,
										   locationCfg& location)
{
	if (i + 2 >= tokens.size())
		throw std::invalid_argument("invalid directory_listing");
	if (tokens[i + 1] == "on")
		location.directory_listing = true;
	else if (tokens[i + 1] == "off")
		location.directory_listing = false;
	else
		throw std::invalid_argument("wrong input for directory_listing");
	if (tokens[i + 2] != ";")
		throw std::invalid_argument("missing ;");
	i += 3;
}

void Config::parse_index(const std::vector<std::string>& tokens, size_t& i,
							   locationCfg& location)
{
	if (i + 2 >= tokens.size())
		throw std::invalid_argument("invalid index");
	if (tokens[i + 2] != ";")
		throw std::invalid_argument("missing ;");
	location.index = tokens[i + 1];
	i += 3;
}

void Config::parse_upload(const std::vector<std::string>& tokens, size_t& i,
								locationCfg& location)
{
	if (i + 2 >= tokens.size())
		throw std::invalid_argument("invalid upload");
	if (tokens[i + 1] == "on")
		location.upload = true;
	else if (tokens[i + 1] == "off")
		location.upload = false;
	else
		throw std::invalid_argument("wrong input for upload");
	if (tokens[i + 2] != ";")
		throw std::invalid_argument("missing ;");
	i += 3;
}

void Config::parse_cgi(const std::vector<std::string>& tokens, size_t& i,
							 locationCfg& location)
{
	if (i + 3 >= tokens.size() || tokens[i + 3] != ";")
		throw std::invalid_argument("invalid cgi directive");

	const std::string&	ext = tokens[i + 1];
	const std::string&	interpreter = tokens[i + 2];

	if (ext.size() < 2 || ext[0] != '.' || interpreter.empty())
		throw std::invalid_argument("invalid CGI configuration");
	for (size_t j = 1; j < ext.size(); ++j)
	{
		if (!std::isalnum(static_cast<unsigned char>(ext[j])))
			throw std::invalid_argument("invalid CGI extension");
	}
	if (location.cgi_store.count(ext))
		throw std::invalid_argument("duplicate CGI extension");
	location.cgi_store[ext] = interpreter;
	i += 4;
}

void Config::parse_upload_store(const std::vector<std::string>& tokens, size_t& i,
									  locationCfg& location)
{
	if (i + 2 >= tokens.size())
		throw std::invalid_argument("invalid upload_store");
	if (tokens[i + 1].empty())
		throw std::invalid_argument("invalid path for upload");
	location.upload_store = tokens[i + 1];
	if (tokens[i + 2] != ";")
		throw std::invalid_argument("missing ;");
	i += 3;
}

void Config::parse_client_max_body_size(const std::vector<std::string>& tokens, size_t& i,
											  locationCfg& location)
{
	if (i + 2 >= tokens.size() || tokens[i + 2] != ";" || !valid_bsize(tokens[i + 1]))
		throw std::invalid_argument("invalid location body size");
	location.max_body = tokens[i + 1];
	i += 3;
}

void Config::parse_cgi_post_only(const std::vector<std::string>& tokens, size_t& i,
									   locationCfg& location)
{
	if (i + 2 >= tokens.size() || tokens[i + 2] != ";" ||
	    (tokens[i + 1] != "on" && tokens[i + 1] != "off"))
		throw std::invalid_argument("invalid cgi_post_only");
	location.cgi_post_only = tokens[i + 1] == "on";
	i += 3;
}

void Config::parse_server_listen(const std::vector<std::string>& tokens, size_t& i,
									   serverCfg& server)
{
	if (i + 2 < tokens.size() && tokens[i + 1] != ";" && tokens[i + 2] == ";")
	{
		listenCfg listen;
		if (!valid_listen(tokens[i + 1], listen))
			throw std::invalid_argument("invalid listen");
		server.listen.push_back(listen);
	}
	else
		throw std::invalid_argument("no port");
	i += 3;
}

void Config::parse_server_error_page(const std::vector<std::string>& tokens, size_t& i,
										   serverCfg& server)
{
	if (i + 3 >= tokens.size())
		throw std::invalid_argument("invalid error page");

	int code = parse_status_code(tokens[i + 1], 400, 599);
	std::string page = tokens[i + 2];
	if (page.empty() || page[0] != '/')
		throw std::invalid_argument("invalid error path");
	if (tokens[i + 3] != ";")
		throw std::invalid_argument("missing ;");
	server.error_pages.push_back(std::make_pair(code, page));
	i += 4;
}

std::vector<std::string> Config::tokenize(const std::string& cfg)
{
	std::ifstream config(cfg.c_str());
	std::string line;
	std::vector<std::string> tokens;

	if (!config.is_open())
		throw std::runtime_error("can't open a file");

	while (getline(config, line))
	{
		std::string word;

		for (size_t i = 0; i < line.length(); i++)
		{
			char c = line[i];

			if (c == '#')
				break;
			if (c == ' ' || c == '\t')
			{
				if (!word.empty())
				{
					tokens.push_back(word);
					word.clear();
				}
				continue;
			}
			if (c == '{' || c == '}' || c == ';')
			{
				if (!word.empty())
				{
					tokens.push_back(word);
					word.clear();
				}
				tokens.push_back(std::string(1, c));
				continue;
			}
			word += c;
		}
		if (!word.empty())
		{
			tokens.push_back(word);
		}
	}
	return (tokens);
}

void Config::parse_server_name(const std::vector<std::string>& tokens,
									 size_t& i, serverCfg& server)
{
	const size_t start = ++i;
	while (i < tokens.size() && tokens[i] != ";")
	{
		std::string name = tokens[i++];
		for (size_t k = 0; k < name.size(); ++k)
		{
			unsigned char c = static_cast<unsigned char>(name[k]);
			if (!std::isalnum(c) && c != '.' && c != '-' && c != '_')
				throw std::invalid_argument("invalid server_name: " + name);
			name[k] = static_cast<char>(std::tolower(c));
		}
		if (std::find(server.server_names.begin(), server.server_names.end(), name)
			!= server.server_names.end())
			throw std::invalid_argument("duplicate server_name: " + name);
		server.server_names.push_back(name);
	}
	if (i == start || i == tokens.size())
		throw std::invalid_argument("invalid server_name directive");
	++i;
}

bool Config::share_listener(const serverCfg& a, const serverCfg& b)
{
	for (size_t i = 0; i < a.listen.size(); ++i)
		for (size_t j = 0; j < b.listen.size(); ++j)
			if (a.listen[i].host == b.listen[j].host && a.listen[i].port == b.listen[j].port)
				return true;
	return false;
}

void Config::check_shared_listeners(const std::vector<serverCfg>& servers)
{
	for (size_t i = 0; i < servers.size(); ++i)
		for (size_t j = i + 1; j < servers.size(); ++j)
		{
			const serverCfg& a = servers[i];
			const serverCfg& b = servers[j];
			if (!share_listener(a, b))
				continue;
			if (a.server_names.empty() && b.server_names.empty())
				throw std::invalid_argument("shared listener without server_name");
			for (size_t k = 0; k < a.server_names.size(); ++k)
				if (std::find(b.server_names.begin(), b.server_names.end(), a.server_names[k])
					!= b.server_names.end())
					throw std::invalid_argument("duplicate server_name on shared listener: " + a.server_names[k]);
		}
}
