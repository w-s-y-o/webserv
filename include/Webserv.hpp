#ifndef WEBSERV_HPP
# define WEBSERV_HPP

#include "Router.hpp"
#include "Cgi.hpp"
#include "SessionManager.hpp"

class Webserv
{
	public:
		explicit	Webserv(const std::vector<serverCfg>& config);
		~Webserv();
		int	run();

	private:
		Webserv(const Webserv&);
		Webserv& operator=(const Webserv&);
		std::vector<serverCfg>	servers_;
		std::vector<serverCon>	fds_;
		std::vector<pollfd>		pfds_;
		std::map<int, ClientState>	clients_;
		Cgi	cgi_;
		SessionManager	session_;

		int		find_server(int client_fd);
		bool	is_listener(int fd);
		int		get_listener_socket(const std::string& host, const std::string& port);
		void	remove_poll_fd(int fd);
		void	stop_cgi(ClientState& c);
		void	close_client(size_t i);
		void	handle_new_connection(int listener);
		void	queue_response(int fd, ClientState& client, int error_status);
		size_t	get_max_body(const std::string& value);
		bool	handle_read(size_t i);
		bool	handle_write(size_t i);
		std::map<int, ClientState>::iterator	find_cgi_owner(int pipe_fd);
		void	cgi_reply(int client_fd, ClientState& c, HTTPResponse& response);
		void	cgi_failure(int client_fd, ClientState& c, int status);
		void	handle_cgi_input(int fd, int client_fd, ClientState& c);
		void	handle_cgi_output(int fd, int client_fd, ClientState& c);
		void	finish_cgi_responses();
		void	process_connections();
		void	handle_idle_connections();
		bool	dispatch_request(int fd, ClientState& client, serverCfg& server, HTTPResponse& response);
		bool	dispatch_cgi(int fd, ClientState& client, const locationCfg& loc, const std::string& path,
						const HTTPMessage& request, HTTPResponse& response);
		void	handle_post(const locationCfg& loc, const std::string& path, const HTTPMessage& request,
						HTTPResponse& response);
		int		read_headers(ClientState& c);
		int		select_server(const ClientState& c, const HTTPMessage& head) const;
		static std::string	host_without_port(const std::string& host);
		bool	open_listener(const listenCfg& address, int index);
		size_t	request_body_limit(const HTTPMessage& head, const serverCfg& server);
		int		read_body(ClientState& c);
		bool	register_client(int listener, int fd);
		void	process_cgi_event(int fd, short events, std::map<int, ClientState>::iterator owner);
		bool	open_listeners();
};

#endif
