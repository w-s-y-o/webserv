#include "Cgi.hpp"
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <cstdlib>
#include <cctype>
#include <netinet/in.h>

// Returns true if the CGI script is found for the given path, false otherwise.
bool Cgi::find_cgi_handler(const locationCfg &location, const std::string &path,
						   std::string &interpreter, size_t &script_end)
{
	// Iterate through the CGI handlers defined in the location configuration.
	for (std::map<std::string, std::string>::const_iterator it = location.cgi_store.begin();
		 it != location.cgi_store.end(); ++it)
	{
		const std::string &ext = it->first;
		size_t pos = path.find(ext, location.path.size());
		while (pos != std::string::npos)
		{
			size_t end = pos + ext.size();
			size_t slash = path.rfind('/', pos);

			if (slash != std::string::npos && pos > slash + 1 &&
				(end == path.size() || path[end] == '/'))
			{
				interpreter = it->second;
				script_end = end;
				return true;
			}
			pos = path.find(ext, pos + 1);
		}
	}
	return false;
}

// Constructs the full path to the CGI script based on the location configuration and the requested path.
// Example: If the location root is "/var/www/cgi-bin" and the requested path is "/cgi-bin/script.py",
// this function will return "/var/www/cgi-bin/script.py".
std::string Cgi::make_script_path(const locationCfg &loc, const std::string &path)
{
	std::string script = loc.root;

	if (loc.root.empty() || path.size() <= loc.path.size() ||
		path.compare(0, loc.path.size(), loc.path) != 0 || path[loc.path.size()] != '/')
		return "";
	if (script[script.size() - 1] == '/')
		script.erase(script.size() - 1);
	return (script + path.substr(loc.path.size()));
}

// Validates the CGI script path to ensure it exists and is a regular file.
int Cgi::validate_cgi_script(const std::string &script)
{
	struct stat info;

	if (script.empty())
		return (403);
	if (stat(script.c_str(), &info) != 0)
		return (404);
	if (!S_ISREG(info.st_mode))
		return (403);

	size_t start = script[0] == '/' ? 1 : 0;

	while (start < script.size())
	{
		size_t slash = script.find('/', start);
		bool is_directory = slash != std::string::npos;
		std::string current = script.substr(0, is_directory ? slash : script.size());

		if (current.empty())
			return 403;

		int flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK;
		if (is_directory)
			flags |= O_DIRECTORY;

		int fd = open(current.c_str(), flags);
		if (fd == -1)
			return (403);
		close(fd);
		if (!is_directory)
			break;
		start = slash + 1;
	}
	return (200);
}

//
// How start_cgi works:
// Function					Purpose
// stat()				Verify that the script exists and is a regular file
// pipe()				Create communication channels
// fork()				Create a separate CGI process
// dup2()				Connect the child stdin and stdout
// execve()				Start the configured Python interpreter
// fcntl()				Make the parent CGI output pipe non-blocking
// pfds.push_back()		Register that pipe in the existing poll() loop
//

int Cgi::start_cgi(const locationCfg &loc, const std::string &path,
				   const std::string &interpreter, size_t script_end,
				   const HTTPMessage &request, ClientState &client,
				   std::vector<pollfd> &pfds, int client_fd)
{
	const std::string	script_url = path.substr(0, script_end);
	const std::string	path_info = path.substr(script_end);
	std::string	script = make_script_path(loc, script_url);
	std::string	query; // Extract the query string from the request target, if present.
	int			input[2];
	int			output[2];
	size_t		q = request.target.find('?');
	int			path_status = validate_cgi_script(script);

	if (path_status != 200 && !(loc.cgi_post_only && path_status == 404))
		return (path_status);
	if (open_pipes(input, output) != 200)
		return (500);
	if (q != std::string::npos)
		query = request.target.substr(q + 1);

	size_t last_slash = script.find_last_of('/');
	std::string work_dir = last_slash == std::string::npos ? "." : script.substr(0, last_slash);
	std::string script_arg =
		"./" + script.substr(last_slash == std::string::npos ? 0 : last_slash + 1);

	// Build the environment variables for the CGI script.
	std::vector<std::string> values;
	build_environment(loc, path, script_url, path_info, script_arg, query, request, client_fd,
					  values);
	std::vector<char *> env;

	for (size_t i = 0; i < values.size(); ++i)
		env.push_back(const_cast<char *>(values[i].c_str()));
	env.push_back(NULL);

	pid_t pid = fork();

	if (pid == -1)
	{
		close(input[0]);
		close(input[1]);
		close(output[0]);
		close(output[1]);
		return (500);
	}
	if (pid == 0)
	{
		run_child(interpreter, script_arg, work_dir, input, output, pfds, env);
	}
	register_child(pid, input, output, request, client, pfds);
	return (200);
}

std::string Cgi::lowercase_cgi(std::string str)
{
	for (size_t i = 0; i < str.size(); ++i)
	{
		if (str[i] >= 'A' && str[i] <= 'Z')
			str[i] = static_cast<char>(str[i] - 'A' + 'a');
	}
	return (str);
}

bool Cgi::valid_cgi_header_name(const std::string &name)
{
	const std::string special = "!#$%&'*+-.^_`|~";

	if (name.empty())
		return (false);
	for (size_t i = 0; i < name.size(); ++i)
	{
		unsigned char c = static_cast<unsigned char>(name[i]);

		if (!std::isalnum(c) && special.find(c) == std::string::npos)
			return (false);
	}
	return (true);
}

int Cgi::parse_cgi_response(const std::string &raw, HTTPResponse &response)
{
	size_t crlf = raw.find("\r\n\r\n");
	size_t lf = raw.find("\n\n");
	size_t sep = crlf;
	size_t skip = 4;

	if (lf != std::string::npos && (crlf == std::string::npos || lf < crlf))
	{
		sep = lf;
		skip = 2;
	}
	if (sep == std::string::npos || sep > 8192)
		return (502);

	HTTPResponse parsed;
	parsed.status = 200;

	HeaderState state;
	size_t pos = 0;

	while (pos < sep)
	{
		size_t end = raw.find('\n', pos);

		if (end == std::string::npos || end > sep)
			end = sep;

		std::string line = raw.substr(pos, end - pos);
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);

		size_t colon = line.find(':');
		if (colon == std::string::npos || !valid_cgi_header_name(line.substr(0, colon)))
			return (502);

		std::string key = lowercase_cgi(line.substr(0, colon));
		std::string name = line.substr(0, colon);
		std::string value = line.substr(colon + 1);
		size_t first = value.find_first_not_of(" \t");
		value = first == std::string::npos ? "" : value.substr(first);
		for (size_t j = 0; j < value.size(); ++j)
		{
			unsigned char c = static_cast<unsigned char>(value[j]);

			if ((c < 32 && c != '\t') || c == 127)
				return (502);
		}
		if (apply_header(key, name, value, parsed, state) != 200)
			return 502;
		pos = end + 1;
	}
	if (!state.has_type && !state.has_location)
		return (502);
	if (state.has_location && !state.has_status)
		parsed.status = 302;
	parsed.body = raw.substr(sep + skip);
	if (state.has_length && state.declared_length != parsed.body.size())
		return (502);
	response = parsed;
	return (200);
}

void Cgi::track_killed_cgi(pid_t pid)
{
	if (pid > 0)
		canceled_cgi.push_back(pid);
}

// Reaps any CGI processes that have been marked as canceled.
// Wait for the process to finish and clean up its resources.
void Cgi::reap_cgi_children(std::map<int, ClientState> &clients)
{
	reap_canceled();

	for (std::map<int, ClientState>::iterator it = clients.begin(); it != clients.end(); ++it)
	{
		ClientState &c = it->second;

		if (c.cgi_pid <= 0 || c.cgi_exited)
			continue;

		int status;
		pid_t result = waitpid(c.cgi_pid, &status, WNOHANG);

		if (result == 0)
			continue;
		if (result == -1)
		{
			if (errno == EINTR)
				continue;
			c.cgi_exited = true;
			c.cgi_ok = false;
			continue;
		}

		c.cgi_exited = true;
		c.cgi_ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
	}
}

int Cgi::open_pipes(int input[2], int output[2])
{
	if (pipe(input) == -1)
		return (500);
	if (pipe(output) == -1)
	{
		close(input[0]);
		close(input[1]);
		return (500);
	}
	if (fcntl(input[1], F_SETFL, O_NONBLOCK) == -1 || fcntl(output[0], F_SETFL, O_NONBLOCK) == -1)
	{
		close(input[0]);
		close(input[1]);
		close(output[0]);
		close(output[1]);
		return (500);
	}
	return (200);
}

void Cgi::build_environment(const locationCfg &loc, const std::string &path,
							const std::string &script_url, const std::string &path_info,
							const std::string &script_arg, const std::string &query,
							const HTTPMessage &request, int client_fd,
							std::vector<std::string> &values)
{
	std::stringstream length;
	length << request.body.size();

	values.push_back("GATEWAY_INTERFACE=CGI/1.1");
	values.push_back("REDIRECT_STATUS=200");
	values.push_back("SERVER_SOFTWARE=webserv");
	values.push_back("SERVER_PROTOCOL=" + request.version);
	values.push_back("REQUEST_METHOD=" + request.method);
	values.push_back("REQUEST_URI=" + request.target);
	values.push_back("QUERY_STRING=" + query);
	values.push_back("SCRIPT_NAME=" + script_url);
	values.push_back("PATH_INFO=" + (path_info.empty() && loc.cgi_post_only ? path : path_info));
	values.push_back("SCRIPT_FILENAME=" + script_arg);

	struct sockaddr_in local_addr;
	std::memset(&local_addr, 0, sizeof(local_addr));
	socklen_t addr_len = sizeof(local_addr);
	if (getsockname(client_fd, reinterpret_cast<struct sockaddr *>(&local_addr), &addr_len) == 0 &&
		local_addr.sin_family == AF_INET)
	{
		std::stringstream port;
		port << ntohs(local_addr.sin_port);
		values.push_back("SERVER_PORT=" + port.str());
	}
	values.push_back("CONTENT_LENGTH=" + length.str());

	std::map<std::string, std::string>::const_iterator type;
	type = request.headers.find("content-type");
	values.push_back("CONTENT_TYPE=" + (type == request.headers.end() ? "" : type->second));
	for (std::map<std::string, std::string>::const_iterator it = request.headers.begin();
		 it != request.headers.end(); ++it)
	{
		if (it->first == "content-type" || it->first == "content-length" ||
			it->first == "transfer-encoding")
			continue;

		std::string key = "HTTP_";

		for (size_t j = 0; j < it->first.size(); ++j)
		{
			char ch = it->first[j];
			key +=
				ch == '-' ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
		}
		values.push_back(key + "=" + it->second);
	}
}

void Cgi::run_child(const std::string &interpreter, const std::string &script_arg,
					const std::string &work_dir, int input[2], int output[2],
					const std::vector<pollfd> &pfds, std::vector<char *> &env)
{
	char *argv[] = {
		const_cast<char *>(interpreter.c_str()),
		const_cast<char *>(script_arg.c_str()),
		NULL
	};
	close(input[1]);
	close(output[0]);
	if (dup2(input[0], STDIN_FILENO) == -1 || dup2(output[1], STDOUT_FILENO) == -1)
		std::exit(127);
	close(input[0]);
	close(output[1]);
	for (size_t i = 0; i < pfds.size(); ++i)
	{
		if (pfds[i].fd > STDERR_FILENO)
			close(pfds[i].fd);
	}
	if (chdir(work_dir.c_str()) == -1)
		std::exit(127);
	execve(interpreter.c_str(), argv, &env[0]);
	std::exit(127);
}

void Cgi::register_child(pid_t pid, int input[2], int output[2], const HTTPMessage &request,
						 ClientState &client, std::vector<pollfd> &pfds)
{

	close(input[0]);
	close(output[1]);
	client.cgi_pid = pid;
	client.cgi_started = std::time(NULL);
	client.cgi_eof = false;
	client.cgi_exited = false;
	client.cgi_ok = false;
	client.cgi_headers_done = false;
	client.cgi_fd = output[0];
	client.cgi_output.clear();
	client.cgi_body = request.body;
	client.cgi_sent = 0;
	client.cgi_stdin_fd = -1;
	if (request.method == "POST" && !client.cgi_body.empty())
	{
		client.cgi_stdin_fd = input[1];

		struct pollfd in_pfd;
		in_pfd.fd = input[1];
		in_pfd.events = POLLOUT;
		in_pfd.revents = 0;
		pfds.push_back(in_pfd);
	}
	else
		close(input[1]);

	struct pollfd pfd;
	pfd.fd = output[0];
	pfd.events = POLLIN;
	pfd.revents = 0;
	pfds.push_back(pfd);
}

int Cgi::apply_header(const std::string &key, const std::string &name,
					  const std::string &value, HTTPResponse &parsed, HeaderState &state)
{

	if (key == "content-type")
	{
		if (state.has_type || value.empty())
			return (502);
		state.has_type = true;
		parsed.content_type = value;
	}
	else if (key == "status")
	{
		if (state.has_status || value.size() < 3 || value[0] < '2' || value[0] > '5' ||
			value[1] < '0' || value[1] > '9' || value[2] < '0' || value[2] > '9' ||
			(value.size() > 3 && value[3] != ' '))
			return (502);
		state.has_status = true;
		parsed.status = (value[0] - '0') * 100 + (value[1] - '0') * 10 + (value[2] - '0');
	}
	else if (key == "content-length")
	{
		if (state.has_length || value.empty())
			return (502);
		state.has_length = true;
		for (size_t j = 0; j < value.size(); ++j)
		{
			if (value[j] < '0' || value[j] > '9')
				return (502);
			size_t digit = static_cast<size_t>(value[j] - '0');
			if (state.declared_length > (static_cast<size_t>(-1) - digit) / 10)
				return (502);
			state.declared_length = state.declared_length * 10 + digit;
		}
	}
	else if (key == "transfer-encoding" || key == "connection" || key == "keep-alive" ||
			 key == "upgrade")
	{
		return (502);
	}
	else
	{
		if (key == "location")
			state.has_location = true;
		parsed.extra_headers.push_back(std::make_pair(name, value));
	}
	return 200;
}

void Cgi::reap_canceled()
{
	for (size_t i = 0; i < canceled_cgi.size();)
	{
		int status;
		pid_t result = waitpid(canceled_cgi[i], &status, WNOHANG);
		if (result == 0 || (result == -1 && errno == EINTR))
			++i;
		else
			canceled_cgi.erase(canceled_cgi.begin() + i);
	}
}
