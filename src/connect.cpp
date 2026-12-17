#include "Webserv.hpp"
#include <fcntl.h>
#include <limits>
#include <signal.h>
#include <sys/wait.h>

Webserv::Webserv(const std::vector<serverCfg> &config) : servers_(config)
{
}

Webserv::~Webserv()
{
	while (!clients_.empty())
	{
		std::map<int, ClientState>::iterator it = clients_.begin();
		stop_cgi(it->second);
		close(it->first);
		clients_.erase(it);
	}
	for (size_t i = 0; i < fds_.size(); ++i)
		close(fds_[i].listener);
}

bool Webserv::is_listener(int fd)
{
	for (size_t i = 0; i < fds_.size(); ++i)
		if (fds_[i].listener == fd)
			return true;
	return false;
}

int Webserv::get_listener_socket(const std::string &host, const std::string &port)
{
	struct addrinfo hints = {};
	struct addrinfo *ai = NULL;
	int error;
	int yes = 1;
	int listener = -1;

	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	error = getaddrinfo(host.empty() ? NULL : host.c_str(), port.c_str(), &hints, &ai);
	if (error != 0)
	{
		std::cerr << "getaddrinfo: " << gai_strerror(error) << std::endl;
		return (-1);
	}
	for (struct addrinfo *p = ai; p != NULL; p = p->ai_next)
	{
		listener = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (listener == -1)
			continue;
		if (fcntl(listener, F_SETFL, O_NONBLOCK) != -1 &&
			setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) != -1 &&
			bind(listener, p->ai_addr, p->ai_addrlen) != -1 && listen(listener, SOMAXCONN) != -1)
			break;
		close(listener);
		listener = -1;
	}
	freeaddrinfo(ai);
	return (listener);
}

void Webserv::remove_poll_fd(int fd)
{
	for (size_t i = 0; i < pfds_.size(); ++i)
	{
		if (pfds_[i].fd == fd)
		{
			pfds_.erase(pfds_.begin() + i);
			return;
		}
	}
}

void Webserv::stop_cgi(ClientState &c)
{
	if (c.cgi_fd >= 0)
	{
		close(c.cgi_fd);
		remove_poll_fd(c.cgi_fd);
		c.cgi_fd = -1;
	}
	if (c.cgi_stdin_fd >= 0)
	{
		close(c.cgi_stdin_fd);
		remove_poll_fd(c.cgi_stdin_fd);
		c.cgi_stdin_fd = -1;
	}
	if (c.cgi_pid > 0)
	{
		if (!c.cgi_exited)
		{
			kill(c.cgi_pid, SIGKILL);
			cgi_.track_killed_cgi(c.cgi_pid);
		}
		c.cgi_pid = -1;
	}
	std::string().swap(c.cgi_body);
	std::string().swap(c.cgi_output);
	c.cgi_eof = false;
}

void Webserv::close_client(size_t i)
{
	int fd = pfds_[i].fd;

	for (size_t s = 0; s < fds_.size(); ++s)
	{
		for (size_t j = 0; j < fds_[s].clients.size(); ++j)
		{
			if (fds_[s].clients[j] == fd)
			{
				fds_[s].clients.erase(fds_[s].clients.begin() + j);
				break;
			}
		}
	}
	std::map<int, ClientState>::iterator it = clients_.find(fd);

	if (it != clients_.end())
		stop_cgi(it->second);
	clients_.erase(fd);
	close(fd);
	remove_poll_fd(fd);
}

void Webserv::handle_new_connection(int listener)
{
	for (int accepted = 0; accepted < 64; ++accepted)
	{
		struct sockaddr_storage addr = {};
		socklen_t size = sizeof(addr);
		int fd = accept(listener, reinterpret_cast<struct sockaddr *>(&addr), &size);
		if (fd == -1)
			return;
		if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1)
		{
			close(fd);
			continue;
		}
		if (!register_client(listener, fd))
			close(fd);
	}
}

void Webserv::queue_response(int fd, ClientState &client, int error_status)
{
	int index = find_server(fd);
	if (index < 0)
		return;
	HTTPResponse response;
	response.status = error_status;
	response.content_type = "text/plain";
	if (error_status == 200 && dispatch_request(fd, client, servers_[index], response))
	{
		std::string().swap(client.input);
		return;
	}
	client.output = Socket::build_response(response, servers_[index]);
	client.input.clear();
	client.sent = 0;
	client.last_activity = std::time(NULL);
}

size_t Webserv::get_max_body(const std::string &value)
{
	size_t num = 0;
	size_t i = 0;
	size_t digit;
	size_t factor = 1;

	if (value.empty())
		return (1024 * 1024);
	while (i < value.size() && value[i] >= '0' && value[i] <= '9')
	{
		digit = value[i++] - '0';
		if (num > (std::numeric_limits<size_t>::max() - digit) / 10)
			return (0);
		num = num * 10 + digit;
	}
	if (i < value.size())
	{
		char suffix = static_cast<char>(std::tolower(static_cast<unsigned char>(value[i])));
		if (suffix == 'k')
			factor = 1024;
		else if (suffix == 'm')
			factor = 1024 * 1024;
		else if (suffix == 'g')
			factor = static_cast<size_t>(1024) * 1024 * 1024;
	}
	if (num > std::numeric_limits<size_t>::max() / factor)
		return (0);
	return num * factor;
}

bool Webserv::handle_read(size_t i)
{
	int fd = pfds_[i].fd;
	char buffer[4096];
	ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
	if (n <= 0)
		return false;
	ClientState &c = clients_.find(fd)->second;
	c.last_activity = std::time(NULL);
	c.input.append(buffer, static_cast<size_t>(n));
	int server_index = find_server(fd);
	if (server_index < 0)
		return false;
	int status = 200;
	if (!c.headers_done)
		status = read_headers(c);
	if (status == 200)
		status = read_body(c);
	if (status == 0)
		return true;
	queue_response(fd, c, status);
	pfds_[i].events = c.cgi_fd >= 0 ? 0 : POLLOUT;
	return true;
}

bool Webserv::handle_write(size_t i)
{
	ClientState &client = clients_.find(pfds_[i].fd)->second;
	size_t remaining = client.output.size() - client.sent;
	ssize_t n = send(pfds_[i].fd, client.output.data() + client.sent, remaining, 0);

	if (n <= 0)
		return (false);
	client.sent += static_cast<size_t>(n);
	client.last_activity = std::time(NULL);
	return (client.sent != client.output.size());
}

std::map<int, ClientState>::iterator Webserv::find_cgi_owner(int pipe_fd)
{
	for (std::map<int, ClientState>::iterator it = clients_.begin(); it != clients_.end(); ++it)
	{
		if (it->second.cgi_fd == pipe_fd || it->second.cgi_stdin_fd == pipe_fd)
			return (it);
	}
	return (clients_.end());
}

void Webserv::cgi_reply(int client_fd, ClientState &c, HTTPResponse &response)
{
	int index = find_server(client_fd);

	if (index < 0)
		return;
	c.output = Socket::build_response(response, servers_[index]);
	c.sent = 0;
	c.last_activity = std::time(NULL);
	for (size_t j = 0; j < pfds_.size(); ++j)
	{
		if (pfds_[j].fd == client_fd)
		{
			pfds_[j].events = POLLOUT;
			break;
		}
	}
}

void Webserv::cgi_failure(int client_fd, ClientState &c, int status)
{
	HTTPResponse response;

	stop_cgi(c);
	response.status = status;
	response.content_type = "text/plain";
	cgi_reply(client_fd, c, response);
}

// Handles input from the CGI script's stdin pipe.
// It writes data from the client's request body to the CGI script's stdin.
void Webserv::handle_cgi_input(int fd, int client_fd, ClientState &c)
{
	// Calculate how much data is left to send to the CGI script's stdin.
	size_t left = c.cgi_body.size() - c.cgi_sent;

	if (left > 4096)
		left = 4096;

	// Send the data to the CGI script's stdin pipe.
	ssize_t n = write(fd, c.cgi_body.data() + c.cgi_sent, left);

	if (n < 0)
	{
		cgi_failure(client_fd, c, 502);
		return;
	}
	if (n == 0)
	{
		cgi_failure(client_fd, c, 502);
		return;
	}
	c.cgi_sent += static_cast<size_t>(n);
	if (c.cgi_sent == c.cgi_body.size())
	{
		close(fd);
		remove_poll_fd(fd);
		c.cgi_stdin_fd = -1;
		std::string().swap(c.cgi_body);
	}
}

// Handles output from the CGI script's stdout pipe.
// It reads data from the CGI script's stdout and appends it to the client's CGI output
void Webserv::handle_cgi_output(int fd, int client_fd, ClientState &c)
{
	char buffer[4096];
	ssize_t n = read(fd, buffer, sizeof(buffer));
	if (n > 0)
	{
		const size_t limit = 128UL * 1024 * 1024;

		if (c.cgi_output.size() > limit - static_cast<size_t>(n))
		{
			cgi_failure(client_fd, c, 502);
			return;
		}
		c.cgi_output.append(buffer, static_cast<size_t>(n));

		if (!c.cgi_headers_done)
		{
			size_t crlf = c.cgi_output.find("\r\n\r\n");
			size_t lf = c.cgi_output.find("\n\n");
			size_t sep = crlf;

			if (lf != std::string::npos && (crlf == std::string::npos || lf < crlf))
				sep = lf;
			if ((sep == std::string::npos && c.cgi_output.size() > 8196) ||
				(sep != std::string::npos && sep > 8192))
			{
				cgi_failure(client_fd, c, 502);
				return;
			}
			if (sep != std::string::npos)
				c.cgi_headers_done = true;
		}
		return;
	}
	if (n < 0)
	{
		cgi_failure(client_fd, c, 502);
		return;
	}
	close(fd);
	remove_poll_fd(fd);
	c.cgi_fd = -1;
	c.cgi_eof = true;
}

void Webserv::finish_cgi_responses()
{
	for (std::map<int, ClientState>::iterator it = clients_.begin(); it != clients_.end(); ++it)
	{
		ClientState &c = it->second;
		if (!c.cgi_eof || !c.cgi_exited)
			continue;

		HTTPResponse response;
		response.status = 502;
		response.content_type = "text/plain";
		if (c.cgi_ok && cgi_.parse_cgi_response(c.cgi_output, response) != 200)
			response.status = 502;
		stop_cgi(c);
		cgi_reply(it->first, c, response);
	}
}

void Webserv::process_connections()
{
	for (size_t i = 0; i < pfds_.size();)
	{
		int fd = pfds_[i].fd;
		short events = pfds_[i].revents;

		if (is_listener(fd))
		{
			if (events & POLLIN)
				handle_new_connection(fd);
			++i;
			continue;
		}

		std::map<int, ClientState>::iterator owner = find_cgi_owner(fd);

		if (owner != clients_.end())
		{
			process_cgi_event(fd, events, owner);
			if (i < pfds_.size() && pfds_[i].fd == fd)
				++i;
			continue;
		}

		bool keep = true;

		if (events & (POLLERR | POLLNVAL))
			keep = false;
		else if (events & POLLIN)
			keep = handle_read(i);
		else if (events & POLLOUT)
			keep = handle_write(i);
		else if (events & POLLHUP)
			keep = false;
		if (!keep)
			close_client(i);
		else
			++i;
	}
}

void Webserv::handle_idle_connections()
{
	const std::time_t now = std::time(NULL);
	const double timeout = 6.0;

	for (size_t i = 0; i < pfds_.size();)
	{
		int fd = pfds_[i].fd;

		if (is_listener(fd) || find_cgi_owner(fd) != clients_.end())
		{
			++i;
			continue;
		}

		std::map<int, ClientState>::iterator it = clients_.find(fd);

		if (it == clients_.end() || find_server(fd) < 0)
		{
			close_client(i);
			continue;
		}

		ClientState &c = it->second;
		if (c.cgi_pid > 0)
		{
			const size_t body_size = c.chunked ? c.decoded_body.size() : c.body_length;
			const double cgi_timeout =
				timeout + static_cast<double>(body_size) / (2.0 * 1024 * 1024);
			if (std::difftime(now, c.cgi_started) >= cgi_timeout)
				cgi_failure(fd, c, 504);
			++i;
			continue;
		}
		const double client_timeout = (pfds_[i].events & POLLOUT) ? 120.0 : timeout;
		if (std::difftime(now, c.last_activity) < client_timeout)
		{
			++i;
			continue;
		}
		if (pfds_[i].events & POLLIN)
		{
			queue_response(fd, c, 408);
			pfds_[i].events = POLLOUT;
			c.last_activity = now;
			++i;
		}
		else
		{
			close_client(i);
		}
	}
}

bool Webserv::dispatch_request(int fd, ClientState &client, serverCfg &server,
							   HTTPResponse &response)
{
	HTTPMessage request;
	RequestParser::parse_request(client.input, request);
	response.status = RequestParser::validate_request(request);
	if (response.status != 200)
		return false;
	std::string path;
	response.status = Router::get_url_path(request.target, path);
	if (response.status != 200)
		return false;
	const locationCfg *loc = Router::find_location(server, path);
	if (loc == NULL)
		response.status = 404;
	else if (!loc->methods.empty() && !Router::is_method_allowed(*loc, request.method))
		response.status = 405;
	else if (!loc->redirect.empty())
	{
		response.status = loc->redirect[0].first;
		response.headers["Location"] = loc->redirect[0].second;
	}
	else if (path == "/session" && loc->path == "/session")
		response.status = session_.handle(request, response);
	else if (!loc->cgi_store.empty() && (!loc->cgi_post_only || request.method == "POST"))
		return dispatch_cgi(fd, client, *loc, path, request, response);
	else if (request.method == "POST")
		handle_post(*loc, path, request, response);
	else if (request.method == "DELETE")
		response.status = Router::delete_upload_file(*loc, path);
	else
		response.status = Router::serve_static_file(server, *loc, path, response, request.target);
	return false;
}

bool Webserv::dispatch_cgi(int fd, ClientState &client, const locationCfg &loc,
						   const std::string &path, const HTTPMessage &request,
						   HTTPResponse &response)
{
	std::string interpreter;
	size_t script_end = std::string::npos;
	if (!cgi_.find_cgi_handler(loc, path, interpreter, script_end))
		response.status = 403;
	else if (request.method != "GET" && request.method != "POST")
		response.status = 405;
	else
	{
		response.status =
			cgi_.start_cgi(loc, path, interpreter, script_end, request, client, pfds_, fd);
		return response.status == 200;
	}
	return false;
}

// Handles POST requests by either saving the uploaded file or returning the request body.
void Webserv::handle_post(const locationCfg &loc, const std::string &path,
						  const HTTPMessage &request, HTTPResponse &response)
{
	if (!loc.upload)
	{
		response.status = 200;
		response.content_type = "text/plain";
		response.body = request.body;
		return;
	}
	std::map<std::string, std::string>::const_iterator it = request.headers.find("content-type");
	std::string media;

	// If the "Content-Type" header is present, extract the media type and convert it to lowercase.
	// why lowercase? Because HTTP headers are case-insensitive, and we want to ensure consistent comparison.
	// Remove any trailing spaces from the media type.
	// Content-Type header example:
	// "multipart/form-data; boundary=----WebKitFormBoundary7MA4YWxkTrZu0gW"
	if (it != request.headers.end())
	{
		media = it->second.substr(0, it->second.find(';'));
		for (size_t j = 0; j < media.size(); ++j)
			media[j] = static_cast<char>(std::tolower(static_cast<unsigned char>(media[j])));
		while (!media.empty() && media[media.size() - 1] == ' ')
			media.erase(media.size() - 1);
	}
	if (media == "multipart/form-data")
	{
		std::string filename, data;
		if (path != loc.path && path != loc.path + "/")
			response.status = 400;
		else
		{
			response.status =
				RequestParser::parse_multipart_file(it->second, request.body, filename, data);
			if (response.status == 200)
				response.status = Router::save_upload_file(loc, loc.path + "/" + filename, data);
		}
	}
	else
		response.status = Router::save_upload_file(loc, path, request.body);
	if (response.status == 201)
		response.body = "Created\n";
}

// Reads the headers from the client input and parses them into the ClientState.
// ClientState will have its body_length and chunked fields set based on the headers.
int Webserv::read_headers(ClientState &c)
{
	if (!c.input.empty())
	{
		unsigned char first = static_cast<unsigned char>(c.input[0]);
		if (first < 32 || first == 127)
			return 400;
	}
	size_t end = c.input.find("\r\n\r\n");
	if (end == std::string::npos)
	{
		if (c.input.find("\n\n") != std::string::npos || c.input.size() > 16384)
			return 400;
		return 0;
	}
	// Check if the header size exceeds the maximum allowed size of 16384 bytes.
	if (end + 4 > 16384)
		return 400;
	
	// Determine the length of the request body and whether it is chunked.
	int status = RequestParser::get_body_length(c.input, end, c.body_length, c.chunked);
	if (status != 200)
		return status;
	HTTPMessage head;
	RequestParser::parse_request(c.input.substr(0, end + 4), head);
	c.server_index = select_server(c, head);
	if (c.server_index < 0)
		return 400;
	c.max_body = request_body_limit(head, servers_[c.server_index]);
	if (!c.chunked && c.body_length > c.max_body)
		return 413;
	c.headers_done = true;
	c.header_size = end + 4;
	if (c.chunked)
	{
		c.headers = c.input.substr(0, c.header_size);
		c.input.erase(0, c.header_size);
	}
	return 200;
}

size_t Webserv::request_body_limit(const HTTPMessage &head, const serverCfg &server)
{
	std::string path;
	if (Router::get_url_path(head.target, path) == 200)
	{
		const locationCfg *loc = Router::find_location(server, path);
		if (loc != NULL && !loc->max_body.empty())
			return get_max_body(loc->max_body);
	}
	return get_max_body(server.max_body);
}

int Webserv::read_body(ClientState &c)
{
	// If the request body is chunked, decode it.
	// Otherwise, check if the received body size exceeds the maximum allowed size.
	if (c.chunked)
	{
		int status = RequestParser::decode_chunked_body(c, c.max_body);
		if (status == 200)
			c.input = c.headers + c.decoded_body;
		return status;
	}
	size_t received = c.input.size() - c.header_size;
	if (received > c.max_body)
		return 413;
	if (received < c.body_length)
		return 0;
	c.input.resize(c.header_size + c.body_length);
	return 200;
}

bool Webserv::register_client(int listener, int fd)
{
	bool registered = false;
	for (size_t i = 0; i < fds_.size(); ++i)
	{
		if (fds_[i].listener != listener)
			continue;
		fds_[i].clients.push_back(fd);
		ClientState state;
		state.listener_fd = listener;
		state.server_index = fds_[i].server;
		clients_.insert(std::make_pair(fd, state));
		struct pollfd pfd = {};
		pfd.fd = fd;
		pfd.events = POLLIN;
		pfds_.push_back(pfd);
		registered = true;
		break;
	}
	return (registered);
}

// Processes events related to CGI scripts.
// Handles input and output for the CGI script's stdin and stdout pipes.
void Webserv::process_cgi_event(int fd, short events, std::map<int, ClientState>::iterator owner)
{
	ClientState &c = owner->second;

	if (fd == c.cgi_stdin_fd)
	{
		if (events & (POLLERR | POLLHUP | POLLNVAL))
			cgi_failure(owner->first, c, 502);
		else if (events & POLLOUT)
			handle_cgi_input(fd, owner->first, c);
	}
	else if (events & (POLLIN | POLLHUP | POLLERR | POLLNVAL))
		handle_cgi_output(fd, owner->first, c);
}

bool Webserv::open_listener(const listenCfg &address, int index)
{
	for (size_t i = 0; i < fds_.size(); ++i)
	{
		if (fds_[i].host == address.host && fds_[i].port == address.port)
		{
			fds_[i].servers.push_back(index);
			return true;
		}
	}
	int listener = get_listener_socket(address.host, address.port);
	if (listener < 0)
	{
		std::cerr << "cannot listen on " << address.host << ":" << address.port << std::endl;
		return false;
	}
	serverCon server;
	server.server = index;
	server.servers.push_back(index);
	server.host = address.host;
	server.port = address.port;
	server.listener = listener;
	fds_.push_back(server);
	pollfd pfd;
	pfd.fd = listener;
	pfd.events = POLLIN;
	pfd.revents = 0;
	pfds_.push_back(pfd);
	return true;
}

bool Webserv::open_listeners()
{
	for (size_t i = 0; i < servers_.size(); ++i)
		for (size_t j = 0; j < servers_[i].listen.size(); ++j)
			if (!open_listener(servers_[i].listen[j], static_cast<int>(i)))
				return false;
	return !pfds_.empty();
}

int Webserv::run()
{
	if (!open_listeners())
		return 1;
	for (;;)
	{
		int poll_count = poll(&pfds_[0], pfds_.size(), 1000);
		if (poll_count == -1)
		{
			std::cerr << "poll" << std::endl;
			return 1;
		}
		if (poll_count > 0)
			process_connections();
		cgi_.reap_cgi_children(clients_);
		finish_cgi_responses();
		handle_idle_connections();
	}
}

int Webserv::find_server(int client_fd)
{
	std::map<int, ClientState>::const_iterator it = clients_.find(client_fd);
	return it == clients_.end() ? -1 : it->second.server_index;
}

std::string Webserv::host_without_port(const std::string &host)
{
	size_t first = host.find_first_not_of(" \t");
	if (first == std::string::npos)
		return "";
	std::string name = host.substr(first, host.find_last_not_of(" \t") - first + 1);
	name = name.substr(0, name.find(':'));
	for (size_t i = 0; i < name.size(); ++i)
		name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
	return name;
}

int Webserv::select_server(const ClientState &c, const HTTPMessage &head) const
{
	std::map<std::string, std::string>::const_iterator host = head.headers.find("host");
	if (host == head.headers.end())
		return c.server_index;
	const std::string name = host_without_port(host->second);
	for (size_t i = 0; i < fds_.size(); ++i)
	{
		if (fds_[i].listener != c.listener_fd)
			continue;
		for (size_t j = 0; j < fds_[i].servers.size(); ++j)
		{
			int index = fds_[i].servers[j];
			const std::vector<std::string> &names = servers_[index].server_names;
			if (std::find(names.begin(), names.end(), name) != names.end())
				return index;
		}
		return fds_[i].server;
	}
	return -1;
}
